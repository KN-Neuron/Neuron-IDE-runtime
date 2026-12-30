#include "experiment/systems/Visibility.hpp"

#include "Internal.hpp"
#include "ecs/Query.hpp"
#include "ecs/Stream.hpp"
#include "experiment/components/Appearance.hpp"

namespace experiment {
namespace {

void reportVisibility(ecs::Query<Appearance> entities, ecs::Stream<Shown>& shown,
                      ecs::Stream<Hidden>& hidden) {
    for (const auto& [entity, appearance] : entities) {
        if (appearance->visible == appearance->wasVisible) {
            continue;
        }
        appearance->wasVisible = appearance->visible;
        if (appearance->visible) {
            shown.fire({entity});
        } else {
            hidden.fire({entity});
        }
    }
}

}  // namespace

void addVisibilitySystem(ecs::Scene& scene) {
    scene.addSystem(ecs::SystemPhase::PostUpdate, 0, reportVisibility);
}

}  // namespace experiment
