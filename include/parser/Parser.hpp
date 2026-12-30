#ifndef PARSER_HPP
#define PARSER_HPP

#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string>

#include "ecs/Scene.hpp"

namespace NeuronIDE {
class SceneObject;
class Component;
}  // namespace NeuronIDE

class Parser {
   public:
    Parser() = default;

    // Relative asset paths in the scene (e.g. sprite images) resolve against the folder holding
    // filePath.
    static std::shared_ptr<ecs::Scene> parse(const std::string& filePath);
    // Relative asset paths resolve against assetRoot: the working directory by default.
    static std::shared_ptr<ecs::Scene> parseStream(std::istream&                stream,
                                                   const std::filesystem::path& assetRoot = {});

   private:
    static void buildSceneObject(const NeuronIDE::SceneObject& protoObj, ecs::Scene& scene,
                                 const std::filesystem::path& assetRoot);
    static void buildComponent(const NeuronIDE::Component& protoComp, ecs::Scene& scene,
                               ecs::Entity entity, const std::filesystem::path& assetRoot);
};

#endif  // PARSER_HPP