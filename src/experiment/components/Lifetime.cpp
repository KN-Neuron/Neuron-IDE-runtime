#include "experiment/components/Lifetime.hpp"

#include <string>

#include "Internal.hpp"
#include "ecs/Query.hpp"
#include "ecs/Resource.hpp"
#include "ecs/Stream.hpp"
#include "experiment/resources/Time.hpp"

namespace experiment {
namespace {

constexpr double kMillisecondsPerSecond = 1000.0;

void advanceLifetimes(ecs::Query<Lifetime, Appearance> lifetimes, ecs::Resource<Time> time,
                      ecs::Stream<Expired>& expired, ecs::Scene& scene) {
    for (const auto& [entity, lifetime, appearance] : lifetimes) {
        if (!appearance->visible) {
            lifetime->elapsedSeconds = 0.0;
            continue;
        }
        lifetime->elapsedSeconds += time->deltaSeconds;
        if (lifetime->elapsedSeconds * kMillisecondsPerSecond <
            static_cast<double>(lifetime->durationMs)) {
            continue;
        }
        appearance->visible      = false;
        lifetime->elapsedSeconds = 0.0;
        LOG_DEBUG(logger(), "Lifetime hid '{}' after {} ms", nameOf(scene, entity),
                  lifetime->durationMs);
        expired.fire({entity});
    }
}

}  // namespace

void Lifetime::initialize(ecs::Scene& scene) {
    scene.addSystem(ecs::SystemPhase::Update, 0, advanceLifetimes);
}

}  // namespace experiment
