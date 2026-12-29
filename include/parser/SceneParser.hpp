#ifndef SCENEPARSER_HPP
#define SCENEPARSER_HPP

#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string>

class Scene;

namespace scene_parser {

// Relative asset paths in the scene (e.g. sprite images) resolve against the folder holding
// filePath.
std::shared_ptr<Scene> parse(const std::string& filePath);
// Relative asset paths resolve against assetRoot: the working directory by default.
std::shared_ptr<Scene> parseStream(std::istream&                stream,
                                   const std::filesystem::path& assetRoot = {});

}  // namespace scene_parser

#endif  // SCENEPARSER_HPP