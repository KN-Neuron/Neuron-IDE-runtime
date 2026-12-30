#include "experiment/components/MarkerEmitter.hpp"

#include <stdexcept>
#include <string>
#include <utility>

#include "Internal.hpp"
#include "ecs/Query.hpp"
#include "ecs/Stream.hpp"
#include "experiment/Experiment.hpp"

namespace experiment {
namespace {

// Emits `markerName` whenever an Event about `target` is fired.
template <typename Event>
void listenTo(ecs::Scene& scene, ecs::Entity target, std::string markerName) {
    FrameMarkers& markers = scene.resources().get<FrameMarkers>();
    auto [stream]         = scene.fetch<ecs::Stream<Event>>();
    stream.listen([&markers, target, markerName = std::move(markerName)](const Event& event) {
        if (event.entity == target) {
            markers.pending.push_back(markerName);
        }
    });
}

void connect(ecs::Scene& scene, const MarkerBinding& binding) {
    const auto target = findByName(scene, binding.targetObject);
    if (!target) {
        throw std::runtime_error("MarkerEmitter: object '" + binding.targetObject + "' not found");
    }
    if (binding.targetEvent == "activate") {
        listenTo<Shown>(scene, *target, binding.markerName);
    } else if (binding.targetEvent == "deactivate") {
        listenTo<Hidden>(scene, *target, binding.markerName);
    } else if (binding.targetEvent == "expire" &&
               scene.components().get<Lifetime>(*target) != nullptr) {
        listenTo<Expired>(scene, *target, binding.markerName);
    } else {
        throw std::runtime_error("MarkerEmitter: event '" + binding.targetEvent +
                                 "' not found on object '" + binding.targetObject + "'");
    }
}

}  // namespace

void connectMarkers(ecs::Scene& scene) {
    auto [emitters] = scene.fetch<ecs::Query<MarkerEmitter>>();
    for (const auto& [entity, emitter] : emitters) {
        for (const MarkerBinding& binding : emitter->bindings) {
            connect(scene, binding);
        }
    }
}

}  // namespace experiment
