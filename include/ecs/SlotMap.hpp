#ifndef SLOTMAP_H
#define SLOTMAP_H

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

namespace ecs {
// Generational key, stores index in a slotmap complete with its generation ID.
// to create keys just use `using MyKey = SlotKey<struct MyTag>`.
// 2x uint32_t, so the total size is just 8 bytes, pointer sized, cheap to copy.
template <typename Tag>
struct SlotKey {
    uint32_t index      = std::numeric_limits<uint32_t>::max();
    uint32_t generation = 0;

    bool operator==(const SlotKey&) const = default;

    constexpr bool is_null() const { return index == std::numeric_limits<uint32_t>::max(); }
};

template <typename Key, typename T = void>
class SlotMap;

// Map with double indirection, has O(1) insert, get, and delete.
// Helps avoid dangling pointers in the ECS. Removing an object prohibits further use of the key.
template <typename Tag, typename T>
class SlotMap<SlotKey<Tag>, T> {
   public:
    using Key = SlotKey<Tag>;

   private:
    struct Empty {};
    struct Slot {
        uint32_t generation  = 0;
        uint32_t dense_index = 0;
        bool     occupied    = false;
    };

    // Specialization for void value in the map.
    // Keep this item first, as [[no_unique_address]] can then overlap it with other fields.
    using DataContainer = std::conditional_t<std::is_void_v<T>, Empty, std::vector<T>>;
    [[no_unique_address]] DataContainer dense{};

    std::vector<Slot>     slots;
    std::vector<uint32_t> free_list;
    std::vector<Key>      slot_keys;

   public:
    Key create()
        requires std::is_void_v<T>
    {
        return allocate_slot();
    }

    template <typename... Args>
    Key emplace(Args&&... args)
        requires(!std::is_void_v<T>)
    {
        // Construct first, so a throwing constructor leaves no slot without a value.
        dense.emplace_back(std::forward<Args>(args)...);
        return allocate_slot();
    }

    bool is_valid(Key key) const {
        return key.index < slots.size() && slots[key.index].occupied &&
               slots[key.index].generation == key.generation;
    }

    bool erase(Key key) {
        if (!is_valid(key)) return false;

        Slot&    slot           = slots[key.index];
        uint32_t dense_idx      = slot.dense_index;
        uint32_t last_dense_idx = static_cast<uint32_t>(slot_keys.size()) - 1;

        if (dense_idx != last_dense_idx) {
            Key moved_key                      = slot_keys[last_dense_idx];
            slot_keys[dense_idx]               = moved_key;
            slots[moved_key.index].dense_index = dense_idx;

            if constexpr (!std::is_void_v<T>) {
                dense[dense_idx] = std::move(dense[last_dense_idx]);
            }
        }

        slot_keys.pop_back();
        if constexpr (!std::is_void_v<T>) {
            dense.pop_back();
        }

        slot.occupied = false;
        ++slot.generation;
        free_list.push_back(key.index);
        return true;
    }

    T* get(Key key)
        requires(!std::is_void_v<T>)
    {
        if (!is_valid(key)) return nullptr;
        return &dense[slots[key.index].dense_index];
    }

    const T* get(Key key) const
        requires(!std::is_void_v<T>)
    {
        if (!is_valid(key)) return nullptr;
        return &dense[slots[key.index].dense_index];
    }

    size_t                  size() const { return slot_keys.size(); }
    const std::vector<Key>& keys() const { return slot_keys; }

   private:
    Key allocate_slot() {
        uint32_t slot_idx;
        if (!free_list.empty()) {
            slot_idx = free_list.back();
            free_list.pop_back();
        } else {
            slot_idx = static_cast<uint32_t>(slots.size());
            slots.emplace_back();
        }

        Slot& slot       = slots[slot_idx];
        slot.occupied    = true;
        slot.dense_index = static_cast<uint32_t>(slot_keys.size());

        Key key{slot_idx, slot.generation};
        slot_keys.push_back(key);
        return key;
    }
};

// Generic secondary map with unknown value type.
// Makes type erasure for component storage more readable.
template <typename Key>
struct ISecondaryMap;

template <typename Tag>
struct ISecondaryMap<SlotKey<Tag>> {
    using Key                                               = SlotKey<Tag>;
    virtual ~ISecondaryMap()                                = default;
    virtual void                    remove(Key key)         = 0;
    virtual bool                    contains(Key key) const = 0;
    virtual void*                   getRaw(Key key)         = 0;
    virtual size_t                  size() const            = 0;
    virtual std::type_index         valueType() const       = 0;
    virtual const std::vector<Key>& keys() const            = 0;
};

template <typename Key, typename T>
class SecondaryMap;

template <typename Tag, typename T>
class SecondaryMap<SlotKey<Tag>, T> final : public ISecondaryMap<SlotKey<Tag>> {
   public:
    using Key = SlotKey<Tag>;

   private:
    static constexpr uint32_t INVALID_INDEX = std::numeric_limits<uint32_t>::max();

    struct SparseEntry {
        uint32_t dense_index = INVALID_INDEX;
        uint32_t generation  = 0;
    };

    std::vector<SparseEntry> sparse;
    std::vector<Key>         slot_keys;
    std::vector<T>           dense;

   public:
    template <typename... Args>
    T& emplace(Key key, Args&&... args) {
        // A null key's index + 1 wraps to 0.
        if (key.is_null()) throw std::invalid_argument("component added to a null key");
        if (key.index >= sparse.size()) {
            sparse.resize(key.index + 1);
        }

        auto& entry = sparse[key.index];
        // An occupied entry is reused even for another generation, otherwise the old
        // value would stay behind in `dense` with nothing pointing at it.
        if (entry.dense_index != INVALID_INDEX) {
            dense[entry.dense_index]     = T(std::forward<Args>(args)...);
            slot_keys[entry.dense_index] = key;
            entry.generation             = key.generation;
            return dense[entry.dense_index];
        }

        dense.emplace_back(std::forward<Args>(args)...);
        slot_keys.push_back(key);
        entry.dense_index = static_cast<uint32_t>(dense.size() - 1);
        entry.generation  = key.generation;
        return dense.back();
    }

    bool contains(Key key) const override {
        return key.index < sparse.size() && sparse[key.index].dense_index != INVALID_INDEX &&
               sparse[key.index].generation == key.generation;
    }

    void* getRaw(Key key) override { return get(key); }

    T* get(Key key) {
        if (!contains(key)) return nullptr;
        return &dense[sparse[key.index].dense_index];
    }

    const T* get(Key key) const {
        if (!contains(key)) return nullptr;
        return &dense[sparse[key.index].dense_index];
    }

    void remove(Key key) override {
        if (!contains(key)) return;

        uint32_t dense_idx = sparse[key.index].dense_index;
        uint32_t last_idx  = static_cast<uint32_t>(dense.size()) - 1;

        if (dense_idx != last_idx) {
            Key moved_key                       = slot_keys[last_idx];
            slot_keys[dense_idx]                = moved_key;
            dense[dense_idx]                    = std::move(dense[last_idx]);
            sparse[moved_key.index].dense_index = dense_idx;
        }

        slot_keys.pop_back();
        dense.pop_back();
        sparse[key.index].dense_index = INVALID_INDEX;
    }

    size_t                  size() const override { return slot_keys.size(); }
    std::type_index         valueType() const override { return typeid(T); }
    const std::vector<Key>& keys() const override { return slot_keys; }
    std::vector<T>&         data() { return dense; }
    const std::vector<T>&   data() const { return dense; }
};

}  // namespace ecs

#endif  // SLOTMAP_H
