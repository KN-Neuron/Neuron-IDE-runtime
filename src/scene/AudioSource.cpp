#include "scene/AudioSource.hpp"

#include <SDL_mixer.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "Utf8Path.hpp"
#include "neuronide.pb.h"
#include "scene/AudioClip.hpp"
#include "scene/SceneObject.hpp"
#include "scene/components/ComponentBuildContext.hpp"
#include "scene/components/ComponentRegistry.hpp"

namespace {
constexpr int kNoChannel      = -1;
constexpr int kAnyFreeChannel = -1;
constexpr int kInfiniteLoops  = -1;
constexpr int kPlayOnce       = 0;

int toMixerVolume(float normalizedVolume) noexcept {
    const float clamped = std::clamp(normalizedVolume, 0.0F, 1.0F);
    return static_cast<int>(std::lround(clamped * static_cast<float>(MIX_MAX_VOLUME)));
}
}  // namespace

AudioSource::AudioSource(const std::shared_ptr<SceneObject>& owner,
                         std::shared_ptr<const AudioClip>    clip,
                         bool                                loop,
                         float                               volume)
    : Component(owner),
      audioClip(std::move(clip)),
      shouldLoop(loop),
      currentVolume(std::clamp(volume, 0.0F, 1.0F)),
      activeChannel(kNoChannel) {
    if (!owner) {
        throw std::invalid_argument("AudioSource: owner must not be null");
    }
}

void AudioSource::update(const Context& context) { (void)context; }
void AudioSource::render(SDL_Renderer* renderer) { (void)renderer; }

void AudioSource::play() {
    if (!audioClip || !audioClip->chunk()) {
        return;
    }

    stop();

    const int loops = shouldLoop ? kInfiniteLoops : kPlayOnce;
    activeChannel   = Mix_PlayChannel(kAnyFreeChannel, audioClip->chunk(), loops);

    if (activeChannel != kNoChannel) {
        Mix_Volume(activeChannel, toMixerVolume(currentVolume));
    }
}

void AudioSource::stop() {
    if (isPlaying()) {
        Mix_HaltChannel(activeChannel);
    }
    activeChannel = kNoChannel;
}

void AudioSource::setVolume(float volume) {
    currentVolume = std::clamp(volume, 0.0F, 1.0F);
    if (isPlaying()) {
        Mix_Volume(activeChannel, toMixerVolume(currentVolume));
    }
}

bool AudioSource::isPlaying() const noexcept {
    if (activeChannel == kNoChannel || !audioClip || !audioClip->chunk()) {
        return false;
    }
    return Mix_Playing(activeChannel) != 0 && Mix_GetChunk(activeChannel) == audioClip->chunk();
}

std::unique_ptr<Component> AudioSource::createAudioSource(
    const NeuronIDE::Component&         protoComp,
    const std::shared_ptr<SceneObject>& owner,
    const ComponentBuildContext&        context) {
    const auto&        proto = protoComp.audio_source();
    const std::string& path  = proto.audio_path();

    return std::make_unique<AudioSource>(
        owner,
        path.empty() ? nullptr : std::make_shared<AudioClip>(context.resolveAsset(utf8::toPath(path))),
        proto.loop(),
        static_cast<float>(proto.volume()));
}

REGISTER_COMPONENT(NeuronIDE::Component::kAudioSource, AudioSource::createAudioSource);
