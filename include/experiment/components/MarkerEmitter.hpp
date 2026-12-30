#ifndef EXPERIMENT_MARKER_EMITTER_HPP
#define EXPERIMENT_MARKER_EMITTER_HPP

#include <string>
#include <vector>

#include "ecs/Scene.hpp"

namespace experiment {

struct MarkerBinding {
    std::string targetObject;
    std::string targetEvent;  // "activate", "deactivate" or "expire"
    std::string markerName;
};

// Emits markers on events of other entities, once connectMarkers() has run.
struct MarkerEmitter : ecs::Component {
    std::vector<MarkerBinding> bindings;
};

// Call once every entity exists. Throws std::runtime_error for a binding to an unknown object or
// event.
void connectMarkers(ecs::Scene& scene);

}  // namespace experiment

#endif  // EXPERIMENT_MARKER_EMITTER_HPP
