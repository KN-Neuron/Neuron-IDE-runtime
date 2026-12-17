#include "scene/AudioClip.hpp"

#include <stdexcept>
#include <string>
#include <utility>

AudioClip::AudioClip(std::filesystem::path path)
    : filePath(std::move(path)), rawChunk(nullptr, &Mix_FreeChunk) {
    Mix_Chunk* loaded = Mix_LoadWAV(filePath.string().c_str());
    if (loaded == nullptr) {
        throw std::runtime_error("AudioClip: failed to load \"" + filePath.string() +
                                 "\": " + Mix_GetError());
    }
    rawChunk.reset(loaded);
}