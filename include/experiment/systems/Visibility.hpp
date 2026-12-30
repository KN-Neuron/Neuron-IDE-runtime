#ifndef EXPERIMENT_VISIBILITY_HPP
#define EXPERIMENT_VISIBILITY_HPP

#include "ecs/Scene.hpp"

namespace experiment {

// Fired in PostUpdate, in the first frame an entity is visible, or hidden again.
struct Shown {
    ecs::Entity entity;
};

struct Hidden {
    ecs::Entity entity;
};

// Fires Shown and Hidden for every change of Appearance::visible, in creation order.
void addVisibilitySystem(ecs::Scene& scene);

}  // namespace experiment

#endif  // EXPERIMENT_VISIBILITY_HPP
