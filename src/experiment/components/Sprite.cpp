#include "experiment/components/Sprite.hpp"

#include <SDL2/SDL.h>

#include <string>

#include "Internal.hpp"
#include "ecs/Query.hpp"
#include "ecs/Resource.hpp"
#include "experiment/resources/RenderContext.hpp"

namespace experiment {

namespace {

void drawSprites(ecs::Query<Sprite, Transform, Appearance> sprites,
                 ecs::Resource<RenderContext> context, ecs::Scene& scene) {
    SDL_Renderer* renderer = context->target.get();
    if (renderer == nullptr) {
        return;
    }
    for (const auto& [entity, sprite, transform, appearance] : sprites) {
        if (!appearance->isDrawn() || !sprite->image) {
            continue;
        }
        const SDL_FRect destination{
            static_cast<float>(transform->x), static_cast<float>(transform->y),
            static_cast<float>(transform->width), static_cast<float>(transform->height)};
        if (!drawTexture(renderer, sprite->image->texture(), destination, transform->rotation,
                         appearance->opacity)) {
            throw std::runtime_error("cannot draw the sprite on '" + nameOf(scene, entity) +
                                     "': " + SDL_GetError());
        }
    }
}

}  // namespace

void Sprite::initialize(ecs::Scene& scene) {
    scene.addSystem(ecs::SystemPhase::Render, kDrawPriority, drawSprites);
}

}  // namespace experiment
