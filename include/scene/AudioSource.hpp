#pragma once

#include <memory>

#include "scene/components/Component.hpp"

class AudioClip;
namespace NeuronIDE {
class Component;
}
struct ComponentBuildContext;
class SceneObject;

class AudioSource : public Component {
public:
    AudioSource(const std::shared_ptr<SceneObject>& owner,
                std::shared_ptr<const AudioClip>    clip,
                bool                                loop   = false,
                float                               volume = 1.0F);

    void update(const Context& context) override;
    void render(SDL_Renderer* renderer) override;

    void play();
    void stop();
    void setVolume(float volume);

    [[nodiscard]] bool  isPlaying() const noexcept;
    [[nodiscard]] bool  isLooping() const noexcept { return shouldLoop; }
    [[nodiscard]] float volume() const noexcept { return currentVolume; }

    static std::unique_ptr<Component> createAudioSource(
        const NeuronIDE::Component&         protoComp,
        const std::shared_ptr<SceneObject>& owner,
        const ComponentBuildContext&        context);

private:
    std::shared_ptr<const AudioClip> audioClip;
    bool                             shouldLoop;
    float                            currentVolume;
    int                              activeChannel;
};