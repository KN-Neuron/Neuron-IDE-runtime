
#include "ecs/ResourceStorage.hpp"

namespace ecs {

std::size_t ResourceKeyHash::operator()(const ResourceKey& key) const {
    return std::visit([]<typename T>(const T& v) { return std::hash<std::decay_t<T>>{}(v); }, key);
}

}  // namespace ecs
