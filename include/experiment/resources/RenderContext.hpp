#ifndef EXPERIMENT_RENDER_CONTEXT_HPP
#define EXPERIMENT_RENDER_CONTEXT_HPP

#include <memory>

class SDL_Renderer;

namespace experiment {

// What the render systems draw to. Nothing is drawn while `target` is null.
struct RenderContext {
    std::shared_ptr<SDL_Renderer> target;
};

}  // namespace experiment

#endif  // EXPERIMENT_RENDER_CONTEXT_HPP
