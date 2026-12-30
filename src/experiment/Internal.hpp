// Helpers shared by the experiment's source files.
#ifndef EXPERIMENT_INTERNAL_HPP
#define EXPERIMENT_INTERNAL_HPP

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <logging/Logging.hpp>
#include <string>

#include "ecs/Scene.hpp"
#include "experiment/components/Name.hpp"

namespace experiment {

inline quill::Logger* logger() { return logging::logger(logging::Subsystem::Scene); }

// The name of `entity` for messages.
inline std::string nameOf(ecs::Scene& scene, ecs::Entity entity) {
    const Name* name = scene.components().get<Name>(entity);
    return name != nullptr ? name->value : std::string();
}

// False when SDL cannot draw it; SDL_GetError() says why.
inline bool drawTexture(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_FRect& destination,
                        double rotation, double opacity) {
    const auto alpha = static_cast<Uint8>(std::lround(std::clamp(opacity, 0.0, 1.0) * 255.0));
    // Textures are shared, so alpha is set for every draw. A null centre rotates about the centre
    // of `destination`.
    return SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND) == 0 &&
           SDL_SetTextureAlphaMod(texture, alpha) == 0 &&
           SDL_RenderCopyExF(renderer, texture, nullptr, &destination, rotation, nullptr,
                             SDL_FLIP_NONE) == 0;
}

}  // namespace experiment

#endif  // EXPERIMENT_INTERNAL_HPP
