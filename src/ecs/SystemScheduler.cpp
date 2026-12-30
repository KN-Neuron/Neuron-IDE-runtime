
#include "ecs/SystemScheduler.hpp"

namespace ecs {

void SystemScheduler::add(SystemPhase phase, int priority, System system) {
    systems[phase].emplace(priority, std::move(system));
}

void SystemScheduler::run(SystemPhase phase, Scene& scene) {
    for (auto& [priority, system] : systems[phase]) system(scene);
}

}  // namespace ecs