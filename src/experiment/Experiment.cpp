#include "experiment/Experiment.hpp"

#include <stdexcept>
#include <utility>

#include "Internal.hpp"
#include "ecs/Query.hpp"

namespace experiment {

void setUpScene(ecs::Scene& scene) {
    scene.resources().insert(Time{});
    scene.resources().insert(FrameMarkers{});
    scene.resources().insert(RenderContext{});
    addVisibilitySystem(scene);
}

ecs::Entity createObject(ecs::Scene& scene, std::string name, bool visible,
                         const Transform& transform) {
    const ecs::Entity entity = scene.createEntity(Name{.value = std::move(name)}, transform);
    Appearance        appearance;
    appearance.visible = visible;
    scene.addComponent(entity, appearance);
    return entity;
}

std::optional<ecs::Entity> findByName(ecs::Scene& scene, std::string_view name) {
    auto [names] = scene.fetch<ecs::Query<Name>>();
    for (const auto& [entity, candidate] : names) {
        if (candidate->value == name) {
            return entity;
        }
    }
    return std::nullopt;
}

void uploadAssets(ecs::Scene& scene) {
    const auto target = scene.resources().get<RenderContext>().target;
    if (!target) {
        throw std::logic_error("uploadAssets: there is no render target");
    }
    auto [images] = scene.fetch<ecs::AssetStore<Image>>();
    images.forEach([&target](Image& image) { image.upload(target); });
    auto [texts] = scene.fetch<ecs::Query<Text>>();
    for (const auto& [entity, text] : texts) {
        if (text->bitmap) {
            text->bitmap->upload(target);
        }
    }
}

}  // namespace experiment
