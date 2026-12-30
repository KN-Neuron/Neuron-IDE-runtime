#ifndef EXPERIMENT_TRANSFORM_HPP
#define EXPERIMENT_TRANSFORM_HPP

#include <string>

#include "ecs/Scene.hpp"

namespace experiment {

// Top-left corner and size in window pixels, rotation in degrees clockwise about the centre.
struct Transform : ecs::Component {
    double x        = 0.0;
    double y        = 0.0;
    double width    = 0.0;
    double height   = 0.0;
    double rotation = 0.0;

    // Throws std::invalid_argument, naming `who`, unless every value can be drawn with and the
    // width and height are positive.
    void requireDrawable(const std::string& who) const;
};

}  // namespace experiment

#endif  // EXPERIMENT_TRANSFORM_HPP
