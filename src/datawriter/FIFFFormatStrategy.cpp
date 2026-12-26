// What the written file looks like
// =================================
//
// A FIFF file is a flat sequence of tags. Each tag is a 16-byte header
// (kind, type, data size, next: four big-endian int32) followed by its data.
// "next" is always 0 (sequential) except on the final tag. Blocks are not
// containers; FIFF_BLOCK_START / FIFF_BLOCK_END tags mark where they begin
// and end. Every number is big-endian. This writer emits:
//
//   FIFF_FILE_ID            id struct: version 1.3, random machine id, start time
//   FIFF_DIR_POINTER        -1 (no tag directory; readers scan the tags)
//   FIFF_FREE_LIST          -1
//   FIFFB_MEAS {
//     FIFF_BLOCK_ID         same id as the file
//     FIFFB_MEAS_INFO {
//       FIFF_NCHAN          number of enabled channels
//       FIFF_SFREQ          config's expected sample rate (float)
//       FIFF_LOWPASS        sfreq / 2   } MNE's values for data with
//       FIFF_HIGHPASS       0           } unknown filtering
//       FIFF_MEAS_DATE      (seconds, microseconds) when writeHeader ran
//       FIFF_COMMENT        device name (only when set)
//       FIFF_CH_INFO x N    96-byte struct per channel: EEG kind, cal 1,
//                           position NaN, unit V, name (15 chars + NUL)
//     }
//     FIFFB_RAW_DATA {
//       FIFF_DATA_BUFFER x  float32 samples in volts, sample-major
//                           (s0c0 s0c1 ... s1c0 ...), about one second each;
//                           the last one may be shorter
//     }
//     FIFFB_MNE_ANNOTATIONS {   only when there are markers; written at
//       FIFF_MNE_BASELINE_MIN   close()
//                           float32 onsets, seconds from the first sample
//       FIFF_MNE_BASELINE_MAX   ends: same values (point events)
//       FIFF_COMMENT        marker names joined with ':' (':' escaped as
//                           "{COLON}", non-Latin-1 as "&#NNNNNN;", an empty
//                           name as "unknown")
//     }
//   }
//   FIFF_NOP                next = -1: end of file
//
// Strings are Latin-1, as the FIFF standard and MNE-Python expect.

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <config/DeviceConfig.hpp>
#include <cstdint>
#include <data_structures/EEGData.hpp>
#include <data_structures/Marker.hpp>
#include <datawriter/FIFFFormatStrategy.hpp>
#include <limits>
#include <logging/Logging.hpp>
#include <ostream>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

quill::Logger* logger() { return logging::logger(logging::Subsystem::Runtime); }

// FIFF constants, as defined by MNE-Python (mne/_fiff/constants.py).
namespace fiff {
constexpr std::int32_t kVersion = (1 << 16) | 3;  // FIFFC_VERSION 1.3

constexpr std::int32_t kBlockMeas            = 100;   // FIFFB_MEAS
constexpr std::int32_t kBlockMeasInfo        = 101;   // FIFFB_MEAS_INFO
constexpr std::int32_t kBlockRawData         = 102;   // FIFFB_RAW_DATA
constexpr std::int32_t kBlockMneAnnotations  = 3810;  // FIFFB_MNE_ANNOTATIONS
constexpr std::int32_t kTagFileId            = 100;   // FIFF_FILE_ID
constexpr std::int32_t kTagDirPointer        = 101;   // FIFF_DIR_POINTER
constexpr std::int32_t kTagBlockId           = 103;   // FIFF_BLOCK_ID
constexpr std::int32_t kTagBlockStart        = 104;   // FIFF_BLOCK_START
constexpr std::int32_t kTagBlockEnd          = 105;   // FIFF_BLOCK_END
constexpr std::int32_t kTagFreeList          = 106;   // FIFF_FREE_LIST
constexpr std::int32_t kTagNop               = 108;   // FIFF_NOP
constexpr std::int32_t kTagNchan             = 200;   // FIFF_NCHAN
constexpr std::int32_t kTagSfreq             = 201;   // FIFF_SFREQ
constexpr std::int32_t kTagChInfo            = 203;   // FIFF_CH_INFO
constexpr std::int32_t kTagMeasDate          = 204;   // FIFF_MEAS_DATE
constexpr std::int32_t kTagComment           = 206;   // FIFF_COMMENT, also FIFF_DESCRIPTION
constexpr std::int32_t kTagLowpass           = 219;   // FIFF_LOWPASS
constexpr std::int32_t kTagHighpass          = 223;   // FIFF_HIGHPASS
constexpr std::int32_t kTagDataBuffer        = 300;   // FIFF_DATA_BUFFER
constexpr std::int32_t kTagMneBaselineMin    = 3568;  // FIFF_MNE_BASELINE_MIN: annotation onsets
constexpr std::int32_t kTagMneBaselineMax    = 3569;  // FIFF_MNE_BASELINE_MAX: annotation ends
constexpr std::int32_t kTypeVoid             = 0;     // FIFFT_VOID
constexpr std::int32_t kTypeInt              = 3;     // FIFFT_INT
constexpr std::int32_t kTypeFloat            = 4;     // FIFFT_FLOAT
constexpr std::int32_t kTypeString           = 10;    // FIFFT_STRING
constexpr std::int32_t kTypeChInfoStruct     = 30;    // FIFFT_CH_INFO_STRUCT
constexpr std::int32_t kTypeIdStruct         = 31;    // FIFFT_ID_STRUCT
constexpr std::int32_t kNextSequential       = 0;     // FIFFV_NEXT_SEQ
constexpr std::int32_t kNextNone             = -1;    // FIFFV_NEXT_NONE
constexpr std::int32_t kNoPointer            = -1;    // FIFF_DIR_POINTER / FIFF_FREE_LIST: none
constexpr std::int32_t kChannelKindEeg       = 2;     // FIFFV_EEG_CH
constexpr std::int32_t kCoilEeg              = 1;     // FIFFV_COIL_EEG
constexpr std::int32_t kUnitVolt             = 107;   // FIFF_UNIT_V
constexpr std::int32_t kUnitMultiplierNone   = 0;     // FIFF_UNITM_NONE
constexpr std::size_t  kWordBytes            = 4;     // every int and float is 32-bit
constexpr std::size_t  kChannelNameBytes     = 16;    // fiffChInfoRec.ch_name, NUL included
constexpr std::size_t  kChannelLocationCount = 12;
constexpr std::int32_t kIdStructBytes        = 5 * 4;
constexpr std::int32_t kChInfoStructBytes    = (13 * 4) + (7 * 4) + kChannelNameBytes;
}  // namespace fiff

constexpr char32_t         kLatin1Max          = 0xFF;
constexpr char32_t         kReplacementChar    = 0xFFFD;
constexpr std::size_t      kReferenceDigits    = 6;    // "&#NNNNNN;", see toFiffString
constexpr double           kNyquistFraction    = 0.5;  // lowpass of unfiltered data, per MNE
constexpr int              kBitsPerByte        = 8;
constexpr std::size_t      kMaxChannelNameSize = fiff::kChannelNameBytes - 1;
constexpr std::string_view kUnknownMarkerName  = "unknown";

// The struct that FIFF_FILE_ID and FIFF_BLOCK_ID carry.
struct FiffId {
    std::int32_t                version = fiff::kVersion;
    std::array<std::int32_t, 2> machineId{};
    std::int32_t                seconds      = 0;
    std::int32_t                microseconds = 0;
};

// Every FIFF number is big-endian; tags are a 16-byte header followed by data.
class TagWriter {
   public:
    explicit TagWriter(std::ostream& out) : out(&out) {}

    void tag(std::int32_t kind, std::int32_t type, std::size_t size,
             std::int32_t next = fiff::kNextSequential) {
        int32(kind);
        int32(type);
        int32(static_cast<std::int32_t>(size));
        int32(next);
    }

    void int32(std::int32_t value) { word(static_cast<std::uint32_t>(value)); }
    void float32(float value) { word(std::bit_cast<std::uint32_t>(value)); }
    void bytes(std::string_view data) {
        out->write(data.data(), static_cast<std::streamsize>(data.size()));
    }

    void writeInts(std::int32_t kind, std::span<const std::int32_t> values) {
        tag(kind, fiff::kTypeInt, values.size() * fiff::kWordBytes);
        for (const std::int32_t value : values) {
            int32(value);
        }
    }
    void writeFloats(std::int32_t kind, std::span<const float> values) {
        tag(kind, fiff::kTypeFloat, values.size() * fiff::kWordBytes);
        for (const float value : values) {
            float32(value);
        }
    }
    // `text` must already be in the FIFF string encoding (see toFiffString).
    void writeString(std::int32_t kind, std::string_view text) {
        tag(kind, fiff::kTypeString, text.size());
        bytes(text);
    }

    void writeId(std::int32_t kind, const FiffId& fiffId) {
        tag(kind, fiff::kTypeIdStruct, fiff::kIdStructBytes);
        int32(fiffId.version);
        int32(fiffId.machineId[0]);
        int32(fiffId.machineId[1]);
        int32(fiffId.seconds);
        int32(fiffId.microseconds);
    }

    void startBlock(std::int32_t block) { writeInts(fiff::kTagBlockStart, std::array{block}); }
    void endBlock(std::int32_t block) { writeInts(fiff::kTagBlockEnd, std::array{block}); }

    // The FIFF_NOP that MNE ends every file with.
    void endFile() { tag(fiff::kTagNop, fiff::kTypeVoid, 0, fiff::kNextNone); }

   private:
    void word(std::uint32_t value) {
        std::array<char, fiff::kWordBytes> encoded{};
        for (std::size_t index = 0; index < encoded.size(); ++index) {
            const auto shift  = kBitsPerByte * (encoded.size() - 1 - index);
            encoded.at(index) = static_cast<char>(value >> shift);
        }
        out->write(encoded.data(), encoded.size());
    }

    std::ostream* out;
};

// How a UTF-8 lead byte announces a multi-byte sequence.
struct Utf8Lead {
    unsigned char mask;
    unsigned char pattern;
    unsigned char payload;
    std::size_t   continuationBytes;
};
constexpr std::array<Utf8Lead, 3> kUtf8Leads{{
    {.mask = 0xE0, .pattern = 0xC0, .payload = 0x1F, .continuationBytes = 1},
    {.mask = 0xF0, .pattern = 0xE0, .payload = 0x0F, .continuationBytes = 2},
    {.mask = 0xF8, .pattern = 0xF0, .payload = 0x07, .continuationBytes = 3},
}};
constexpr unsigned char           kUtf8AsciiEnd         = 0x80;
constexpr unsigned char           kUtf8ContinuationMask = 0xC0;
constexpr unsigned char           kUtf8Continuation     = 0x80;
constexpr unsigned char           kUtf8ContinuationBits = 0x3F;
constexpr unsigned                kUtf8BitsPerByte      = 6;

// Decodes the next UTF-8 code point from `text` at `position` and advances
// past it. A malformed sequence yields U+FFFD and skips one byte.
char32_t nextCodePoint(std::string_view text, std::size_t& position) {
    const auto lead = static_cast<unsigned char>(text[position++]);
    if (lead < kUtf8AsciiEnd) {
        return lead;
    }

    const auto* const sequence =
        std::find_if(kUtf8Leads.begin(), kUtf8Leads.end(),
                     [lead](const Utf8Lead& each) { return (lead & each.mask) == each.pattern; });
    if (sequence == kUtf8Leads.end() || position + sequence->continuationBytes > text.size()) {
        return kReplacementChar;
    }

    char32_t codePoint = lead & sequence->payload;
    for (std::size_t offset = 0; offset < sequence->continuationBytes; ++offset) {
        const auto byte = static_cast<unsigned char>(text[position + offset]);
        if ((byte & kUtf8ContinuationMask) != kUtf8Continuation) {
            return kReplacementChar;
        }
        codePoint = (codePoint << kUtf8BitsPerByte) | (byte & kUtf8ContinuationBits);
    }
    position += sequence->continuationBytes;
    return codePoint;
}

// FIFF strings are ISO 8859-1. MNE-Python decodes them as such and expands
// "&#NNNNNN;" character references, so characters outside Latin-1 (e.g. Polish
// letters in marker names) are written as zero-padded six-digit references,
// the form its reader recognises.
std::string toFiffString(std::string_view utf8) {
    std::string encoded;
    encoded.reserve(utf8.size());
    for (std::size_t position = 0; position < utf8.size();) {
        const char32_t codePoint = nextCodePoint(utf8, position);
        if (codePoint <= kLatin1Max) {
            encoded.push_back(static_cast<char>(codePoint));
            continue;
        }
        const std::string digits = std::to_string(static_cast<std::uint32_t>(codePoint));
        encoded += "&#";
        encoded.append(kReferenceDigits - std::min(kReferenceDigits, digits.size()), '0');
        encoded += digits;
        encoded += ';';
    }
    return encoded;
}

// A channel name fits fiffChInfoRec's 15 characters plus NUL. Characters
// outside Latin-1 become '?' (a character reference would not fit).
std::string toFiffChannelName(std::string_view utf8) {
    std::string name;
    for (std::size_t position = 0; position < utf8.size() && name.size() < kMaxChannelNameSize;) {
        const char32_t codePoint = nextCodePoint(utf8, position);
        name.push_back(codePoint <= kLatin1Max ? static_cast<char>(codePoint) : '?');
    }
    return name;
}

// MNE-Python joins annotation descriptions with ':' and escapes ':' inside a
// description as "{COLON}" (mne/_fiff/write.py, _safe_write_name_list).
std::string joinDescriptions(const std::vector<std::string>& descriptions) {
    std::string joined;
    for (std::size_t index = 0; index < descriptions.size(); ++index) {
        if (index > 0) {
            joined.push_back(':');
        }
        for (const char character : descriptions[index]) {
            if (character == ':') {
                joined += "{COLON}";
            } else {
                joined.push_back(character);
            }
        }
    }
    return joined;
}

std::string toLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) { return std::tolower(character); });
    return value;
}

// Factor that turns a sample in the channel's unit into volts.
double voltsPerUnit(const ChannelConfig& channel) {
    constexpr double kMilli = 1e-3;
    constexpr double kMicro = 1e-6;
    constexpr double kNano  = 1e-9;

    static constexpr std::array<std::pair<std::string_view, double>, 14> kUnits{{
        {"v", 1.0},
        {"volt", 1.0},
        {"volts", 1.0},
        {"mv", kMilli},
        {"millivolt", kMilli},
        {"millivolts", kMilli},
        {"uv", kMicro},
        {"\xC2\xB5v", kMicro},  // µV, micro sign
        {"\xCE\xBCv", kMicro},  // μV, Greek small mu
        {"microvolt", kMicro},
        {"microvolts", kMicro},
        {"nv", kNano},
        {"nanovolt", kNano},
        {"nanovolts", kNano},
    }};

    const std::string unit = toLower(channel.unit);
    for (const auto& [name, factor] : kUnits) {
        if (unit == name) {
            return factor;
        }
    }
    throw std::invalid_argument("FIFFFormatStrategy: channel '" + channel.label + "' has unit '" +
                                channel.unit +
                                "', but FIFF stores EEG in volts; use volts, millivolts, "
                                "microvolts or nanovolts");
}

FiffId makeId(std::chrono::system_clock::time_point time) {
    static std::mt19937 generator{std::random_device{}()};

    const auto sinceEpoch =
        std::chrono::duration_cast<std::chrono::microseconds>(time.time_since_epoch());
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(sinceEpoch);

    FiffId fiffId;
    fiffId.machineId    = {static_cast<std::int32_t>(generator()),
                           static_cast<std::int32_t>(generator())};
    fiffId.seconds      = static_cast<std::int32_t>(seconds.count());
    fiffId.microseconds = static_cast<std::int32_t>((sinceEpoch - seconds).count());
    return fiffId;
}

void writeChannelInfo(TagWriter& writer, std::int32_t number, std::string_view label) {
    writer.tag(fiff::kTagChInfo, fiff::kTypeChInfoStruct, fiff::kChInfoStructBytes);
    writer.int32(number);  // scanNo
    writer.int32(number);  // logNo
    writer.int32(fiff::kChannelKindEeg);
    writer.float32(1.0F);  // range
    writer.float32(1.0F);  // cal: samples are stored in volts
    writer.int32(fiff::kCoilEeg);
    // Electrode position unknown: NaN, as mne.create_info leaves it.
    for (std::size_t value = 0; value < fiff::kChannelLocationCount; ++value) {
        writer.float32(std::numeric_limits<float>::quiet_NaN());
    }
    writer.int32(fiff::kUnitVolt);
    writer.int32(fiff::kUnitMultiplierNone);

    std::string name = toFiffChannelName(label);
    name.resize(fiff::kChannelNameBytes, '\0');
    writer.bytes(name);
}

void reportUnnamedMarkers(std::size_t unnamed) {
    if (unnamed > 0) {
        LOG_WARNING(logger(), "{} marker(s) without a name are all renamed to '{}' in FIFF",
                    unnamed, kUnknownMarkerName);
    }
}

void reportMarkersOutsideRecording(std::size_t outsideRecording) {
    if (outsideRecording > 0) {
        LOG_WARNING(logger(),
                    "{} marker(s) fall outside the recorded EEG samples; MNE drops them on read",
                    outsideRecording);
    }
}

}  // namespace

FIFFFormatStrategy::FIFFFormatStrategy(const DeviceConfig& config)
    : deviceName(config.deviceName), sampleRateHz(config.lsl.expectedSampleRateHz) {
    if (!(sampleRateHz > 0.0) || !std::isfinite(sampleRateHz)) {
        throw std::invalid_argument("FIFFFormatStrategy: sample rate must be positive");
    }

    for (const ChannelConfig& channel : config.channels) {
        if (!channel.enabled) {
            continue;
        }
        const std::string stored = toFiffChannelName(channel.label);
        if (stored != channel.label) {
            LOG_WARNING(logger(),
                        "FIFF channel labels hold 15 Latin-1 characters; channel '{}' is stored "
                        "as '{}'",
                        channel.label, stored);
        }
        channels.push_back({channel.label, voltsPerUnit(channel)});
    }
    if (channels.empty()) {
        throw std::invalid_argument("FIFFFormatStrategy: config enables no channels");
    }

    // About one second per FIFF_DATA_BUFFER: few enough tags to keep the file's
    // directory small, and little data held back from disk.
    samplesPerBuffer =
        std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(sampleRateHz)));
}

// close() throws only if memory runs out. DataWriter::stop() closes the file
// before the strategy is destroyed, so this is a last resort.
// NOLINTNEXTLINE(bugprone-exception-escape)
FIFFFormatStrategy::~FIFFFormatStrategy() { FIFFFormatStrategy::close(); }

void FIFFFormatStrategy::open(const std::string& filepath) {
    close();
    outputFile.open(filepath);
}

void FIFFFormatStrategy::writeHeader() {
    const FiffId fileId = makeId(std::chrono::system_clock::now());

    TagWriter writer(outputFile.stream());
    writer.writeId(fiff::kTagFileId, fileId);
    writer.writeInts(fiff::kTagDirPointer, std::array{fiff::kNoPointer});
    writer.writeInts(fiff::kTagFreeList, std::array{fiff::kNoPointer});

    writer.startBlock(fiff::kBlockMeas);
    writer.writeId(fiff::kTagBlockId, fileId);

    writer.startBlock(fiff::kBlockMeasInfo);
    writer.writeInts(fiff::kTagNchan, std::array{static_cast<std::int32_t>(channels.size())});
    writer.writeFloats(fiff::kTagSfreq, std::array{static_cast<float>(sampleRateHz)});
    // Unfiltered as far as the runtime knows: MNE's defaults for that.
    writer.writeFloats(fiff::kTagLowpass,
                       std::array{static_cast<float>(sampleRateHz * kNyquistFraction)});
    writer.writeFloats(fiff::kTagHighpass, std::array{0.0F});
    // Wall-clock time the recording was started, as (seconds, microseconds).
    writer.writeInts(fiff::kTagMeasDate, std::array{fileId.seconds, fileId.microseconds});
    if (!deviceName.empty()) {
        writer.writeString(fiff::kTagComment, toFiffString(deviceName));
    }
    for (std::size_t index = 0; index < channels.size(); ++index) {
        writeChannelInfo(writer, static_cast<std::int32_t>(index + 1), channels[index].label);
    }
    writer.endBlock(fiff::kBlockMeasInfo);

    writer.startBlock(fiff::kBlockRawData);
    headerWritten = true;
}

void FIFFFormatStrategy::writeEEGData(const EEGData& data) {
    if (data.channels.size() != channels.size()) {
        // LSLReader forwards exactly the enabled channels, so this is a bug
        // upstream. Skipping keeps the file readable; report it once.
        if (!reportedBadSample) {
            reportedBadSample = true;
            LOG_ERROR(logger(),
                      "FIFF writer got a sample with {} channels, expected {}; dropping such "
                      "samples",
                      data.channels.size(), channels.size());
        }
        return;
    }

    for (std::size_t index = 0; index < channels.size(); ++index) {
        pendingSamples.push_back(
            static_cast<float>(data.channels[index] * channels[index].toVolts));
    }
    sampleTimestamps.push_back(data.timestamp);

    if (pendingSamples.size() >= samplesPerBuffer * channels.size()) {
        flushSamples();
    }
}

void FIFFFormatStrategy::writeMarker(const Marker& marker) { markers.push_back(marker); }

void FIFFFormatStrategy::flushSamples() {
    if (pendingSamples.empty()) {
        return;
    }
    TagWriter(outputFile.stream()).writeFloats(fiff::kTagDataBuffer, pendingSamples);
    pendingSamples.clear();
}

double FIFFFormatStrategy::onsetOf(double timestamp) const {
    const std::vector<double>& times = sampleTimestamps;
    const double               last  = static_cast<double>(times.size() - 1) / sampleRateHz;

    if (timestamp <= times.front()) {
        return timestamp - times.front();
    }
    if (timestamp >= times.back()) {
        return last + (timestamp - times.back());
    }

    // times[after - 1] < timestamp <= times[after]
    const auto after = static_cast<std::size_t>(
        std::upper_bound(times.begin(), times.end(), timestamp) - times.begin());
    const double start  = times[after - 1];
    const double span   = times[after] - start;
    const double offset = span > 0.0 ? (timestamp - start) / span : 0.0;
    return (static_cast<double>(after - 1) + offset) / sampleRateHz;
}

void FIFFFormatStrategy::writeAnnotations() {
    if (markers.empty()) {
        return;
    }
    if (sampleTimestamps.empty()) {
        LOG_WARNING(logger(), "FIFF file has no EEG samples; its {} marker(s) are not written",
                    markers.size());
        return;
    }

    std::vector<float>       onsets;
    std::vector<std::string> descriptions;
    std::size_t              outsideRecording = 0;
    std::size_t              unnamed          = 0;
    const double recordingEnd = static_cast<double>(sampleTimestamps.size()) / sampleRateHz;

    for (const Marker& marker : markers) {
        // A lone empty description would be read back as no description at
        // all, leaving MNE with more onsets than descriptions.
        // Due to this all unnamed markers will be renamed to kUnknownMarkerName
        std::string_view name = marker.eventName;
        if (name.empty()) {
            name = kUnknownMarkerName;
            ++unnamed;
        }
        const double onset = onsetOf(marker.timestamp);
        outsideRecording += (onset < 0.0 || onset >= recordingEnd) ? 1 : 0;
        onsets.push_back(static_cast<float>(onset));
        descriptions.push_back(toFiffString(name));
    }

    reportUnnamedMarkers(unnamed);
    reportMarkersOutsideRecording(outsideRecording);

    // Point events: each annotation ends where it starts.
    TagWriter writer(outputFile.stream());
    writer.startBlock(fiff::kBlockMneAnnotations);
    writer.writeFloats(fiff::kTagMneBaselineMin, onsets);
    writer.writeFloats(fiff::kTagMneBaselineMax, onsets);
    writer.writeString(fiff::kTagComment, joinDescriptions(descriptions));
    writer.endBlock(fiff::kBlockMneAnnotations);
}

void FIFFFormatStrategy::close() {
    if (!outputFile.isOpen()) {
        return;
    }

    if (headerWritten) {
        flushSamples();
        TagWriter writer(outputFile.stream());
        writer.endBlock(fiff::kBlockRawData);
        // Inside FIFFB_MEAS but after the data: MNE finds the block anywhere in
        // the tree, and the markers are only all known now.
        writeAnnotations();
        writer.endBlock(fiff::kBlockMeas);
        writer.endFile();
    }

    outputFile.close();
    reset();
}

void FIFFFormatStrategy::reset() {
    headerWritten     = false;
    reportedBadSample = false;
    pendingSamples.clear();
    sampleTimestamps.clear();
    markers.clear();
}
