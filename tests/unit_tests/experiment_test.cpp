#include "experiment/Experiment.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "utils/SdlTestUtils.hpp"
#include "utils/TempDir.hpp"

namespace {

using experiment::Transform;

constexpr int         kCanvasSize = 40;
constexpr utils::Rgba kBackground{0, 0, 0, 255};
constexpr utils::Rgba kRed{255, 0, 0, 255};
constexpr utils::Rgba kBlue{0, 0, 255, 255};

Transform box() {
    Transform transform;
    transform.x      = 10.0;
    transform.y      = 10.0;
    transform.width  = 20.0;
    transform.height = 20.0;
    return transform;
}

class ExperimentTest : public ::testing::Test {
   protected:
    void SetUp() override {
        experiment::setUpScene(scene);
        utils::writeTwoPixelPng(tempDir.path() / "red.png", kRed, kRed);
        utils::writeTwoPixelPng(tempDir.path() / "blue.png", kBlue, kBlue);
        target = utils::makeSoftwareTarget(kCanvasSize, kCanvasSize);
    }

    ecs::Entity sprite(const std::string& name, const std::string& image, bool visible = true) {
        const ecs::Entity entity = experiment::createObject(scene, name, visible, box());
        addImage(entity, image);
        return entity;
    }

    void addImage(ecs::Entity entity, const std::string& image) {
        auto [images] = scene.fetch<ecs::AssetStore<Image>>();
        scene.addComponent<experiment::Sprite>(entity,
                                               {.image = images.load(tempDir.path() / image)});
    }

    void upload() {
        scene.resources().get<experiment::RenderContext>().target = target;
        experiment::uploadAssets(scene);
    }

    // One frame as the renderer runs it, returning its markers.
    std::vector<std::string> frame(double seconds = 0.0) {
        scene.resources().get<experiment::Time>().deltaSeconds = seconds;
        auto& markers = scene.resources().get<experiment::FrameMarkers>();
        scene.runPhase(ecs::SystemPhase::PreUpdate);
        scene.runPhase(ecs::SystemPhase::Update);
        scene.runPhase(ecs::SystemPhase::PostUpdate);
        utils::clear(target.get(), kBackground);
        scene.runPhase(ecs::SystemPhase::Render);
        return std::exchange(markers.pending, {});
    }

    utils::Rgba centre() const { return utils::readPixel(target.get(), 20, 20); }

    void emitOn(const std::string& object, const std::string& event, const std::string& marker) {
        experiment::MarkerEmitter emitter;
        emitter.bindings.push_back({object, event, marker});
        scene.addComponent(scene.createEntity(), emitter);
    }

    experiment::Appearance& appearance(ecs::Entity entity) {
        return *scene.components().get<experiment::Appearance>(entity);
    }

    utils::TempDir                tempDir;
    std::shared_ptr<SDL_Renderer> target;
    ecs::Scene                    scene;
};

TEST_F(ExperimentTest, DrawsVisibleSpritesOnly) {
    const ecs::Entity entity = sprite("square", "red.png");
    upload();

    frame();
    EXPECT_EQ(centre(), kRed);

    appearance(entity).visible = false;
    frame();
    EXPECT_EQ(centre(), kBackground);
}

TEST_F(ExperimentTest, DrawsLaterAddedSpritesOnTop) {
    sprite("below", "red.png");
    sprite("above", "blue.png");
    upload();

    frame();

    EXPECT_EQ(centre(), kBlue);
}

TEST_F(ExperimentTest, AppliesOpacity) {
    appearance(sprite("square", "red.png")).opacity = 0.5;
    upload();

    frame();

    EXPECT_GT(centre()[0], 100);
    EXPECT_LT(centre()[0], 160);
}

TEST_F(ExperimentTest, DrawsAndReplacesText) {
    const ecs::Entity entity = experiment::createObject(scene, "label", true, box());
    scene.addComponent(entity, experiment::Text("", box(), {}, 16));
    upload();
    const auto lit = [this] {
        for (int column = 0; column < kCanvasSize; ++column) {
            for (int row = 0; row < kCanvasSize; ++row) {
                if (utils::readPixel(target.get(), column, row) != kBackground) {
                    return true;
                }
            }
        }
        return false;
    };
    frame();
    EXPECT_FALSE(lit());

    experiment::setText(scene, entity, "W");
    frame();

    EXPECT_TRUE(lit());
}

TEST_F(ExperimentTest, RejectsATextThatCannotBeDrawn) {
    EXPECT_THROW(experiment::Text("text", Transform{}, {}, 16), std::invalid_argument);
    EXPECT_THROW(experiment::Text("text", box(), {}, 0), std::invalid_argument);
}

TEST_F(ExperimentTest, BlinkingHidesTheDrawingWithoutHidingTheEntity) {
    scene.addComponent<experiment::Blink>(sprite("square", "red.png"), {.frequencyHz = 1.0});
    emitOn("square", "activate", "on");
    emitOn("square", "deactivate", "off");
    experiment::connectMarkers(scene);
    upload();

    EXPECT_EQ(frame(0.25), std::vector<std::string>{"on"});
    EXPECT_EQ(centre(), kRed);
    EXPECT_TRUE(frame(0.5).empty());
    EXPECT_EQ(centre(), kBackground);
    EXPECT_TRUE(frame(0.5).empty());
    EXPECT_EQ(centre(), kRed);
}

TEST_F(ExperimentTest, LifetimeExpiresThenHidesAndRestartsWhenShownAgain) {
    const ecs::Entity cue = experiment::createObject(scene, "cue", true);
    scene.addComponent<experiment::Lifetime>(cue, {.durationMs = 200});
    emitOn("cue", "expire", "expired");
    emitOn("cue", "deactivate", "off");
    experiment::connectMarkers(scene);

    EXPECT_TRUE(frame(0.15).empty());
    EXPECT_EQ(frame(0.15), (std::vector<std::string>{"expired", "off"}));

    appearance(cue).visible = true;
    EXPECT_TRUE(frame(0.15).empty());
    EXPECT_TRUE(appearance(cue).visible);
    frame(0.15);
    EXPECT_FALSE(appearance(cue).visible);
}

TEST_F(ExperimentTest, AnEntityHiddenFromTheStartEmitsNothing) {
    experiment::createObject(scene, "square", false);
    emitOn("square", "activate", "on");
    emitOn("square", "deactivate", "off");
    experiment::connectMarkers(scene);

    EXPECT_TRUE(frame().empty());
}

TEST_F(ExperimentTest, RejectsBindingsToUnknownTargets) {
    experiment::createObject(scene, "square", true);

    for (const auto& [object, event] :
         {std::pair{"circle", "activate"}, std::pair{"square", "click"},
          std::pair{"square", "expire"}}) {
        ecs::Scene other;
        experiment::setUpScene(other);
        experiment::createObject(other, "square", true);
        experiment::MarkerEmitter emitter;
        emitter.bindings.push_back({object, event, "marker"});
        other.addComponent(other.createEntity(), emitter);

        EXPECT_THROW(experiment::connectMarkers(other), std::runtime_error) << object << event;
    }
}

}  // namespace

namespace {

TEST_F(ExperimentTest, StretchesAndRotatesAnImage) {
    utils::writeTwoPixelPng(tempDir.path() / "halves.png", kRed, kBlue);
    Transform wide;
    wide.x            = 10.0;
    wide.y            = 18.0;
    wide.width        = 20.0;
    wide.height       = 4.0;
    const auto entity = experiment::createObject(scene, "halves", true, wide);
    addImage(entity, "halves.png");
    upload();

    frame();
    EXPECT_EQ(utils::readPixel(target.get(), 12, 19), kRed);
    EXPECT_EQ(utils::readPixel(target.get(), 27, 19), kBlue);

    scene.components().get<Transform>(entity)->rotation = 90.0;
    frame();
    EXPECT_EQ(utils::readPixel(target.get(), 20, 12), kRed);
    EXPECT_EQ(utils::readPixel(target.get(), 20, 27), kBlue);
}

TEST_F(ExperimentTest, ASpriteWithoutImageNeedsNoTransformAndDrawsNothing) {
    scene.addComponent<experiment::Sprite>(experiment::createObject(scene, "empty", true));
    upload();

    frame();

    EXPECT_EQ(centre(), kBackground);
}

TEST_F(ExperimentTest, ThrowsWhenASpriteCannotBeDrawn) {
    sprite("square", "red.png");
    upload();
    scene.resources().get<experiment::RenderContext>().target =
        utils::makeSoftwareTarget(kCanvasSize, kCanvasSize);

    EXPECT_THROW(scene.runPhase(ecs::SystemPhase::Render), std::runtime_error);
}

TEST_F(ExperimentTest, BlinkStaysLitForAFrequencyThatIsNotPositiveAndFinite) {
    const auto entity = experiment::createObject(scene, "square", true);
    scene.addComponent<experiment::Blink>(entity, {.frequencyHz = 1.0});
    auto* blink = scene.components().get<experiment::Blink>(entity);

    for (const double frequency : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                                   std::numeric_limits<double>::quiet_NaN()}) {
        blink->frequencyHz = frequency;
        frame(0.75);
        EXPECT_TRUE(appearance(entity).lit) << frequency;
    }
}

TEST_F(ExperimentTest, BlinkRestartsLitWhenShownAgain) {
    const auto entity = experiment::createObject(scene, "square", true);
    scene.addComponent<experiment::Blink>(entity, {.frequencyHz = 1.0});
    frame(0.75);
    EXPECT_FALSE(appearance(entity).lit);

    appearance(entity).visible = false;
    frame(0.1);
    appearance(entity).visible = true;
    frame(0.25);

    EXPECT_TRUE(appearance(entity).lit);
}

TEST_F(ExperimentTest, LifetimeCountdownIsDroppedWhenSomethingElseHidesTheObject) {
    const auto entity = experiment::createObject(scene, "cue", true);
    scene.addComponent<experiment::Lifetime>(entity, {.durationMs = 200});
    emitOn("cue", "expire", "expired");
    experiment::connectMarkers(scene);
    frame(0.15);

    appearance(entity).visible = false;
    EXPECT_TRUE(frame(0.15).empty());
    appearance(entity).visible = true;

    EXPECT_TRUE(frame(0.15).empty());
    EXPECT_TRUE(appearance(entity).visible);
}

}  // namespace
