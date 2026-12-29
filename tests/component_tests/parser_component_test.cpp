#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "parser/SceneParser.hpp"
#include "scene/Scene.hpp"
#include "scene/SceneObject.hpp"
#include "scene/components/BlinkComponent.hpp"
#include "utils/ParserTestUtils.hpp"

TEST(ParserFileTest, ThrowsWhenFileDoesNotExist) {
    EXPECT_THROW(scene_parser::parse("/nonexistent/path/scene.pb"), std::runtime_error);
}

TEST(ParserFileTest, ReturnsNonNullSceneForValidFile) {
    auto              scene = utils::buildSimpleScene();
    const std::string path  = (std::filesystem::temp_directory_path() / "valid_scene.pb").string();
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        scene.SerializeToOstream(&out);
    }

    auto result = scene_parser::parse(path);
    ASSERT_NE(result, nullptr);

    std::filesystem::remove(path);
}