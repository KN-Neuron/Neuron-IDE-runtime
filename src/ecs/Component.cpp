
#include "ecs/Component.hpp"

namespace ecs {

std::size_t ComponentKeyHash::operator()(const ComponentKey& key) const {
    return std::visit([]<typename T>(const T& v) { return std::hash<std::decay_t<T>>{}(v); }, key);
}

}  // namespace ecs