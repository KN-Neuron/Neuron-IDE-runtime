#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "parser/Parser.hpp"
#include "utils/ParserTestUtils.hpp"

TEST(ParserFileTest, ThrowsWhenFileDoesNotExist) {
    EXPECT_THROW(Parser::parse("/nonexistent/path/scene.pb"), std::runtime_error);
}

TEST(ParserFileTest, ReturnsNonNullSceneForValidFile) {
    auto              scene = utils::buildSimpleScene();
    const std::string path  = (std::filesystem::temp_directory_path() / "valid_scene.pb").string();
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        scene.SerializeToOstream(&out);
    }

    auto result = Parser::parse(path);
    ASSERT_NE(result, nullptr);

    std::filesystem::remove(path);
}

// Bindings are resolved while the file is parsed, so this also checks they can name object events.
TEST(MarkerEmitterIntegration, MarksAnObjectActivatingAndDeactivating) {
    NeuronIDE::Scene proto;
    proto.set_project_name("Markers");
    auto* stimulus = proto.add_scene_objects();
    stimulus->set_name("Stimulus");
    stimulus->set_is_visible(false);
    auto* emitter = proto.add_scene_objects();
    emitter->set_name("Emitter");
    emitter->set_is_visible(true);
    auto* bindings = emitter->add_components()->mutable_marker_emitter();
    for (const auto& [event, marker] :
         {std::pair{"activate", "stimulus_on"}, std::pair{"deactivate", "stimulus_off"}}) {
        auto* binding = bindings->add_bindings();
        binding->set_target_object("Stimulus");
        binding->set_target_event(event);
        binding->set_marker_name(marker);
    }

    const auto scene      = utils::parseProtoScene(proto);
    auto*      appearance = utils::componentOf<experiment::Appearance>(*scene, "Stimulus");

    EXPECT_TRUE(utils::runFrame(*scene).empty());
    appearance->visible = true;
    EXPECT_EQ(utils::runFrame(*scene), std::vector<std::string>{"stimulus_on"});
    EXPECT_TRUE(utils::runFrame(*scene).empty());
    appearance->visible = false;
    EXPECT_EQ(utils::runFrame(*scene), std::vector<std::string>{"stimulus_off"});
}
