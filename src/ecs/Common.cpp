
#include "ecs/Common.hpp"

namespace ecs {

std::string name_of_key(std::variant<std::type_index, std::string> key) {
    return std::visit(
        []<typename T>(const T& v) -> std::string {
            using Td = std::decay_t<T>;
            if constexpr (std::is_same_v<Td, std::type_index>) {
                return v.name();
            } else {
                return v;
            }
        },
        key);
}

}  // namespace ecs