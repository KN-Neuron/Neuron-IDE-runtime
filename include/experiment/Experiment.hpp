// Building an experiment's scene. These validate what comes from the experiment file.
#ifndef EXPERIMENT_EXPERIMENT_HPP
#define EXPERIMENT_EXPERIMENT_HPP

#include <optional>
#include <string>
#include <string_view>

#include "experiment/assets/Image.hpp"
#include "experiment/components/Appearance.hpp"
#include "experiment/components/Blink.hpp"
#include "experiment/components/Lifetime.hpp"
#include "experiment/components/MarkerEmitter.hpp"
#include "experiment/components/Name.hpp"
#include "experiment/components/Sprite.hpp"
#include "experiment/components/Text.hpp"
#include "experiment/components/Transform.hpp"
#include "experiment/resources/ExperimentInfo.hpp"
#include "experiment/resources/FrameMarkers.hpp"
#include "experiment/resources/RenderContext.hpp"
#include "experiment/resources/Time.hpp"
#include "experiment/systems/Visibility.hpp"

namespace experiment {

// Inserts the experiment's resources and global systems. Call once, before anything else.
void setUpScene(ecs::Scene& scene);

// An entity with a Name, a Transform and an Appearance, as every object in a file has. Objects
// created later are drawn over earlier ones of the same kind.
ecs::Entity createObject(ecs::Scene& scene, std::string name, bool visible,
                         const Transform& transform = {});

// The first created entity called `name`.
std::optional<ecs::Entity> findByName(ecs::Scene& scene, std::string_view name);

// Creates the textures of every image and text on the RenderContext's target. Call before the
// first frame and again after the render device was reset.
void uploadAssets(ecs::Scene& scene);

}  // namespace experiment

#endif  // EXPERIMENT_EXPERIMENT_HPP
