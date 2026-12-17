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
std::shared_ptr<SceneObject> makeOwner() {
    return std::make_shared<SceneObject>("AudioObj");
}
}  // namespace

TEST(AudioSourceTest, ConstructorThrowsWhenOwnerIsNull) {
    EXPECT_THROW(AudioSource(nullptr, nullptr, false, 1.0F), std::invalid_argument);
}

TEST(AudioSourceTest, ConstructorClampsVolumeAndStoresLoop) {
    const auto owner = makeOwner();

    AudioSource tooHigh(owner, nullptr, true, 2.5F);
    EXPECT_TRUE(tooHigh.isLooping());
    EXPECT_FLOAT_EQ(tooHigh.volume(), 1.0F);
    EXPECT_FALSE(tooHigh.isPlaying());

    AudioSource tooLow(owner, nullptr, false, -0.5F);
    EXPECT_FALSE(tooLow.isLooping());
    EXPECT_FLOAT_EQ(tooLow.volume(), 0.0F);
    EXPECT_FALSE(tooLow.isPlaying());
}

TEST(AudioSourceTest, SetVolumeClampsValue) {
    const auto  owner = makeOwner();
    AudioSource source(owner, nullptr, false, 0.5F);

    source.setVolume(0.25F);
    EXPECT_FLOAT_EQ(source.volume(), 0.25F);

    source.setVolume(5.0F);
    EXPECT_FLOAT_EQ(source.volume(), 1.0F);

    source.setVolume(-1.0F);
    EXPECT_FLOAT_EQ(source.volume(), 0.0F);
}

TEST(AudioSourceTest, PlayStopUpdateAndRenderWithoutClipAreSafe) {
    const auto  owner = makeOwner();
    AudioSource source(owner, nullptr, true, 0.7F);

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
    audio->set_volume(0.4F);

    auto component = AudioSource::createAudioSource(proto, owner, buildContext);
    ASSERT_NE(component, nullptr);

    auto* source = dynamic_cast<AudioSource*>(component.get());
    ASSERT_NE(source, nullptr);
    EXPECT_TRUE(source->isLooping());
    EXPECT_FLOAT_EQ(source->volume(), 0.4F);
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
    if (Mix_OpenAudio(8000, AUDIO_U8, 1, 512) != 0) {
        GTEST_SKIP() << "No audio device: " << Mix_GetError();
    }

    const auto wavPath = std::filesystem::path(__FILE__).parent_path() / "test.wav";
    const auto clip    = std::make_shared<AudioClip>(wavPath);
    AudioSource source(makeOwner(), clip, true, 0.5F);
    source.play();
    source.setVolume(0.8F);
    EXPECT_TRUE(source.isPlaying());
    source.stop();
    EXPECT_FALSE(source.isPlaying());

    Mix_CloseAudio();
}