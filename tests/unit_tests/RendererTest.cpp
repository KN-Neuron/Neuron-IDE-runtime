#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <vector>

#include "data_structures/Marker.hpp"
#include "experiment/Experiment.hpp"
#include "renderer/Renderer.hpp"
#include "utils/SdlTestUtils.hpp"
#include "utils/TempDir.hpp"

namespace {
constexpr int  kCanvasSize     = 10;
constexpr auto kRenderSpinWait = std::chrono::milliseconds(30);

std::shared_ptr<ecs::Scene> makeScene() {
    auto scene = std::make_shared<ecs::Scene>();
    experiment::setUpScene(*scene);
    return scene;
}

struct Frames {
    std::atomic<int> updates = 0;
    std::atomic<int> renders = 0;
};

// Counts the frames and stops the loop after the first update.
std::shared_ptr<Frames> countFrames(ecs::Scene& scene, std::stop_source& stopSource) {
    auto frames = std::make_shared<Frames>();
    scene.addSystem(ecs::SystemPhase::Update, 0, [frames, &stopSource] {
        frames->updates++;
        stopSource.request_stop();
    });
    scene.addSystem(ecs::SystemPhase::Render, 0, [frames] { frames->renders++; });
    return frames;
}

// Emits a marker in the update and stops the loop.
void emitMarker(ecs::Scene& scene, std::stop_source& stopSource) {
    scene.addSystem(ecs::SystemPhase::Update, 0, [&scene, &stopSource] {
        scene.resources().get<experiment::FrameMarkers>().pending.emplace_back("test_marker");
        stopSource.request_stop();
    });
}

// The sprite's image, to see where it has been uploaded to.
ecs::Handle<Image> addImage(ecs::Scene& scene, const utils::TempDir& dir) {
    utils::writeTwoPixelPng(dir.path() / "image.png", {255, 0, 0, 255}, {255, 0, 0, 255});
    experiment::Transform transform;
    transform.width   = 1.0;
    transform.height  = 1.0;
    const auto entity = experiment::createObject(scene, "image", true, transform);
    auto [images]     = scene.fetch<ecs::AssetStore<Image>>();
    scene.addComponent<experiment::Sprite>(entity,
                                           {.image = images.load(dir.path() / "image.png")});
    return scene.components().get<experiment::Sprite>(entity)->image;
}

class RendererTest : public ::testing::Test {
   protected:
    void SetUp() override { ASSERT_EQ(SDL_Init(SDL_INIT_EVENTS), 0); }
    void TearDown() override { SDL_Quit(); }

    static std::shared_ptr<SDL_Renderer> makeSoftwareRenderer() {
        return utils::makeSoftwareTarget(kCanvasSize, kCanvasSize);
    }
};
}  // namespace

TEST_F(RendererTest, RenderLoop_RunsUpdateAndRenderExactlyOnceBeforeStop) {
    const auto       scene = makeScene();
    std::stop_source stopSource;
    const auto       frames = countFrames(*scene, stopSource);

    Renderer renderer(scene, makeSoftwareRenderer(),
                      std::make_shared<moodycamel::ConcurrentQueue<Marker>>());
    renderer.render(stopSource.get_token());

    EXPECT_EQ(frames->updates, 1);
    EXPECT_EQ(frames->renders, 1);
}

TEST_F(RendererTest, Constructor_UploadsAssetsBeforeTheFirstFrame) {
    const utils::TempDir dir;
    const auto           scene  = makeScene();
    const auto           image  = addImage(*scene, dir);
    const auto           target = makeSoftwareRenderer();

    const Renderer renderer(scene, target, std::make_shared<moodycamel::ConcurrentQueue<Marker>>());

    EXPECT_NE(image->texture(), nullptr);
    EXPECT_EQ(scene->resources().get<experiment::RenderContext>().target, target);
}

TEST_F(RendererTest, PollEvents_OnDeviceReset_UploadsTheAssetsAgain) {
    const utils::TempDir dir;
    const auto           scene = makeScene();
    const auto           image = addImage(*scene, dir);
    Renderer             renderer(scene, makeSoftwareRenderer(),
                                  std::make_shared<moodycamel::ConcurrentQueue<Marker>>());
    const SDL_Texture*   before = image->texture();

    SDL_Event reset{};
    reset.type = SDL_RENDER_DEVICE_RESET;
    ASSERT_EQ(SDL_PushEvent(&reset), 1);

    EXPECT_FALSE(renderer.pollEvents());
    EXPECT_NE(image->texture(), nullptr);
    EXPECT_NE(image->texture(), before);
}

TEST_F(RendererTest, RenderLoop_WhenDrawingFails_ThrowsWithoutQueueingTheFrameMarkers) {
    const auto       scene = makeScene();
    std::stop_source stopSource;
    emitMarker(*scene, stopSource);
    scene->addSystem(ecs::SystemPhase::Render, 0, [] { throw std::runtime_error("cannot draw"); });

    auto     markerQueue = std::make_shared<moodycamel::ConcurrentQueue<Marker>>();
    Renderer renderer(scene, makeSoftwareRenderer(), markerQueue);

    EXPECT_THROW(renderer.render(stopSource.get_token()), std::runtime_error);

    Marker marker;
    EXPECT_FALSE(markerQueue->try_dequeue(marker));
}

TEST_F(RendererTest, RenderLoop_QueuesTheFrameMarkers) {
    const auto       scene = makeScene();
    std::stop_source stopSource;
    emitMarker(*scene, stopSource);

    auto     markerQueue = std::make_shared<moodycamel::ConcurrentQueue<Marker>>();
    Renderer renderer(scene, makeSoftwareRenderer(), markerQueue);
    renderer.render(stopSource.get_token());

    Marker marker;
    ASSERT_TRUE(markerQueue->try_dequeue(marker));
    EXPECT_EQ(marker.eventName, "test_marker");
    EXPECT_FALSE(markerQueue->try_dequeue(marker));
}

TEST_F(RendererTest, RenderLoop_OnQuitEvent_ReturnsBeforeUpdating) {
    const auto       scene = makeScene();
    std::stop_source stopSource;
    const auto       frames = countFrames(*scene, stopSource);

    auto markerQueue = std::make_shared<moodycamel::ConcurrentQueue<Marker>>();

    SDL_Event quit;
    quit.type = SDL_QUIT;
    ASSERT_EQ(SDL_PushEvent(&quit), 1);

    Renderer renderer(scene, makeSoftwareRenderer(), markerQueue);
    renderer.render(stopSource.get_token());

    EXPECT_EQ(frames->updates, 0);
    EXPECT_EQ(frames->renders, 0);
}

TEST_F(RendererTest, RenderLoop_OnNonQuitEvent_ContinuesUpdating) {
    const auto       scene = makeScene();
    std::stop_source stopSource;
    const auto       frames = countFrames(*scene, stopSource);

    auto markerQueue = std::make_shared<moodycamel::ConcurrentQueue<Marker>>();

    SDL_Event userEvent;
    userEvent.type = SDL_USEREVENT;
    ASSERT_EQ(SDL_PushEvent(&userEvent), 1);

    Renderer renderer(scene, makeSoftwareRenderer(), markerQueue);
    renderer.render(stopSource.get_token());

    EXPECT_EQ(frames->updates, 1);
    EXPECT_EQ(frames->renders, 1);
}

TEST_F(RendererTest, RenderLoop_WhenSceneExpired_KeepsRunningWithoutCrashing) {
    auto     scene       = makeScene();
    auto     markerQueue = std::make_shared<moodycamel::ConcurrentQueue<Marker>>();
    Renderer renderer(scene, makeSoftwareRenderer(), markerQueue);

    scene.reset();

    std::stop_source stopSource;
    std::thread worker([&renderer, &stopSource]() { renderer.render(stopSource.get_token()); });
    std::this_thread::sleep_for(kRenderSpinWait);
    stopSource.request_stop();
    worker.join();

    Marker marker;
    EXPECT_FALSE(markerQueue->try_dequeue(marker));
}
