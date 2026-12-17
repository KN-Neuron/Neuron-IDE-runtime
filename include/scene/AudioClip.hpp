#ifndef AUDIOCLIP_HPP
#define AUDIOCLIP_HPP

#include <SDL2/SDL_mixer.h>

#include <filesystem>
#include <memory>

// An audio file decoded into memory.
class AudioClip {
public:
    // Throws std::runtime_error if the audio file cannot be loaded.
    explicit AudioClip(std::filesystem::path path);

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return filePath; }

    [[nodiscard]] Mix_Chunk* chunk() const noexcept { return rawChunk.get(); }

private:
    std::filesystem::path                                    filePath;
    std::unique_ptr<Mix_Chunk, decltype(&Mix_FreeChunk)>     rawChunk;
};

#endif  // AUDIOCLIP_HPP