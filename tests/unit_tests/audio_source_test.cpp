#include <SDL_mixer.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <memory>
#include <stdexcept>

#include "Context.hpp"
#include "neuronide.pb.h"
#include "scene/AudioClip.hpp"
#include "scene/AudioSource.hpp"
#include "scene/ImageLibrary.hpp"
#include "scene/SceneObject.hpp"
#include "scene/components/ComponentBuildContext.hpp"
#include "utils/TempDir.hpp"

namespace {
constexpr float kTooHighVolume = 2.5F;
constexpr float kTooLowVolume  = -0.5F;
constexpr float kInitialVolume = 0.5F;
constexpr float kUpdatedVolume = 0.25F;
constexpr float kMaxTestVolume = 5.0F;
constexpr float kDefaultVolume = 0.7F;
constexpr float kProtoVolume   = 0.4F;
constexpr float kNewVolume     = 0.8F;
constexpr int   kTestFrequency = 8000;
constexpr int   kTestChunkSize = 512;

std::shared_ptr<SceneObject> makeOwner() { return std::make_shared<SceneObject>("AudioObj"); }
}  // namespace

TEST(AudioSourceTest, ConstructorThrowsWhenOwnerIsNull) {
    EXPECT_THROW(AudioSource(nullptr, nullptr, false, 1.0F), std::invalid_argument);
}

TEST(AudioSourceTest, ConstructorClampsVolumeAndStoresLoop) {
    const auto owner = makeOwner();

    AudioSource tooHigh(owner, nullptr, true, kTooHighVolume);
    EXPECT_TRUE(tooHigh.isLooping());
    EXPECT_FLOAT_EQ(tooHigh.volume(), 1.0F);
    EXPECT_FALSE(tooHigh.isPlaying());

    AudioSource tooLow(owner, nullptr, false, kTooLowVolume);
    EXPECT_FALSE(tooLow.isLooping());
    EXPECT_FLOAT_EQ(tooLow.volume(), 0.0F);
    EXPECT_FALSE(tooLow.isPlaying());
}

TEST(AudioSourceTest, SetVolumeClampsValue) {
    const auto  owner = makeOwner();
    AudioSource source(owner, nullptr, false, kInitialVolume);

    source.setVolume(kUpdatedVolume);
    EXPECT_FLOAT_EQ(source.volume(), kUpdatedVolume);

    source.setVolume(kMaxTestVolume);
    EXPECT_FLOAT_EQ(source.volume(), 1.0F);

    source.setVolume(-1.0F);
    EXPECT_FLOAT_EQ(source.volume(), 0.0F);
}

TEST(AudioSourceTest, PlayStopUpdateAndRenderWithoutClipAreSafe) {
    const auto  owner = makeOwner();
    AudioSource source(owner, nullptr, true, kDefaultVolume);

    source.play();
    EXPECT_FALSE(source.isPlaying());

    source.stop();
    EXPECT_FALSE(source.isPlaying());

    Context context{};
    source.update(context);
    source.render(nullptr);
}

TEST(AudioSourceTest, CreateAudioSourceWithEmptyPathBuildsComponent) {
    const auto            owner = makeOwner();
    ImageLibrary          images;
    const utils::TempDir  tempDir;
    ComponentBuildContext buildContext(tempDir.path(), images);

    NeuronIDE::Component proto;
    auto*                audio = proto.mutable_audio_source();
    audio->set_audio_path("");
    audio->set_loop(true);
    audio->set_volume(kProtoVolume);

    auto component = AudioSource::createAudioSource(proto, owner, buildContext);
    ASSERT_NE(component, nullptr);

    auto* source = dynamic_cast<AudioSource*>(component.get());
    ASSERT_NE(source, nullptr);
    EXPECT_TRUE(source->isLooping());
    EXPECT_FLOAT_EQ(source->volume(), kProtoVolume);
    EXPECT_FALSE(source->isPlaying());
}

TEST(AudioSourceTest, CreateAudioSourceWithMissingFileThrows) {
    const auto            owner = makeOwner();
    ImageLibrary          images;
    const utils::TempDir  tempDir;
    ComponentBuildContext buildContext(tempDir.path(), images);

    NeuronIDE::Component proto;
    proto.mutable_audio_source()->set_audio_path("missing.wav");

    EXPECT_THROW(AudioSource::createAudioSource(proto, owner, buildContext), std::runtime_error);
}

TEST(AudioSourceTest, PlayStopAndSetVolumeWithClip) {
    if (Mix_OpenAudio(kTestFrequency, AUDIO_U8, 1, kTestChunkSize) != 0) {
        GTEST_SKIP() << "No audio device: " << Mix_GetError();
    }

    const auto  wavPath = std::filesystem::path(__FILE__).parent_path() / "test.wav";
    const auto  clip    = std::make_shared<AudioClip>(wavPath);
    AudioSource source(makeOwner(), clip, true, kInitialVolume);
    source.play();
    source.setVolume(kNewVolume);
    EXPECT_TRUE(source.isPlaying());
    source.stop();
    EXPECT_FALSE(source.isPlaying());

    Mix_CloseAudio();
}