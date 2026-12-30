#ifndef EXPERIMENT_BLINK_HPP
#define EXPERIMENT_BLINK_HPP

#include "ecs/Scene.hpp"
#include "experiment/components/Appearance.hpp"

namespace experiment {

// Flickers the entity. A frequency that is not positive and finite leaves it lit. The cycle
// restarts, lit, when the entity is shown again.
struct Blink : ecs::Component {
    using Requires = ecs::Requirements<Appearance>;

    double frequencyHz    = 0.0;
    double elapsedSeconds = 0.0;

    static void initialize(ecs::Scene& scene);
};

}  // namespace experiment

#endif  // EXPERIMENT_BLINK_HPP
