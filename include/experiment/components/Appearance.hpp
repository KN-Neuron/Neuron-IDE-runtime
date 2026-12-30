#ifndef EXPERIMENT_APPEARANCE_HPP
#define EXPERIMENT_APPEARANCE_HPP

#include "ecs/Scene.hpp"

namespace experiment {

// How an entity looks. Changes of `visible` are what Shown and Hidden report; `lit` is for effects
// that flicker the entity without showing or hiding it.
struct Appearance : ecs::Component {
    bool   visible = true;
    bool   lit     = true;
    double opacity = 1.0;  // 0 to 1

    // `visible` as last reported, for the visibility system.
    bool wasVisible = false;

    [[nodiscard]] bool isDrawn() const { return visible && lit; }
};

}  // namespace experiment

#endif  // EXPERIMENT_APPEARANCE_HPP
