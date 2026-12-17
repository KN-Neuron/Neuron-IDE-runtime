#include "scene/AudioLibrary.hpp"

#include "scene/AudioClip.hpp"

std::shared_ptr<const AudioClip> AudioLibrary::load(const std::filesystem::path& path) {
    const std::string normalised = path.lexically_normal().string();

    if (const auto found = cache.find(normalised); found != cache.end()) {
        return found->second;
    }

    auto clip = std::make_shared<AudioClip>(normalised);
    cache.emplace(normalised, clip);
    return clip;
}