#include "parser/Parser.hpp"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <logging/Logging.hpp>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "Utf8Path.hpp"
#include "experiment/Experiment.hpp"
#include "neuronide.pb.h"

namespace {
quill::Logger* logger() { return logging::logger(logging::Subsystem::Scene); }

// An absolute path is returned as-is and a relative one is taken relative to assetRoot. An empty
// path stays empty.
std::filesystem::path resolveAsset(const std::filesystem::path& assetRoot,
                                   const std::string&           path) {
    const std::filesystem::path asset = utf8::toPath(path);
    return asset.empty() || asset.is_absolute() ? asset : assetRoot / asset;
}
}  // namespace

std::shared_ptr<ecs::Scene> Parser::parse(const std::string& filePath) {
    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("Parser: cannot open file: " + filePath);
    }

    try {
        return parseStream(file, std::filesystem::absolute(filePath).parent_path());
    } catch (const std::runtime_error& e) {
        throw std::runtime_error(std::string("Parser: failed to parse file ") + filePath + " - " +
                                 e.what());
    }
}

std::shared_ptr<ecs::Scene> Parser::parseStream(std::istream&                stream,
                                                const std::filesystem::path& assetRoot) {
    NeuronIDE::Scene protoScene;

    if (!protoScene.ParseFromIstream(&stream)) {
        throw std::runtime_error("Parser: failed to parse protobuf from stream");
    }

    if (protoScene.project_name().empty()) {
        throw std::invalid_argument("Parser: project name cannot be empty");
    }

    auto scene = std::make_shared<ecs::Scene>();
    experiment::setUpScene(*scene);
    scene->resources().insert(experiment::ExperimentInfo{protoScene.project_name()});

    for (const auto& protoObj : protoScene.scene_objects()) {
        buildSceneObject(protoObj, *scene, assetRoot);
    }

    // After every object exists, so a binding can name any of them.
    experiment::connectMarkers(*scene);

    LOG_INFO(logger(), "Loaded experiment '{}' ({} objects)", protoScene.project_name(),
             protoScene.scene_objects_size());
    return scene;
}

void Parser::buildSceneObject(const NeuronIDE::SceneObject& protoObj, ecs::Scene& scene,
                              const std::filesystem::path& assetRoot) {
    if (protoObj.name().empty()) {
        throw std::invalid_argument("SceneObject name cannot be empty");
    }

    experiment::Transform transform;
    if (protoObj.has_transform()) {
        const auto& tra    = protoObj.transform();
        transform.x        = tra.x();
        transform.y        = tra.y();
        transform.width    = tra.width();
        transform.height   = tra.height();
        transform.rotation = tra.rotation();
    }

    const ecs::Entity entity =
        experiment::createObject(scene, protoObj.name(), protoObj.is_visible(), transform);

    std::unordered_set<int> seenComponentTypes;

    for (const auto& protoComp : protoObj.components()) {
        int typeId = static_cast<int>(protoComp.component_type_case());

        if (seenComponentTypes.contains(typeId)) {
            throw std::runtime_error("Parser: duplicate component type in object '" +
                                     protoObj.name() + "'.");
        }
        seenComponentTypes.insert(typeId);

        buildComponent(protoComp, scene, entity, assetRoot);
    }

    LOG_DEBUG(logger(), "Loaded object '{}' ({} components)", protoObj.name(),
              protoObj.components_size());
}

void Parser::buildComponent(const NeuronIDE::Component& protoComp, ecs::Scene& scene,
                            ecs::Entity entity, const std::filesystem::path& assetRoot) {
    const std::string& objectName = scene.components().get<experiment::Name>(entity)->value;

    switch (protoComp.component_type_case()) {
        case NeuronIDE::Component::kRenderer: {
            const auto&        proto = protoComp.renderer();
            experiment::Sprite sprite;
            if (!proto.img_path().empty()) {
                scene.components().get<experiment::Transform>(entity)->requireDrawable(
                    "Sprite on '" + objectName + "'");
                auto [images] = scene.fetch<ecs::AssetStore<Image>>();
                sprite.image  = images.load(resolveAsset(assetRoot, proto.img_path()));
            } else if (!proto.texture_path().empty()) {
                LOG_WARNING(logger(),
                            "Sprite on '{}': texture_path is '{}' but img_path is empty; the "
                            "runtime reads img_path only, so the exporter filled the wrong field",
                            objectName, proto.texture_path());
            } else {
                LOG_WARNING(logger(), "Sprite on '{}' has no image and draws nothing", objectName);
            }
            scene.addComponent(entity, std::move(sprite));
            break;
        }
        case NeuronIDE::Component::kText: {
            const auto& proto     = protoComp.text();
            const auto& transform = *scene.components().get<experiment::Transform>(entity);
            try {
                scene.addComponent(entity,
                                   experiment::Text(proto.text(), transform,
                                                    resolveAsset(assetRoot, proto.font_path()),
                                                    proto.font_size()));
            } catch (const std::invalid_argument& e) {
                throw std::invalid_argument("Parser: object '" + objectName + "': " + e.what());
            }
            break;
        }
        case NeuronIDE::Component::kBlinker: {
            const double frequency = protoComp.blinker().blink_frequency_hz();
            if (!(std::isfinite(frequency) && frequency > 0.0)) {
                LOG_WARNING(logger(), "Blink on '{}' has a frequency of {} Hz and does not blink",
                            objectName, frequency);
            }
            scene.addComponent<experiment::Blink>(entity, {.frequencyHz = frequency});
            break;
        }
        case NeuronIDE::Component::kLifetime: {
            const std::uint32_t duration = protoComp.lifetime().duration_ms();
            if (duration == 0 || duration > experiment::Lifetime::kMaxDurationMs) {
                throw std::invalid_argument("Lifetime on '" + objectName +
                                            "': duration_ms must be between 1 and " +
                                            std::to_string(experiment::Lifetime::kMaxDurationMs) +
                                            ", got " + std::to_string(duration));
            }
            scene.addComponent<experiment::Lifetime>(entity, {.durationMs = duration});
            break;
        }
        case NeuronIDE::Component::kMarkerEmitter: {
            experiment::MarkerEmitter emitter;
            for (const auto& binding : protoComp.marker_emitter().bindings()) {
                emitter.bindings.push_back(
                    {binding.target_object(), binding.target_event(), binding.marker_name()});
            }
            scene.addComponent(entity, std::move(emitter));
            break;
        }
        case NeuronIDE::Component::kScript:
            // Running the experiment without its logic would record a different experiment.
            throw std::runtime_error("Parser: object '" + objectName +
                                     "' has a script component, which this runtime does not "
                                     "support");
        case NeuronIDE::Component::COMPONENT_TYPE_NOT_SET:
            break;
    }
}
