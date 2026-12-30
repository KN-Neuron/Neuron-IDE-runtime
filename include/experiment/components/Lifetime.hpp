#ifndef EXPERIMENT_LIFETIME_HPP
#define EXPERIMENT_LIFETIME_HPP

#include <cstdint>

#include "ecs/Scene.hpp"
#include "experiment/components/Appearance.hpp"

namespace experiment {

// Fired in Update, in the frame a Lifetime hides its entity.
struct Expired {
    ecs::Entity entity;
};

// Hides the entity a set time after it is shown, and fires Expired. The countdown restarts
// whenever the entity is hidden.
struct Lifetime : ecs::Component {
    using Requires = ecs::Requirements<Appearance>;

    // 24 hours. Anything above is almost certainly a value written in the wrong unit.
    static constexpr std::uint32_t kMaxDurationMs = 86'400'000;

    std::uint32_t durationMs     = 0;
    double        elapsedSeconds = 0.0;

    static void initialize(ecs::Scene& scene);
};

}  // namespace experiment

#endif  // EXPERIMENT_LIFETIME_HPP
