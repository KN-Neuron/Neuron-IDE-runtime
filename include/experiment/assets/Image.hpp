#ifndef EXPERIMENT_IMAGE_ASSET_HPP
#define EXPERIMENT_IMAGE_ASSET_HPP

#include <filesystem>

#include "ecs/Assets.hpp"
#include "scene/Image.hpp"

template <>
struct ecs::AssetLoader<Image> {
    using Key = std::filesystem::path;

    static Image load(const Key& path) { return Image(path); }
    static Key   resolve(const Key& path) { return path.lexically_normal(); }
};

#endif  // EXPERIMENT_IMAGE_ASSET_HPP
