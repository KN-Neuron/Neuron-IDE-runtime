
#include "ecs/ResourceStorage.hpp"

#include <stdexcept>
#include <string>

namespace ecs {

void* ResourceStorage::find(const ResourceKey& key, std::type_index type) const {
    const auto found = resources.find(key);
    if (found == resources.end()) {
        throw std::runtime_error("missing resource: " + name_of_key(key));
    }
    if (found->second.type != type) {
        throw std::invalid_argument("resource id used by another type: " + name_of_key(key));
    }
    return found->second.value.get();
}

}  // namespace ecs
