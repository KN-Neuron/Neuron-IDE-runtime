#include <gtest/gtest.h>

#include <config/DeviceConfig.hpp>
#include <datawriter/DataFormatStrategyFactory.hpp>
#include <memory>
#include <stdexcept>

namespace {
constexpr double kSampleRateHz = 250.0;

DeviceConfig deviceWithOneChannel() {
    DeviceConfig device;
    device.lsl.expectedChannelCount = 1;
    device.lsl.expectedSampleRateHz = kSampleRateHz;
    device.channels.push_back({0, "Cz", true, "microvolts"});
    return device;
}
}  // namespace

TEST(DataFormatStrategyFactoryTest, CreatesCsvStrategy) {
    const auto strategy = DataFormatStrategyFactory::create("csv", deviceWithOneChannel());
    ASSERT_NE(strategy, nullptr);
    EXPECT_EQ(strategy->fileExtension(), "csv");
}

TEST(DataFormatStrategyFactoryTest, FormatMatchingIsCaseInsensitive) {
    const auto strategy = DataFormatStrategyFactory::create("CSV", deviceWithOneChannel());
    ASSERT_NE(strategy, nullptr);
    EXPECT_EQ(strategy->fileExtension(), "csv");
}

TEST(DataFormatStrategyFactoryTest, CreatesFiffStrategyUnderBothNames) {
    for (const char* format : {"fif", "fiff", "FIF"}) {
        const auto strategy = DataFormatStrategyFactory::create(format, deviceWithOneChannel());
        ASSERT_NE(strategy, nullptr) << format;
        EXPECT_EQ(strategy->fileExtension(), "raw.fif") << format;
    }
}

TEST(DataFormatStrategyFactoryTest, CreatesEdfPlusAndBdfPlusStrategies) {
    EXPECT_EQ(DataFormatStrategyFactory::create("edf", deviceWithOneChannel())->fileExtension(),
              "edf");
    EXPECT_EQ(DataFormatStrategyFactory::create("BDF", deviceWithOneChannel())->fileExtension(),
              "bdf");
}

TEST(DataFormatStrategyFactoryTest, FiffRejectsADeviceItCannotStore) {
    DeviceConfig device          = deviceWithOneChannel();
    device.channels.front().unit = "counts";
    EXPECT_THROW(DataFormatStrategyFactory::create("fif", device), std::invalid_argument);
}

TEST(DataFormatStrategyFactoryTest, UnknownFormatThrows) {
    EXPECT_THROW(DataFormatStrategyFactory::create("parquet", deviceWithOneChannel()),
                 std::invalid_argument);
}

TEST(DataFormatStrategyFactoryTest, EmptyFormatThrows) {
    EXPECT_THROW(DataFormatStrategyFactory::create("", deviceWithOneChannel()),
                 std::invalid_argument);
}
