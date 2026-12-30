#ifndef COMPONENT_H
#define COMPONENT_H

#include <concepts>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <variant>

#include "Common.hpp"

namespace ecs {

class Scene;

// The C++ type by default, or a string: see HasIdField. componentId() wins over `id`.
using ComponentKey = std::variant<std::type_index, std::string>;

struct ComponentKeyHash {
    std::size_t operator()(const ComponentKey& key) const;
};

// The components a component needs on its entity: see Component::Requires.
template <typename... Ts>
struct Requirements {};

// Base class of every component.
class Component {
   public:
    // A component type hides this to name other components, as in
    // `using Requires = ecs::Requirements<Transform, Visibility>;`.
    using Requires = Requirements<>;

    // Runs once per scene for each ComponentKey, before its first component is added. A
    // component type hides it with its own, static or not, to set up what it needs.
    static void initialize(Scene& /*scene*/) {}
};

template <typename T>
concept ComponentType = std::derived_from<T, Component> && !std::same_as<T, Component>;

// Components that can be looked up by their C++ type alone.
template <typename T>
concept TypeKeyedComponent = ComponentType<T> && !HasIdField<T> && !HasComponentIdFunction<T>;

template <TypeKeyedComponent T>
ComponentKey componentKey() {
    return std::type_index(typeid(T));
}

// Throws std::invalid_argument if the component's string id is empty.
template <ComponentType T>
ComponentKey componentKey(const T& component) {
    if constexpr (TypeKeyedComponent<T>) {
        return componentKey<T>();
    } else {
        std::string id;
        if constexpr (HasComponentIdFunction<T>) {
            id = component.componentId();
        } else {
            id = component.id;
        }
        if (id.empty()) throw std::invalid_argument("component id is empty");
        return id;
    }
}

}  // namespace ecs

#endif  // COMPONENT_H
