
#ifndef RESOURCESTORAGE_H
#define RESOURCESTORAGE_H

#include <memory>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <variant>

#include "Common.hpp"

namespace ecs {

// The C++ type by default, or a string: see HasIdField. resourceId() wins over `id`.
using ResourceKey = std::variant<std::type_index, std::string>;

// Resources that can be looked up by their C++ type alone.
template <typename T>
concept TypeKeyedResource = !HasIdField<T> && !HasResourceIdFunction<T>;

template <TypeKeyedResource T>
ResourceKey resourceKey() {
    return std::type_index(typeid(T));
}

// Throws std::invalid_argument if the resource's string id is empty.
template <typename T>
ResourceKey resourceKey(const T& resource) {
    if constexpr (TypeKeyedResource<T>) {
        return resourceKey<T>();
    } else {
        std::string id;
        if constexpr (HasResourceIdFunction<T>) {
            id = resource.resourceId();
        } else {
            id = resource.id;
        }
        if (id.empty()) throw std::invalid_argument("resource id is empty");
        return id;
    }
}

struct ResourceKeyHash {
    std::size_t operator()(const ResourceKey& key) const;
};

class ResourceStorage {
   public:
    // Inserting again under the same key overwrites the value in place, so references stay
    // valid. Throws std::invalid_argument if the key holds another C++ type.
    template <typename T>
    T& insert(T value) {
        const ResourceKey key = resourceKey(value);
        if (resources.contains(key)) {
            T& stored = *static_cast<T*>(find(key, typeid(T)));
            stored    = std::move(value);
            return stored;
        }
        auto created = std::make_shared<T>(std::move(value));
        T&   stored  = *created;
        resources.emplace(key, Entry{typeid(T), std::move(created)});
        return stored;
    }

    template <TypeKeyedResource T>
    bool contains() const {
        return resources.contains(resourceKey<T>());
    }

    bool contains(const std::string& id) const { return resources.contains(id); }

    // Throws std::runtime_error if there is no resource of type T.
    template <TypeKeyedResource T>
    T& get() {
        return *static_cast<T*>(find(resourceKey<T>(), typeid(T)));
    }

    // For string-keyed resources. Also throws std::invalid_argument if `id` holds another type.
    template <typename T>
    T& get(const std::string& id) {
        return *static_cast<T*>(find(id, typeid(T)));
    }

   private:
    struct Entry {
        std::type_index       type;
        std::shared_ptr<void> value;
    };

    void* find(const ResourceKey& key, std::type_index type) const;

    std::unordered_map<ResourceKey, Entry, ResourceKeyHash> resources;
};

}  // namespace ecs

#endif  // RESOURCESTORAGE_H
