#ifndef COMPONENT_STORAGE_H
#define COMPONENT_STORAGE_H

#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Common.hpp"
#include "Component.hpp"
#include "SlotMap.hpp"

namespace ecs {

// Storage for all components indexed by Entity key.
class ComponentStorage {
   public:
    // nullptr if the entity has no such component.
    template <TypeKeyedComponent T>
    T* get(Entity entity) {
        return getByKey<T>(entity, componentKey<T>());
    }

    // For string-keyed components. Throws std::invalid_argument if `id` holds another C++ type.
    template <ComponentType T>
    T* get(Entity entity, const std::string& id) {
        return getByKey<T>(entity, id);
    }

    // Entities that have all of the requested types.
    template <TypeKeyedComponent First, TypeKeyedComponent... Rest>
    std::vector<std::tuple<Entity, First*, Rest*...>> query() {
        std::vector<std::tuple<Entity, First*, Rest*...>> matches;
        const auto* first = find<First>(componentKey<First>());
        if (!first) return matches;
        for (const Entity entity : first->keys()) {
            const std::tuple<Entity, First*, Rest*...> match{entity, get<First>(entity),
                                                             get<Rest>(entity)...};
            const bool                                 complete =
                std::apply([](Entity, auto*... components) { return (components && ...); }, match);
            if (complete) matches.push_back(match);
        }
        return matches;
    }

    // Entities that have the string-keyed component `id`.
    template <ComponentType T>
    std::vector<std::tuple<Entity, T*>> query(const std::string& id) {
        std::vector<std::tuple<Entity, T*>> matches;
        auto*                               pool = find<T>(id);
        if (!pool) return matches;
        for (const Entity entity : pool->keys()) matches.emplace_back(entity, pool->get(entity));
        return matches;
    }

   private:
    // Components are added through Scene, which validates the entity and initializes the type.
    friend class Scene;

    template <ComponentType T>
    T& insert(const ComponentKey& key, Entity entity, T component) {
        auto* pool = find<T>(key);
        if (!pool) {
            auto created = std::make_unique<SecondaryMap<Entity, T>>();
            pool         = created.get();
            pools.emplace(key, std::move(created));
        }
        return pool->emplace(entity, std::move(component));
    }

    template <ComponentType T>
    T* getByKey(Entity entity, const ComponentKey& key) {
        auto* pool = find<T>(key);
        return pool ? pool->get(entity) : nullptr;
    }

    // nullptr if nothing was added under `key` yet.
    template <ComponentType T>
    SecondaryMap<Entity, T>* find(const ComponentKey& key) {
        const auto found = pools.find(key);
        if (found == pools.end()) return nullptr;
        if (found->second->valueType() != typeid(T)) {
            throw std::invalid_argument("component id used by another type: " + name_of_key(key));
        }
        return static_cast<SecondaryMap<Entity, T>*>(found->second.get());
    }

    std::unordered_map<ComponentKey, std::unique_ptr<ISecondaryMap<Entity>>, ComponentKeyHash>
        pools;
};

}  // namespace ecs

#endif  // COMPONENT_STORAGE_H
