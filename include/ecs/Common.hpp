#ifndef COMMON_H
#define COMMON_H

#include <concepts>
#include <string>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <variant>

#include "SlotMap.hpp"

namespace ecs {

using Entity = SlotKey<struct EntityTag>;

// A component or resource type is keyed by a string instead of its C++ type when it has
// an `id` string field, or the id function of its kind. This lets one C++ class stand for
// many types, such as those defined by Python scripts.
template <typename T>
concept HasIdField = requires(const T& value) {
    { value.id } -> std::convertible_to<std::string>;
};

template <typename T>
concept HasComponentIdFunction = requires(const T& value) {
    { value.componentId() } -> std::convertible_to<std::string>;
};

template <typename T>
concept HasResourceIdFunction = requires(const T& value) {
    { value.resourceId() } -> std::convertible_to<std::string>;
};

std::string name_of_key(std::variant<std::type_index, std::string> key);

// Extracts the parameter types of a lambda or function pointer.
template <typename F>
struct FunctionTraits : FunctionTraits<decltype(&F::operator())> {};

template <typename R, typename... Args>
struct FunctionTraits<R (*)(Args...)> {
    using Params = std::tuple<std::remove_cvref_t<Args>...>;
};

template <typename C, typename R, typename... Args>
struct FunctionTraits<R (C::*)(Args...)> : FunctionTraits<R (*)(Args...)> {};

template <typename C, typename R, typename... Args>
struct FunctionTraits<R (C::*)(Args...) const> : FunctionTraits<R (*)(Args...)> {};

}  // namespace ecs

#endif  // COMMON_H
