#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "neuronide.pb.h"
#include "parser/Parser.hpp"
#include "utils/ParserTestUtils.hpp"

namespace {
constexpr int kMultipleObjects  = 5;
constexpr int kLargeObjectCount = 500;

constexpr double kPosX        = 10.5;
constexpr double kPosY        = 20.25;
constexpr double kWidth       = 64.0;
constexpr double kHeight      = 128.0;
constexpr double kRotation    = 45.0;
constexpr double kNegPosX     = -50.0;
constexpr double kNegPosY     = -100.0;
constexpr double kNegRotation = -90.0;

constexpr double kBlinkFreq2Hz = 2.0;
}  // namespace

//  Grupa: Parser -- nazwa projektu (Scene.project_name)
TEST(ParserSceneNameTest, SetsProjectName) {
    auto scene  = utils::buildSimpleScene({.projectName = "MojProjekt"});
    auto result = utils::parseProtoScene(scene);
    EXPECT_EQ(result->resources().get<experiment::ExperimentInfo>().name, "MojProjekt");
}

TEST(ParserSceneNameTest, EmptyProjectNameThrowsError) {
    auto scene = utils::buildSimpleScene({.projectName = ""});
    EXPECT_THROW(utils::parseProtoScene(scene), std::invalid_argument);
}

//  Grupa: Parser -- liczba obiektow sceny
TEST(ParserObjectCountTest, EmptySceneHasNoObjects) {
    NeuronIDE::Scene protoScene;
    protoScene.set_project_name("EmptyScene");
    auto result = utils::parseProtoScene(protoScene);
    EXPECT_EQ(utils::objectCount(*result), 0U);
}

TEST(ParserObjectCountTest, SingleObjectIsLoaded) {
    auto scene  = utils::buildSimpleScene({.projectName = "P", .objectName = "Obj1"});
    auto result = utils::parseProtoScene(scene);
    EXPECT_EQ(utils::objectCount(*result), 1U);
}

TEST(ParserObjectCountTest, MultipleObjectsAreAllLoaded) {
    NeuronIDE::Scene scene;
    scene.set_project_name("Multi");

    for (int i = 0; i < kMultipleObjects; ++i) {
        auto* obj = scene.add_scene_objects();
        obj->set_name("Obj" + std::to_string(i));
        obj->set_is_visible(true);
    }

    auto result = utils::parseProtoScene(scene);
    EXPECT_EQ(static_cast<int>(utils::objectCount(*result)), kMultipleObjects);
}

//  Grupa: Parser -- atrybuty SceneObject
TEST(ParserSceneObjectTest, ObjectNameIsCorrect) {
    auto scene  = utils::buildSimpleScene({.projectName = "P", .objectName = "MojaRakieta"});
    auto result = utils::parseProtoScene(scene);
    EXPECT_TRUE(experiment::findByName(*result, "MojaRakieta").has_value());
}

TEST(ParserSceneObjectTest, ObjectIsActiveWhenIsVisibleTrue) {
    auto scene =
        utils::buildSimpleScene({.projectName = "P", .objectName = "Obj", .isVisible = true});
    auto result = utils::parseProtoScene(scene);
    EXPECT_TRUE(utils::componentOf<experiment::Appearance>(*result, "Obj")->visible);
}

TEST(ParserSceneObjectTest, ObjectIsInactiveWhenIsVisibleFalse) {
    auto scene =
        utils::buildSimpleScene({.projectName = "P", .objectName = "Obj", .isVisible = false});
    auto result = utils::parseProtoScene(scene);
    EXPECT_FALSE(utils::componentOf<experiment::Appearance>(*result, "Obj")->visible);
}

TEST(ParserSceneObjectTest, ObjectsPreserveInsertionOrder) {
    NeuronIDE::Scene scene;
    scene.set_project_name("Order");
    const std::vector<std::string> names = {"Alpha", "Beta", "Gamma"};
    for (const auto& name : names) {
        auto* obj = scene.add_scene_objects();
        obj->set_name(name);
    }
    auto result = utils::parseProtoScene(scene);
    ASSERT_EQ(utils::objectCount(*result), names.size());
    auto [loaded] = result->fetch<ecs::Query<experiment::Name>>();
    std::vector<std::string> order;
    for (const auto& [entity, name] : loaded) {
        order.push_back(name->value);
    }
    EXPECT_EQ(order, names);
}

//  Grupa: Parser -- Transform
TEST(ParserTransformTest, TransformFieldsAreParsedCorrectly) {
    NeuronIDE::Scene scene;
    scene.set_project_name("TransformTest");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Sprite");
    obj->set_is_visible(true);

    auto* tra = obj->mutable_transform();
    tra->set_x(kPosX);
    tra->set_y(kPosY);
    tra->set_width(kWidth);
    tra->set_height(kHeight);
    tra->set_rotation(kRotation);

    auto result = utils::parseProtoScene(scene);
    ASSERT_EQ(utils::objectCount(*result), 1U);

    const auto& transform = *utils::componentOf<experiment::Transform>(*result, "Sprite");
    EXPECT_DOUBLE_EQ(transform.x, kPosX);
    EXPECT_DOUBLE_EQ(transform.y, kPosY);
    EXPECT_DOUBLE_EQ(transform.width, kWidth);
    EXPECT_DOUBLE_EQ(transform.height, kHeight);
    EXPECT_DOUBLE_EQ(transform.rotation, kRotation);
}

TEST(ParserTransformTest, DefaultTransformIsZeroWhenNotProvided) {
    NeuronIDE::Scene scene;
    scene.set_project_name("NoTransform");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Bezpozycyjny");
    obj->set_is_visible(true);

    auto result = utils::parseProtoScene(scene);
    ASSERT_EQ(utils::objectCount(*result), 1U);

    const auto& transform = *utils::componentOf<experiment::Transform>(*result, "Bezpozycyjny");
    EXPECT_DOUBLE_EQ(transform.x, 0.0);
    EXPECT_DOUBLE_EQ(transform.y, 0.0);
    EXPECT_DOUBLE_EQ(transform.width, 0.0);
    EXPECT_DOUBLE_EQ(transform.height, 0.0);
    EXPECT_DOUBLE_EQ(transform.rotation, 0.0);
}

TEST(ParserTransformTest, NegativeTransformValuesAreAccepted) {
    NeuronIDE::Scene scene;
    scene.set_project_name("NegTrans");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Ujemny");
    obj->set_is_visible(true);
    auto* tra = obj->mutable_transform();
    tra->set_x(kNegPosX);
    tra->set_y(kNegPosY);
    tra->set_rotation(kNegRotation);

    auto        result    = utils::parseProtoScene(scene);
    const auto& transform = *utils::componentOf<experiment::Transform>(*result, "Ujemny");
    EXPECT_DOUBLE_EQ(transform.x, kNegPosX);
    EXPECT_DOUBLE_EQ(transform.y, kNegPosY);
    EXPECT_DOUBLE_EQ(transform.rotation, kNegRotation);
}

//  Grupa: Parser -- komponenty
TEST(ParserComponentTest, ObjectWithNoComponentsGetsNone) {
    NeuronIDE::Scene scene;
    scene.set_project_name("NoComp");
    scene.add_scene_objects()->set_name("PustyObiekt");

    auto result = utils::parseProtoScene(scene);

    EXPECT_EQ(utils::componentOf<experiment::Blink>(*result, "PustyObiekt"), nullptr);
    EXPECT_EQ(utils::componentOf<experiment::Sprite>(*result, "PustyObiekt"), nullptr);
}

TEST(ParserComponentTest, BlinkIsCreatedWithItsFrequency) {
    auto scene =
        utils::buildSimpleScene({.objectName = "Mrugacz", .blinkFrequency = kBlinkFreq2Hz});
    auto result = utils::parseProtoScene(scene);

    const auto* blink = utils::componentOf<experiment::Blink>(*result, "Mrugacz");
    ASSERT_NE(blink, nullptr);
    EXPECT_DOUBLE_EQ(blink->frequencyHz, kBlinkFreq2Hz);
}

TEST(ParserComponentTest, LifetimeIsCreatedWithItsDuration) {
    NeuronIDE::Scene scene;
    scene.set_project_name("Lifetime");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Cue");
    obj->add_components()->mutable_lifetime()->set_duration_ms(200);

    auto result = utils::parseProtoScene(scene);

    const auto* lifetime = utils::componentOf<experiment::Lifetime>(*result, "Cue");
    ASSERT_NE(lifetime, nullptr);
    EXPECT_EQ(lifetime->durationMs, 200U);
}

TEST(ParserComponentTest, LifetimeWithoutADurationThrows) {
    NeuronIDE::Scene scene;
    scene.set_project_name("Lifetime");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Cue");
    obj->add_components()->mutable_lifetime();

    EXPECT_THROW(utils::parseProtoScene(scene), std::invalid_argument);
}

TEST(ParserComponentTest, LifetimeDurationIsLimited) {
    const auto parse = [](std::uint32_t duration) {
        NeuronIDE::Scene scene;
        scene.set_project_name("Lifetime");
        auto* obj = scene.add_scene_objects();
        obj->set_name("Cue");
        obj->add_components()->mutable_lifetime()->set_duration_ms(duration);
        return utils::parseProtoScene(scene);
    };

    EXPECT_NO_THROW(parse(1));
    EXPECT_NO_THROW(parse(experiment::Lifetime::kMaxDurationMs));
    EXPECT_THROW(parse(experiment::Lifetime::kMaxDurationMs + 1), std::invalid_argument);
}

TEST(ParserComponentTest, ScriptComponentIsRejected) {
    NeuronIDE::Scene scene;
    scene.set_project_name("Scripted");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Trial");
    obj->add_components()->mutable_script()->set_script_path("trial.py");

    EXPECT_THROW(utils::parseProtoScene(scene), std::runtime_error);
}

TEST(ParserComponentTest, UnknownComponentTypeIsIgnored) {
    NeuronIDE::Scene scene;
    scene.set_project_name("UnknownComp");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Obiekt");
    obj->add_components();  // pusty Component, brak oneof

    EXPECT_NO_THROW(utils::parseProtoScene(scene));
}

TEST(ParserComponentTest, DuplicateComponentTypeThrows) {
    NeuronIDE::Scene scene;
    scene.set_project_name("DupComp");
    auto* obj = scene.add_scene_objects();
    obj->set_name("Zduplikowany");
    obj->set_is_visible(true);

    obj->add_components()->mutable_blinker()->set_blink_frequency_hz(1.0);
    obj->add_components()->mutable_blinker()->set_blink_frequency_hz(kBlinkFreq2Hz);

    std::stringstream stream;
    scene.SerializeToOstream(&stream);

    EXPECT_THROW(Parser::parseStream(stream), std::runtime_error);
}

TEST(ParserComponentTest, MultipleObjectsEachHaveTheirOwnComponents) {
    NeuronIDE::Scene scene;
    scene.set_project_name("IndepComp");
    for (int i = 0; i < 3; ++i) {
        auto* obj = scene.add_scene_objects();
        obj->set_name("Obj" + std::to_string(i));
        obj->set_is_visible(true);
        obj->add_components()->mutable_blinker()->set_blink_frequency_hz(
            static_cast<double>(i + 1));
    }
    auto result   = utils::parseProtoScene(scene);
    auto [blinks] = result->fetch<ecs::Query<experiment::Blink>>();
    EXPECT_EQ(blinks.size(), 3U);
}

//  Grupa: Parser -- scenariusze brzegowe
TEST(ParserEdgeCaseTest, ObjectWithEmptyNameThrowsError) {
    NeuronIDE::Scene scene;
    scene.set_project_name("EmptyObjName");
    auto* obj = scene.add_scene_objects();
    obj->set_name("");
    obj->set_is_visible(true);

    EXPECT_THROW(utils::parseProtoScene(scene), std::invalid_argument);
}

TEST(ParserEdgeCaseTest, LargeNumberOfObjectsIsHandled) {
    NeuronIDE::Scene scene;
    scene.set_project_name("LargeScene");
    for (int i = 0; i < kLargeObjectCount; ++i) {
        auto* obj = scene.add_scene_objects();
        obj->set_name("O" + std::to_string(i));
        obj->set_is_visible(i % 2 == 0);
        obj->add_components()->mutable_blinker()->set_blink_frequency_hz(static_cast<double>(i));
    }
    auto result = utils::parseProtoScene(scene);
    EXPECT_EQ(static_cast<int>(utils::objectCount(*result)), kLargeObjectCount);
}

TEST(ParserEdgeCaseTest, BlinkFrequencyZeroIsValid) {
    auto scene = utils::buildSimpleScene(
        {.projectName = "P", .objectName = "ZeroHz", .isVisible = true, .blinkFrequency = 0.0});
    auto result = utils::parseProtoScene(scene);
    ASSERT_EQ(utils::objectCount(*result), 1U);
    EXPECT_NE(utils::componentOf<experiment::Blink>(*result, "ZeroHz"), nullptr);
}

TEST(ParserEdgeCaseTest, ParserReturnsDifferentObjectEachCall) {
    auto              scene = utils::buildSimpleScene();
    std::stringstream ss1;
    scene.SerializeToOstream(&ss1);
    std::stringstream ss2;
    scene.SerializeToOstream(&ss2);

    auto resultA = Parser::parseStream(ss1);
    auto resultB = Parser::parseStream(ss2);
    EXPECT_NE(resultA.get(), resultB.get());
}
