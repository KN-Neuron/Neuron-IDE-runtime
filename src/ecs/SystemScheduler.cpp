
#include "ecs/SystemScheduler.hpp"

#include <limits>
#include <utility>

namespace ecs {

void SystemScheduler::add(SystemPhase phase, int priority, System system) {
    systems[phase].emplace(priority, std::move(system));
}

void SystemScheduler::addFirst(SystemPhase phase, System system) {
    // One below the lowest int, so no priority passed to add() can precede it.
    constexpr std::int64_t FIRST = std::int64_t{std::numeric_limits<int>::min()} - 1;
    systems[phase].emplace(FIRST, std::move(system));
}

void SystemScheduler::run(SystemPhase phase, Scene& scene) {
    for (auto& [priority, system] : systems[phase]) system(scene);
}

}  // namespace ecs