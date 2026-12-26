#include <gtest/gtest.h>

#include <datawriter/ExclusiveOutputFile.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "utils/TempDir.hpp"

TEST(ExclusiveOutputFileTest, WritesSingleCharactersAndEmptyBlocks) {
    const utils::TempDir tempDir;
    const auto           path = tempDir.path() / "file.txt";

    ExclusiveOutputFile file;
    file.open(path.string());
    file.stream().put('a');
    file.stream().write("", 0);
    EXPECT_TRUE(file.close());

    std::ifstream input(path);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(input), {}), "a");
}
