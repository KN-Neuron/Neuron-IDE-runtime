#ifndef EXPERIMENT_SPRITE_HPP
#define EXPERIMENT_SPRITE_HPP

#include <filesystem>

#include "ecs/Assets.hpp"
#include "ecs/Scene.hpp"
#include "experiment/assets/Image.hpp"
#include "experiment/components/Appearance.hpp"
#include "experiment/components/Transform.hpp"

namespace experiment {

// An image stretched over the Transform. Draws nothing without an image.
struct Sprite : ecs::Component {
    using Requires = ecs::Requirements<Transform, Appearance>;

    ecs::Handle<Image> image;

    // In the Render phase. Below Text's, so texts are drawn over sprites.
    static constexpr int kDrawPriority = 0;

    static void initialize(ecs::Scene& scene);
};

}  // namespace experiment

#endif  // EXPERIMENT_SPRITE_HPP
