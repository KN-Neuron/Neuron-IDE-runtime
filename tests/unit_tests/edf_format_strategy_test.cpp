#include <edflib.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <config/DeviceConfig.hpp>
#include <cstddef>
#include <data_structures/EEGData.hpp>
#include <data_structures/Marker.hpp>
#include <datawriter/ChannelInfo.hpp>
#include <datawriter/EDFFormatStrategy.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "utils/TempDir.hpp"

namespace {
namespace fs = std::filesystem;

using Variant = EDFFormatStrategy::Variant;

constexpr double      kRateHz          = 250.0;  // 25 samples per 0.1 s record
constexpr int         kSamplesInRecord = 25;
constexpr long long   kTicksPerSecond  = 10000000;  // EDFlib reports 100 ns units
constexpr double      kStart           = 100.0;
constexpr double      kOzMillivolts    = 0.002;  // Oz sample = kOzMillivolts * index (mV)
constexpr double      kEdfStep         = 0.1;    // µV per EDF digital step
constexpr double      kHalfEdfStep     = 0.0501;
constexpr double      kHalfBdfStep     = 0.0157;  // half of 1/32 µV
constexpr double      kEdfMax          = 3276.7;
constexpr int         kBdfDigitalMax   = 8388607;
constexpr std::size_t kTwoRecords      = 2 * static_cast<std::size_t>(kSamplesInRecord);

struct EdfContents {
    int                                            filetype = -1;
    std::vector<std::string>                       labels;
    std::vector<int>                               samplesPerRecord;
    std::vector<std::string>                       dimensions;
    std::vector<double>                            physicalMax;
    std::vector<int>                               digitalMax;
    long long                                      recordDuration = 0;  // 100 ns units
    long long                                      records        = 0;
    std::string                                    equipment;
    std::vector<std::vector<double>>               samples;      // per signal, µV
    std::vector<std::pair<long long, std::string>> annotations;  // onset in 100 ns units
};

// EDF header fields are space-padded.
std::string trimmed(const char* field) {
    std::string text(field);
    text.erase(text.find_last_not_of(' ') + 1);
    return text;
}

EdfContents readEdf(const fs::path& path) {
    // The header holds 4096 signal slots: far too big for the stack.
    auto header = std::make_unique<edflib_hdr_t>();
    if (edfopen_file_readonly(path.c_str(), header.get(), EDFLIB_READ_ALL_ANNOTATIONS) != 0) {
        throw std::runtime_error("EDFlib cannot read " + path.string() + " (error " +
                                 std::to_string(header->filetype) + ")");
    }

    EdfContents contents;
    contents.filetype       = header->filetype;
    contents.recordDuration = header->datarecord_duration;
    contents.records        = header->datarecords_in_file;
    contents.equipment      = trimmed(header->equipment);
    for (int signal = 0; signal < header->edfsignals; ++signal) {
        const edflib_param_t& param =
            std::span(header->signalparam)[static_cast<std::size_t>(signal)];
        contents.labels.push_back(trimmed(param.label));
        contents.samplesPerRecord.push_back(param.smp_in_datarecord);
        contents.dimensions.push_back(trimmed(param.physdimension));
        contents.physicalMax.push_back(param.phys_max);
        contents.digitalMax.push_back(param.dig_max);

        std::vector<double> values(static_cast<std::size_t>(param.smp_in_file));
        edfread_physical_samples(header->handle, signal, static_cast<int>(values.size()),
                                 values.data());
        contents.samples.push_back(std::move(values));
    }
    for (long long index = 0; index < header->annotations_in_file; ++index) {
        edflib_annotation_t annotation{};
        edf_get_annotation(header->handle, static_cast<int>(index), &annotation);
        contents.annotations.emplace_back(annotation.onset, annotation.annotation);
    }
    edfclose_file(header->handle);
    return contents;
}

DeviceConfig makeDevice(double rateHz = kRateHz) {
    DeviceConfig device;
    device.deviceName               = "Test amp";
    device.lsl.expectedChannelCount = 3;
    device.lsl.expectedSampleRateHz = rateHz;
    device.channels                 = {
        {0, "Fz", true, "microvolts"},
        {1, "Cz", false, "microvolts"},
        {2, "Oz", true, "millivolts"},
    };
    return device;
}

// The info Runtime derives from `device`.
ChannelInfo channelInfo(const DeviceConfig& device) {
    ChannelInfo info;
    info.sampleRateHz = device.lsl.expectedSampleRateHz;
    for (const ChannelConfig& channel : device.channels) {
        if (channel.enabled) {
            info.channels.push_back(channel);
        }
    }
    return info;
}

class EDFFormatStrategyTest : public ::testing::Test {
   protected:
    // Records `sampleCount` samples at exactly kRateHz from kStart: Fz reads
    // `index` µV, Oz `kOzMillivolts * index` mV. Then the markers.
    [[nodiscard]] EdfContents record(Variant variant, std::size_t sampleCount,
                                     const std::vector<Marker>& markers = {}) const {
        {
            EDFFormatStrategy strategy(makeDevice(), variant);
            strategy.open(file().string());
            strategy.writeHeader(channelInfo(makeDevice()));
            for (std::size_t index = 0; index < sampleCount; ++index) {
                const auto value = static_cast<double>(index);
                strategy.writeEEGData({kStart + (value / kRateHz), {value, kOzMillivolts * value}});
            }
            for (const Marker& marker : markers) {
                strategy.writeMarker(marker);
            }
            strategy.close();
        }
        return readEdf(file());
    }

    [[nodiscard]] fs::path file() const { return tempDir.path() / "run.edf"; }

   private:
    utils::TempDir tempDir;
};
}  // namespace

TEST_F(EDFFormatStrategyTest, WritesAnEdfPlusHeader) {
    const auto contents = record(Variant::EdfPlus, kTwoRecords);

    EXPECT_EQ(contents.filetype, EDFLIB_FILETYPE_EDFPLUS);
    EXPECT_EQ(contents.labels, (std::vector<std::string>{"EEG Fz", "EEG Oz"}));
    EXPECT_EQ(contents.samplesPerRecord, (std::vector<int>{kSamplesInRecord, kSamplesInRecord}));
    EXPECT_EQ(contents.recordDuration, kTicksPerSecond / 10);  // 0.1 s
    EXPECT_EQ(contents.dimensions, (std::vector<std::string>{"uV", "uV"}));
    EXPECT_NEAR(contents.physicalMax.front(), kEdfMax, kEdfStep);
    EXPECT_EQ(contents.equipment, "Test amp");
}

TEST_F(EDFFormatStrategyTest, WritesABdfPlusHeaderWith24BitSamples) {
    const auto contents = record(Variant::BdfPlus, kTwoRecords);

    EXPECT_EQ(contents.filetype, EDFLIB_FILETYPE_BDFPLUS);
    EXPECT_EQ(contents.digitalMax.front(), kBdfDigitalMax);
}

// The largest distance between `values` and what record() wrote for signal
// `signal` (Fz = index µV, Oz = 1000 * kOzMillivolts * index µV).
double largestError(const std::vector<double>& values, std::size_t signal) {
    constexpr double kMicrovoltsPerMillivolt = 1000.0;
    const double     scale = signal == 0 ? 1.0 : kOzMillivolts * kMicrovoltsPerMillivolt;
    double           error = 0.0;
    for (std::size_t index = 0; index < values.size(); ++index) {
        error = std::max(error, std::abs(values[index] - (scale * static_cast<double>(index))));
    }
    return error;
}

TEST_F(EDFFormatStrategyTest, StoresEdfSamplesInMicrovoltsRoundedToTheNearestStep) {
    const auto contents = record(Variant::EdfPlus, kTwoRecords);

    ASSERT_EQ(contents.samples.size(), 2U);
    ASSERT_EQ(contents.samples.front().size(), kTwoRecords);
    EXPECT_LE(largestError(contents.samples[0], 0), kHalfEdfStep);
    EXPECT_LE(largestError(contents.samples[1], 1), kHalfEdfStep);
}

TEST_F(EDFFormatStrategyTest, StoresBdfSamplesInMicrovoltsRoundedToTheNearestStep) {
    const auto contents = record(Variant::BdfPlus, kTwoRecords);

    ASSERT_EQ(contents.samples.size(), 2U);
    ASSERT_EQ(contents.samples.front().size(), kTwoRecords);
    EXPECT_LE(largestError(contents.samples[0], 0), kHalfBdfStep);
    EXPECT_LE(largestError(contents.samples[1], 1), kHalfBdfStep);
}

TEST_F(EDFFormatStrategyTest, DropsAnIncompleteLastRecord) {
    const auto contents = record(Variant::EdfPlus, kTwoRecords + 10);

    EXPECT_EQ(contents.records, 2);
    EXPECT_EQ(contents.samples.front().size(), kTwoRecords);
}

TEST_F(EDFFormatStrategyTest, ClipsSamplesOutsideTheRange) {
    {
        EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
        strategy.open(file().string());
        strategy.writeHeader(channelInfo(makeDevice()));
        constexpr double kTooHigh = 5000.0;  // µV
        for (int index = 0; index < kSamplesInRecord; ++index) {
            strategy.writeEEGData({kStart, {kTooHigh, 0.0}});
        }
        strategy.close();
    }

    EXPECT_NEAR(readEdf(file()).samples.front().front(), kEdfMax, kEdfStep);
}

TEST_F(EDFFormatStrategyTest, WritesMarkersAsAnnotations) {
    constexpr double kHalfSecond = 0.5;
    const auto       contents    = record(Variant::EdfPlus, kTwoRecords * 5,
                                          {{"start", kStart}, {"stim:on", kStart + kHalfSecond}});

    EXPECT_EQ(contents.annotations, (std::vector<std::pair<long long, std::string>>{
                                        {0, "start"}, {kTicksPerSecond / 2, "stim:on"}}));
}

TEST_F(EDFFormatStrategyTest, NamesUnnamedMarkersUnknown) {
    const auto contents = record(Variant::EdfPlus, kTwoRecords, {{"", kStart}});

    ASSERT_EQ(contents.annotations.size(), 1U);
    EXPECT_EQ(contents.annotations.front().second, "unknown");
}

TEST_F(EDFFormatStrategyTest, CutsLongMarkerNamesWithoutSplittingACharacter) {
    const std::string prefix(39, 'a');
    const auto contents = record(Variant::EdfPlus, kTwoRecords, {{prefix + "\xC5\x9B", kStart}});

    ASSERT_EQ(contents.annotations.size(), 1U);
    EXPECT_EQ(contents.annotations.front().second, prefix);  // "ś" would end at byte 41
}

TEST_F(EDFFormatStrategyTest, SkipsMarkersBeforeTheFirstSample) {
    const auto contents =
        record(Variant::EdfPlus, kTwoRecords, {{"early", kStart - 1.0}, {"start", kStart}});

    ASSERT_EQ(contents.annotations.size(), 1U);
    EXPECT_EQ(contents.annotations.front().second, "start");
}

TEST_F(EDFFormatStrategyTest, KeepsAtMostEightMarkersPerRecord) {
    std::vector<Marker> markers;
    for (char name = 'a'; name <= 'j'; ++name) {
        markers.push_back({std::string(1, name), kStart});
    }
    const auto contents = record(Variant::EdfPlus, kSamplesInRecord, markers);

    ASSERT_EQ(contents.annotations.size(), 8U);
    EXPECT_EQ(contents.annotations.front().second, "a");
    EXPECT_EQ(contents.annotations.back().second, "h");
}

TEST_F(EDFFormatStrategyTest, StoresNotANumberAsZero) {
    {
        EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
        strategy.open(file().string());
        strategy.writeHeader(channelInfo(makeDevice()));
        constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
        for (int index = 0; index < kSamplesInRecord; ++index) {
            strategy.writeEEGData({kStart + (index / kRateHz), {kNaN, 0.0}});
        }
        strategy.close();
    }

    EXPECT_NEAR(readEdf(file()).samples.front().front(), 0.0, kEdfStep);
}

TEST_F(EDFFormatStrategyTest, RefusesToOverwriteAnExistingFile) {
    std::ofstream(file()) << "previous recording";

    EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
    EXPECT_THROW(strategy.open(file().string()), std::system_error);

    std::ifstream input(file());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(input), {}), "previous recording");
}

TEST(EDFFormatStrategyConfigTest, UsesTheFileExtensionOfTheVariant) {
    EXPECT_EQ(EDFFormatStrategy(makeDevice(), Variant::EdfPlus).fileExtension(), "edf");
    EXPECT_EQ(EDFFormatStrategy(makeDevice(), Variant::BdfPlus).fileExtension(), "bdf");
}

TEST(EDFFormatStrategyConfigTest, PicksTheShortestWholeRecordOfAtLeastATenthOfASecond) {
    utils::TempDir tempDir;
    const fs::path path = tempDir.path() / "run.edf";
    {
        constexpr double  kRate256      = 256.0;
        constexpr int     kSamplesAt256 = 32;  // 0.125 s
        EDFFormatStrategy strategy(makeDevice(kRate256), Variant::EdfPlus);
        strategy.open(path.string());
        strategy.writeHeader(channelInfo(makeDevice(kRate256)));
        // EDFlib's reader refuses a file without a data record.
        for (int index = 0; index < kSamplesAt256; ++index) {
            strategy.writeEEGData({kStart, {0.0, 0.0}});
        }
        strategy.close();
    }

    const auto contents = readEdf(path);
    EXPECT_EQ(contents.samplesPerRecord.front(), 32);
    EXPECT_EQ(contents.recordDuration, kTicksPerSecond / 8);
}

TEST(EDFFormatStrategyConfigTest, RejectsARateNoRecordHoldsWholeSamplesOf) {
    EXPECT_THROW(EDFFormatStrategy(makeDevice(std::numbers::pi), Variant::EdfPlus),
                 std::invalid_argument);
}

TEST(EDFFormatStrategyConfigTest, RejectsUnitsThatAreNotVoltages) {
    DeviceConfig device          = makeDevice();
    device.channels.front().unit = "counts";
    EXPECT_THROW(EDFFormatStrategy(device, Variant::EdfPlus), std::invalid_argument);
}

TEST(EDFFormatStrategyConfigTest, RejectsADeviceWithoutEnabledChannels) {
    DeviceConfig device = makeDevice();
    for (ChannelConfig& channel : device.channels) {
        channel.enabled = false;
    }
    EXPECT_THROW(EDFFormatStrategy(device, Variant::EdfPlus), std::invalid_argument);
}

TEST_F(EDFFormatStrategyTest, StoresLabelsAsAtMostSixteenAsciiCharacters) {
    DeviceConfig device = makeDevice();
    device.channels.front().label =
        "\xC2\xB5"
        "ABCDEFGHIJKLMNOP";  // starts with "µ"
    {
        EDFFormatStrategy strategy(device, Variant::EdfPlus);
        strategy.open(file().string());
        strategy.writeHeader(channelInfo(device));
        for (int index = 0; index < kSamplesInRecord; ++index) {
            strategy.writeEEGData({kStart + (index / kRateHz), {0.0, 0.0}});
        }
        strategy.close();
    }

    EXPECT_EQ(readEdf(file()).labels.front(), "EEG ?ABCDEFGHIJK");
}

TEST_F(EDFFormatStrategyTest, SkipsSamplesWithTheWrongChannelCount) {
    {
        EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
        strategy.writeEEGData({kStart, {0.0, 0.0}});  // before open(): ignored
        strategy.open(file().string());
        strategy.writeHeader(channelInfo(makeDevice()));
        strategy.writeEEGData({kStart, {1.0}});
        strategy.writeEEGData({kStart, {1.0}});
        for (int index = 0; index < kSamplesInRecord; ++index) {
            strategy.writeEEGData({kStart + (index / kRateHz), {0.0, 0.0}});
        }
        strategy.close();
    }

    EXPECT_EQ(readEdf(file()).records, 1);
}

TEST_F(EDFFormatStrategyTest, KeepsMarkersPlacedAfterTheLastRecord) {
    const auto contents = record(Variant::EdfPlus, kSamplesInRecord, {{"late", kStart + 1.0}});

    ASSERT_EQ(contents.annotations.size(), 1U);
    EXPECT_EQ(contents.annotations.front().first, kTicksPerSecond);
}

TEST_F(EDFFormatStrategyTest, FinishesAFileWithMarkersButNoWholeRecord) {
    EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
    strategy.open(file().string());
    strategy.writeHeader(channelInfo(makeDevice()));
    strategy.writeMarker({"start", kStart});

    EXPECT_NO_THROW(strategy.close());
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the gtest macros
TEST(EDFFormatStrategyConfigTest, LeavesNoFileWhenEdflibCannotCreateIt) {
    constexpr int                                   kEdflibMaxFiles = 64;
    const utils::TempDir                            tempDir;
    std::vector<std::unique_ptr<EDFFormatStrategy>> open;
    for (int index = 0; index < kEdflibMaxFiles; ++index) {
        open.push_back(std::make_unique<EDFFormatStrategy>(makeDevice(), Variant::EdfPlus));
        open.back()->open((tempDir.path() / (std::to_string(index) + ".edf")).string());
    }

    const fs::path    path = tempDir.path() / "one_too_many.edf";
    EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
    EXPECT_THROW(strategy.open(path.string()), std::runtime_error);
    EXPECT_FALSE(fs::exists(path));
}

TEST_F(EDFFormatStrategyTest, RejectsChannelInfoThatDoesNotMatchTheConfig) {
    EDFFormatStrategy strategy(makeDevice(), Variant::EdfPlus);
    strategy.open(file().string());

    ChannelInfo info = channelInfo(makeDevice());
    info.channels.pop_back();
    EXPECT_THROW(strategy.writeHeader(info), std::invalid_argument);
}
