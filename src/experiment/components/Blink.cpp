#include "experiment/components/Blink.hpp"

#include <cmath>
#include <numbers>

#include "Internal.hpp"
#include "ecs/Query.hpp"
#include "ecs/Resource.hpp"
#include "experiment/resources/Time.hpp"

namespace experiment {
namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

void advanceBlinks(ecs::Query<Blink, Appearance> blinks, ecs::Resource<Time> time) {
    for (const auto& [entity, blink, appearance] : blinks) {
        // sin() of a NaN or infinite phase is NaN, which would keep the entity unlit for good.
        const bool blinking = std::isfinite(blink->frequencyHz) && blink->frequencyHz > 0.0;
        if (!appearance->visible || !blinking) {
            blink->elapsedSeconds = 0.0;
            appearance->lit       = true;
            continue;
        }
        blink->elapsedSeconds += time->deltaSeconds;
        appearance->lit = std::sin(kTwoPi * blink->frequencyHz * blink->elapsedSeconds) >= 0.0;
    }
}

}  // namespace

void Blink::initialize(ecs::Scene& scene) {
    scene.addSystem(ecs::SystemPhase::Update, 0, advanceBlinks);
}

}  // namespace experiment
