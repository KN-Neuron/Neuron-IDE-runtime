#ifndef AUDIOLIBRARY_HPP
#define AUDIOLIBRARY_HPP

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

#include "scene/AudioClip.hpp"

// A cache of decoded audio clips for a scene.
class AudioLibrary {
   public:
    // Throws std::runtime_error if the audio file cannot be loaded.
    std::shared_ptr<const AudioClip> load(const std::filesystem::path& path);

    void clear() noexcept { cache.clear(); }

   private:
    std::unordered_map<std::string, std::shared_ptr<const AudioClip>> cache;
};

#endif  // AUDIOLIBRARY_HPP