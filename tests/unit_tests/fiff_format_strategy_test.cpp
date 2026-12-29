#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <config/DeviceConfig.hpp>
#include <cstddef>
#include <cstdint>
#include <data_structures/EEGData.hpp>
#include <data_structures/Marker.hpp>
#include <datawriter/ChannelInfo.hpp>
#include <datawriter/FIFFFormatStrategy.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "utils/TempDir.hpp"

namespace {
namespace fs = std::filesystem;

// FIFF numbers the tests look for (mne/_fiff/constants.py).
constexpr std::int32_t kBlockMeas           = 100;
constexpr std::int32_t kBlockMeasInfo       = 101;
constexpr std::int32_t kBlockRawData        = 102;
constexpr std::int32_t kBlockMneAnnotations = 3810;
constexpr std::int32_t kTagFileId           = 100;
constexpr std::int32_t kTagBlockStart       = 104;
constexpr std::int32_t kTagBlockEnd         = 105;
constexpr std::int32_t kTagNop              = 108;
constexpr std::int32_t kTagNchan            = 200;
constexpr std::int32_t kTagSfreq            = 201;
constexpr std::int32_t kTagChInfo           = 203;
constexpr std::int32_t kTagComment          = 206;
constexpr std::int32_t kTagDataBuffer       = 300;
constexpr std::int32_t kTagAnnotationOnsets = 3568;
constexpr std::int32_t kTagAnnotationEnds   = 3569;
constexpr std::int32_t kNextNone            = -1;
constexpr std::int32_t kEegChannel          = 2;
constexpr std::int32_t kUnitVolt            = 107;

constexpr std::size_t kWordBytes      = 4;
constexpr std::size_t kTagHeaderBytes = 16;
constexpr std::size_t kBitsPerByte    = 8;
// Offsets into a 96-byte fiffChInfoRec.
constexpr std::size_t kChInfoBytes      = 96;
constexpr std::size_t kChInfoKind       = 8;
constexpr std::size_t kChInfoCal        = 16;
constexpr std::size_t kChInfoLocation   = 24;
constexpr std::size_t kChInfoUnit       = 72;
constexpr std::size_t kChInfoUnitMul    = 76;
constexpr std::size_t kChInfoNameOffset = 80;

constexpr double kRateHz      = 4.0;  // one FIFF_DATA_BUFFER per 4 samples
constexpr double kStart       = 100.0;
constexpr double kSecondValue = -0.5;  // second channel's sample = kSecondValue * index
constexpr double kMicro       = 1e-6;
constexpr double kMilli       = 1e-3;

struct Tag {
    std::int32_t      kind = 0;
    std::int32_t      type = 0;
    std::int32_t      next = 0;
    std::vector<char> data;

    [[nodiscard]] std::int32_t intAt(std::size_t offset) const {
        std::uint32_t value = 0;
        for (std::size_t byte = 0; byte < kWordBytes; ++byte) {
            value = (value << kBitsPerByte) | static_cast<unsigned char>(data.at(offset + byte));
        }
        return static_cast<std::int32_t>(value);
    }
    [[nodiscard]] float floatAt(std::size_t offset) const {
        return std::bit_cast<float>(static_cast<std::uint32_t>(intAt(offset)));
    }
    [[nodiscard]] std::vector<float> floats() const {
        std::vector<float> values;
        for (std::size_t offset = 0; offset < data.size(); offset += kWordBytes) {
            values.push_back(floatAt(offset));
        }
        return values;
    }
    [[nodiscard]] std::string text() const { return {data.begin(), data.end()}; }
    // The NUL-terminated string at `offset`.
    [[nodiscard]] std::string cString(std::size_t offset) const {
        const auto begin = data.begin() + static_cast<std::ptrdiff_t>(offset);
        return {begin, std::find(begin, data.end(), '\0')};
    }
};

std::vector<char> slice(const std::vector<char>& bytes, std::size_t offset, std::size_t size) {
    const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(offset);
    return {begin, begin + static_cast<std::ptrdiff_t>(size)};
}

std::vector<Tag> readTags(const fs::path& path) {
    std::ifstream           input(path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(input),
                                  std::istreambuf_iterator<char>()};

    std::vector<Tag> tags;
    std::size_t      position = 0;
    while (position + kTagHeaderBytes <= bytes.size()) {
        Tag header;
        header.data     = slice(bytes, position, kTagHeaderBytes);
        const auto size = static_cast<std::size_t>(header.intAt(2 * kWordBytes));
        position += kTagHeaderBytes;
        if (position + size > bytes.size()) {
            ADD_FAILURE() << "tag " << header.intAt(0) << " runs past the end of the file";
            return tags;
        }
        tags.push_back({.kind = header.intAt(0),
                        .type = header.intAt(kWordBytes),
                        .next = header.intAt(3 * kWordBytes),
                        .data = slice(bytes, position, size)});
        position += size;
    }
    EXPECT_EQ(position, bytes.size()) << "trailing bytes after the last tag";
    return tags;
}

std::vector<const Tag*> tagsOfKind(const std::vector<Tag>& tags, std::int32_t wantedKind) {
    std::vector<const Tag*> found;
    for (const Tag& tag : tags) {
        if (tag.kind == wantedKind) {
            found.push_back(&tag);
        }
    }
    return found;
}

// The block kinds that are open at `target`, outermost first.
std::vector<std::int32_t> enclosingBlocks(const std::vector<Tag>& tags, const Tag* target) {
    std::vector<std::int32_t> open;
    for (const Tag& tag : tags) {
        if (&tag == target) {
            break;
        }
        if (tag.kind == kTagBlockStart) {
            open.push_back(tag.intAt(0));
        } else if (tag.kind == kTagBlockEnd && !open.empty()) {
            open.pop_back();
        }
    }
    return open;
}

// `count` timestamps from kStart at exactly kRateHz.
std::vector<double> sampleTimes(std::size_t count) {
    std::vector<double> timestamps;
    timestamps.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        timestamps.push_back(kStart + (static_cast<double>(index) / kRateHz));
    }
    return timestamps;
}

DeviceConfig makeDevice() {
    DeviceConfig device;
    device.deviceName               = "Test amp";
    device.lsl.expectedChannelCount = 3;
    device.lsl.expectedSampleRateHz = kRateHz;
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

class FIFFFormatStrategyTest : public ::testing::Test {
   protected:
    // Records `sampleCount` samples at exactly kRateHz from kStart, then the
    // markers, and returns the file's tags.
    [[nodiscard]] std::vector<Tag> record(std::size_t                sampleCount,
                                          const std::vector<Marker>& markers = {}) const {
        return recordAt(sampleTimes(sampleCount), markers);
    }

    [[nodiscard]] std::vector<Tag> recordAt(const std::vector<double>& timestamps,
                                            const std::vector<Marker>& markers) const {
        {
            FIFFFormatStrategy strategy(makeDevice());
            strategy.open(file().string());
            strategy.writeHeader(channelInfo(makeDevice()));
            for (std::size_t index = 0; index < timestamps.size(); ++index) {
                const auto value = static_cast<double>(index);
                strategy.writeEEGData({timestamps[index], {value, kSecondValue * value}});
            }
            for (const Marker& marker : markers) {
                strategy.writeMarker(marker);
            }
            strategy.close();
        }
        return readTags(file());
    }

    [[nodiscard]] fs::path file() const { return tempDir.path() / "run.raw.fif"; }

   private:
    utils::TempDir tempDir;
};

// The single tag of `wantedKind`, or a test failure.
const Tag& onlyTag(const std::vector<Tag>& tags, std::int32_t wantedKind) {
    const auto found = tagsOfKind(tags, wantedKind);
    if (found.size() != 1) {
        throw std::runtime_error("expected one tag of kind " + std::to_string(wantedKind) +
                                 ", found " + std::to_string(found.size()));
    }
    return *found.front();
}
}  // namespace

TEST_F(FIFFFormatStrategyTest, StartsWithAFileIdAndEndsWithTheLastTag) {
    const auto tags = record(0);

    ASSERT_FALSE(tags.empty());
    EXPECT_EQ(tags.front().kind, kTagFileId);
    EXPECT_EQ(tags.back().kind, kTagNop);
    EXPECT_EQ(tags.back().next, kNextNone);
}

TEST_F(FIFFFormatStrategyTest, DescribesTheEnabledChannelsInTheMeasurementInfo) {
    const auto tags = record(0);

    const Tag& nchan = onlyTag(tags, kTagNchan);
    EXPECT_EQ(nchan.intAt(0), 2);
    EXPECT_EQ(enclosingBlocks(tags, &nchan),
              (std::vector<std::int32_t>{kBlockMeas, kBlockMeasInfo}));
    EXPECT_FLOAT_EQ(onlyTag(tags, kTagSfreq).floatAt(0), static_cast<float>(kRateHz));
    EXPECT_EQ(onlyTag(tags, kTagComment).text(), "Test amp");

    std::vector<std::string> names;
    for (const Tag* channel : tagsOfKind(tags, kTagChInfo)) {
        names.push_back(channel->cString(kChInfoNameOffset));
    }
    EXPECT_EQ(names, (std::vector<std::string>{"Fz", "Oz"}));
}

TEST_F(FIFFFormatStrategyTest, StoresChannelsAsEegInVolts) {
    const auto tags = record(0);

    const auto channels = tagsOfKind(tags, kTagChInfo);
    ASSERT_EQ(channels.size(), 2U);

    // Both channels get the same description; Oz's millivolts are converted.
    const Tag& ozChannel = *channels.back();
    ASSERT_EQ(ozChannel.data.size(), kChInfoBytes);
    EXPECT_EQ(ozChannel.intAt(kChInfoKind), kEegChannel);
    EXPECT_FLOAT_EQ(ozChannel.floatAt(kChInfoCal), 1.0F);
    EXPECT_TRUE(std::isnan(ozChannel.floatAt(kChInfoLocation)));
    EXPECT_EQ(ozChannel.intAt(kChInfoUnit), kUnitVolt);
    EXPECT_EQ(ozChannel.intAt(kChInfoUnitMul), 0);
}

TEST_F(FIFFFormatStrategyTest, BalancesEveryBlock) {
    const auto tags = record(6, {{"start", kStart}});

    const Tag& lastTag = tags.back();
    EXPECT_TRUE(enclosingBlocks(tags, &lastTag).empty());
    EXPECT_EQ(tagsOfKind(tags, kTagBlockStart).size(), tagsOfKind(tags, kTagBlockEnd).size());
}

TEST_F(FIFFFormatStrategyTest, WritesBuffersOfAboutOneSecondIntoTheRawDataBlock) {
    const auto tags = record(6);

    const auto buffers = tagsOfKind(tags, kTagDataBuffer);
    ASSERT_EQ(buffers.size(), 2U);  // 4 + 2 samples
    EXPECT_EQ(buffers.front()->floats().size(), 8U);
    EXPECT_EQ(buffers.back()->floats().size(), 4U);
    EXPECT_EQ(enclosingBlocks(tags, buffers.front()),
              (std::vector<std::int32_t>{kBlockMeas, kBlockRawData}));
}

TEST_F(FIFFFormatStrategyTest, StoresSamplesSampleMajorInVolts) {
    constexpr int kSampleCount = 6;
    const auto    tags         = record(kSampleCount);

    std::vector<float> values;
    for (const Tag* buffer : tagsOfKind(tags, kTagDataBuffer)) {
        const auto chunk = buffer->floats();
        values.insert(values.end(), chunk.begin(), chunk.end());
    }

    // Fz is in microvolts, Oz in millivolts.
    std::vector<float> expected;
    for (int sample = 0; sample < kSampleCount; ++sample) {
        expected.push_back(static_cast<float>(sample * kMicro));
        expected.push_back(static_cast<float>(kSecondValue * sample * kMilli));
    }
    EXPECT_EQ(values, expected);
}

TEST_F(FIFFFormatStrategyTest, WritesMarkersAsAnnotationsAtTheirSamples) {
    constexpr double kBetweenSamples = 0.375;  // between samples 1 and 2
    constexpr double kLastSample     = 1.75;
    const auto       tags            = record(8, {
                                    {"start", kStart},
                                    {"mid", kStart + kBetweenSamples},
                                    {"end", kStart + kLastSample},
                                });

    const Tag& onsets = onlyTag(tags, kTagAnnotationOnsets);
    EXPECT_EQ(enclosingBlocks(tags, &onsets),
              (std::vector<std::int32_t>{kBlockMeas, kBlockMneAnnotations}));
    EXPECT_EQ(onsets.floats(), (std::vector<float>{0.0F, static_cast<float>(kBetweenSamples),
                                                   static_cast<float>(kLastSample)}));
    // Point events: they end where they start.
    EXPECT_EQ(onlyTag(tags, kTagAnnotationEnds).floats(), onsets.floats());
}

TEST_F(FIFFFormatStrategyTest, JoinsMarkerNamesTheWayMneDoes) {
    const auto tags = record(4, {{"start", kStart}, {"stim:on", kStart}});

    // The device name is the first FIFF_COMMENT, in the measurement info.
    const auto comments = tagsOfKind(tags, kTagComment);
    ASSERT_EQ(comments.size(), 2U);
    EXPECT_EQ(comments.back()->text(), "start:stim{COLON}on");
}

TEST_F(FIFFFormatStrategyTest, PlacesMarkersByTimestampNotByNominalRate) {
    // The device runs 1% slow, which an onset computed at the nominal rate
    // would not account for.
    constexpr double      kSlowdown     = 1.01;
    constexpr std::size_t kSampleCount  = 100;
    constexpr std::size_t kMarkerSample = 50;

    auto timestamps = sampleTimes(kSampleCount);
    for (double& timestamp : timestamps) {
        timestamp = kStart + ((timestamp - kStart) * kSlowdown);
    }
    const auto tags = recordAt(timestamps, {{"late", timestamps[kMarkerSample]}});

    EXPECT_FLOAT_EQ(onlyTag(tags, kTagAnnotationOnsets).floatAt(0),
                    static_cast<float>(static_cast<double>(kMarkerSample) / kRateHz));
}

TEST_F(FIFFFormatStrategyTest, EncodesNonLatin1MarkerNamesAsCharacterReferences) {
    const auto tags = record(4, {{"\xC5\x9Alad \xC3\xA9", kStart}});  // "Ślad é"

    const auto comments = tagsOfKind(tags, kTagComment);
    ASSERT_EQ(comments.size(), 2U);
    EXPECT_EQ(comments.back()->text(), "&#000346;lad \xE9");  // é is Latin-1
}

TEST_F(FIFFFormatStrategyTest, NamesUnnamedMarkersUnknown) {
    const auto tags = record(4, {{"", kStart}, {"named", kStart}});

    EXPECT_EQ(onlyTag(tags, kTagAnnotationOnsets).floats().size(), 2U);
    const auto comments = tagsOfKind(tags, kTagComment);
    ASSERT_EQ(comments.size(), 2U);
    EXPECT_EQ(comments.back()->text(), "unknown:named");
}

TEST_F(FIFFFormatStrategyTest, OmitsAnnotationsWithoutMarkers) {
    const auto tags = record(4);

    EXPECT_TRUE(tagsOfKind(tags, kTagAnnotationOnsets).empty());
}

TEST_F(FIFFFormatStrategyTest, RefusesToOverwriteAnExistingFile) {
    std::ofstream(file()) << "previous recording";

    FIFFFormatStrategy strategy(makeDevice());
    EXPECT_THROW(strategy.open(file().string()), std::system_error);

    std::ifstream input(file());
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(input), {}), "previous recording");
}

TEST(FIFFFormatStrategyConfigTest, RejectsUnitsThatAreNotVoltages) {
    DeviceConfig device          = makeDevice();
    device.channels.front().unit = "counts";
    EXPECT_THROW(FIFFFormatStrategy{device}, std::invalid_argument);
}

TEST(FIFFFormatStrategyConfigTest, AcceptsVoltageUnitSpellings) {
    for (const char* unit : {"V", "mV", "uV", "\xC2\xB5V", "MicroVolts", "nanovolts"}) {
        DeviceConfig device          = makeDevice();
        device.channels.front().unit = unit;
        EXPECT_NO_THROW(FIFFFormatStrategy{device}) << unit;
    }
}

TEST(FIFFFormatStrategyConfigTest, RejectsADeviceWithoutEnabledChannels) {
    DeviceConfig device = makeDevice();
    for (ChannelConfig& channel : device.channels) {
        channel.enabled = false;
    }
    EXPECT_THROW(FIFFFormatStrategy{device}, std::invalid_argument);
}

TEST_F(FIFFFormatStrategyTest, ReplacesBytesThatAreNotUtf8InMarkerNames) {
    // A byte that starts no sequence, and a lead byte without its continuation.
    const auto tags = record(4, {{"\xFF", kStart}, {"\xC5x", kStart}});

    const auto comments = tagsOfKind(tags, kTagComment);
    ASSERT_EQ(comments.size(), 2U);
    EXPECT_EQ(comments.back()->text(), "&#065533;:&#065533;x");
}

TEST_F(FIFFFormatStrategyTest, SkipsSamplesWithTheWrongChannelCount) {
    {
        FIFFFormatStrategy strategy(makeDevice());
        strategy.open(file().string());
        strategy.writeHeader(channelInfo(makeDevice()));
        strategy.writeEEGData({kStart, {1.0}});
        strategy.writeEEGData({kStart, {1.0}});
        strategy.close();
    }

    EXPECT_TRUE(tagsOfKind(readTags(file()), kTagDataBuffer).empty());
}

TEST_F(FIFFFormatStrategyTest, OmitsMarkersOfARecordingWithoutSamples) {
    const auto tags = record(0, {{"start", kStart}});

    EXPECT_TRUE(tagsOfKind(tags, kTagAnnotationOnsets).empty());
}

TEST_F(FIFFFormatStrategyTest, CutsChannelLabelsToFifteenCharacters) {
    DeviceConfig device           = makeDevice();
    device.channels.front().label = "ABCDEFGHIJKLMNOPQR";
    {
        FIFFFormatStrategy strategy(device);
        strategy.open(file().string());
        strategy.writeHeader(channelInfo(device));
        strategy.close();
    }

    std::ifstream     input(file(), std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(input), {});
    EXPECT_NE(bytes.find("ABCDEFGHIJKLMNO"), std::string::npos);
    EXPECT_EQ(bytes.find("ABCDEFGHIJKLMNOP"), std::string::npos);
}

TEST_F(FIFFFormatStrategyTest, RejectsChannelInfoThatDoesNotMatchTheConfig) {
    FIFFFormatStrategy strategy(makeDevice());
    strategy.open(file().string());

    ChannelInfo info = channelInfo(makeDevice());
    info.channels.pop_back();
    EXPECT_THROW(strategy.writeHeader(info), std::invalid_argument);
}
