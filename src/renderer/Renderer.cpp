#include "renderer/Renderer.hpp"

#include <logging/Logging.hpp>
#include <utility>
#include <vector>

#include "data_structures/Marker.hpp"
#include "experiment/Experiment.hpp"
#include "lsl_cpp.h"

namespace {
quill::Logger* logger() { return logging::logger(logging::Subsystem::Renderer); }
}  // namespace

void Renderer::SDLWindowDeleter::operator()(SDL_Window* window) const {
    if (window != nullptr) {
        SDL_DestroyWindow(window);
    }
}

Renderer::Renderer(const std::shared_ptr<ecs::Scene>&                   scene,
                   std::shared_ptr<SDL_Renderer>                        sdlRenderer,
                   std::shared_ptr<moodycamel::ConcurrentQueue<Marker>> markerQueue)
    : window(nullptr, SDLWindowDeleter{}),
      sdlRenderer(std::move(sdlRenderer)),
      currentScene(scene),
      markerQueue(std::move(markerQueue)) {
    // Resources are created here rather than on the first frame, so uploads never delay the
    // first stimulus frame and the marker stamped with it.
    prepareScene();
}

void Renderer::prepareScene() {
    if (auto scene = currentScene.lock(); scene && sdlRenderer) {
        scene->resources().get<experiment::RenderContext>().target = sdlRenderer;
        experiment::uploadAssets(*scene);
    }
}

bool Renderer::pollEvents() {
    bool      quit = false;
    SDL_Event event{};
    while (SDL_PollEvent(&event) == 1) {
        if (event.type == SDL_QUIT) {
            quit = true;
        } else if (event.type == SDL_RENDER_DEVICE_RESET) {
            // Every texture is gone (e.g. Direct3D after a lock screen or UAC prompt). Frames
            // around a reset may be dropped, so the log gives analysis the time on the LSL clock.
            LOG_WARNING(logger(),
                        "Render device reset at LSL time {:.6f} s; frames around it may be "
                        "missing. Uploading the scene again",
                        lsl::local_clock());
            prepareScene();
        }
    }
    return quit;
}

void Renderer::render(const std::stop_token& stoken) {
    std::vector<std::string> frameMarkers;
    auto                     lastTime = std::chrono::high_resolution_clock::now();

    while (!stoken.stop_requested()) {
        auto   currentTime = std::chrono::high_resolution_clock::now();
        double deltaTime   = std::chrono::duration<double>(currentTime - lastTime).count();
        lastTime           = currentTime;

        if (pollEvents()) {
            return;
        }

        const auto scene = currentScene.lock();
        if (scene) {
            scene->resources().get<experiment::Time>().deltaSeconds = deltaTime;
            scene->runPhase(ecs::SystemPhase::PreUpdate);
            scene->runPhase(ecs::SystemPhase::Update);
            scene->runPhase(ecs::SystemPhase::PostUpdate);
        }

        SDL_RenderClear(sdlRenderer.get());

        if (scene) {
            scene->runPhase(ecs::SystemPhase::Render);
        }

        SDL_RenderPresent(sdlRenderer.get());

        double exactTime = lsl::local_clock();

        frameMarkers.clear();
        if (scene) {
            frameMarkers.swap(scene->resources().get<experiment::FrameMarkers>().pending);
        }
        for (const auto& markerName : frameMarkers) {
            markerQueue->enqueue(Marker{markerName, exactTime});
        }
    }
}
