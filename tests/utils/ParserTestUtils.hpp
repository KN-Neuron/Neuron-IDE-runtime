#ifndef PARSER_TEST_UTILS_HPP
#define PARSER_TEST_UTILS_HPP

#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ecs/Query.hpp"
#include "ecs/Scene.hpp"
#include "experiment/Experiment.hpp"
#include "neuronide.pb.h"
#include "parser/Parser.hpp"

namespace utils {

inline constexpr double kDefaultBlinkFrequencyHz = 1.5;

struct SimpleSceneParams {
    std::string projectName    = "TestProject";
    std::string objectName     = "ObiektA";
    bool        isVisible      = true;
    double      blinkFrequency = kDefaultBlinkFrequencyHz;
};

inline NeuronIDE::Scene buildSimpleScene(const SimpleSceneParams& params = {}) {
    NeuronIDE::Scene scene;
    scene.set_project_name(params.projectName);

    auto* obj = scene.add_scene_objects();
    obj->set_name(params.objectName);
    obj->set_is_visible(params.isVisible);

    auto* comp    = obj->add_components();
    auto* blinker = comp->mutable_blinker();
    blinker->set_blink_frequency_hz(params.blinkFrequency);

    return scene;
}

inline std::shared_ptr<ecs::Scene> parseProtoScene(const NeuronIDE::Scene& scene) {
    std::stringstream stream;
    scene.SerializeToOstream(&stream);
    return Parser::parseStream(stream);
}

// Runs one frame without rendering and returns its markers.
inline std::vector<std::string> runFrame(ecs::Scene& scene, double seconds = 0.0) {
    scene.resources().get<experiment::Time>().deltaSeconds = seconds;
    scene.runPhase(ecs::SystemPhase::PreUpdate);
    scene.runPhase(ecs::SystemPhase::Update);
    scene.runPhase(ecs::SystemPhase::PostUpdate);
    return std::exchange(scene.resources().get<experiment::FrameMarkers>().pending, {});
}

// Null when there is no object of that name, or it lacks the component.
template <typename T>
T* componentOf(ecs::Scene& scene, const std::string& objectName) {
    const auto entity = experiment::findByName(scene, objectName);
    return entity ? scene.components().get<T>(*entity) : nullptr;
}

inline std::size_t objectCount(ecs::Scene& scene) {
    auto [names] = scene.fetch<ecs::Query<experiment::Name>>();
    return names.size();
}

}  // namespace utils

#endif  // PARSER_TEST_UTILS_HPP
