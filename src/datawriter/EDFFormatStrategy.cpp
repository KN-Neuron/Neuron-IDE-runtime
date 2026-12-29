#include <edflib.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <config/DeviceConfig.hpp>
#include <cstddef>
#include <ctime>
#include <data_structures/EEGData.hpp>
#include <data_structures/Marker.hpp>
#include <datawriter/ChannelInfo.hpp>
#include <datawriter/EDFFormatStrategy.hpp>
#include <datawriter/ExclusiveOutputFile.hpp>
#include <datawriter/VoltageUnits.hpp>
#include <filesystem>
#include <logging/Logging.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

quill::Logger* logger() { return logging::logger(logging::Subsystem::Runtime); }

constexpr double kMicrovoltsPerVolt = 1e6;

// EDF: 16-bit samples, 0.1 µV steps.
constexpr double kEdfPhysicalMin = -3276.8;
constexpr double kEdfPhysicalMax = 3276.7;
constexpr int    kEdfDigitalMin  = -32768;
constexpr int    kEdfDigitalMax  = 32767;
// BDF: 24-bit samples, 1/32 µV steps (BioSemi's range).
constexpr double kBdfPhysicalMin = -262144.0;
constexpr double kBdfPhysicalMax = 262143.0;
constexpr int    kBdfDigitalMin  = -8388608;
constexpr int    kBdfDigitalMax  = 8388607;

// Data record length bounds, and EDFlib's unit for it (10 µs).
constexpr double kMinRecordSeconds    = 0.1;
constexpr double kMaxRecordSeconds    = 60.0;
constexpr double kRecordUnitsPerSec   = 1e5;
constexpr double kRecordUnitTolerance = 1e-6;

constexpr std::size_t kEdfLabelLength = 16;
// EDFlib stores one marker per data record per annotation signal (at most 64).
constexpr int              kAnnotationSignals     = 8;
constexpr std::size_t      kMaxAnnotationBytes    = 40;  // EDFLIB_WRITE_MAX_ANNOTATION_LEN
constexpr long long        kNoDuration            = -1;
constexpr double           kMicrosecondsPerSec    = 1e6;
constexpr long long        kSubsecondUnitsPerUs   = 10;   // EDFlib: 100 ns units
constexpr long long        kSubsecondResolutionUs = 100;  // EDFlib recommends 100 µs
constexpr int              kFirstYear             = 1900;
constexpr std::string_view kUnknownMarkerName     = "unknown";
constexpr std::string_view kEegLabelPrefix        = "EEG ";
constexpr char             kFirstPrintable        = ' ';
constexpr char             kLastPrintable         = '~';

struct RecordLayout {
    int samplesPerRecord;
    int duration;  // 10 µs units
};

// The shortest data record of at least kMinRecordSeconds that holds a whole
// number of samples and whose length EDFlib can express in 10 µs units.
RecordLayout recordLayoutFor(double sampleRateHz) {
    const auto first = static_cast<int>(std::ceil(kMinRecordSeconds * sampleRateHz));
    for (int samples = std::max(first, 1);
         static_cast<double>(samples) / sampleRateHz <= kMaxRecordSeconds; ++samples) {
        const double units = static_cast<double>(samples) / sampleRateHz * kRecordUnitsPerSec;
        if (std::abs(units - std::round(units)) < kRecordUnitTolerance) {
            return {.samplesPerRecord = samples, .duration = static_cast<int>(std::lround(units))};
        }
    }
    throw std::invalid_argument(
        "EDFFormatStrategy: no data record of 0.1 to 60 s holds a whole "
        "number of samples at " +
        std::to_string(sampleRateHz) + " Hz");
}

// EDF header text is printable ASCII.
std::string toEdfText(std::string_view text, std::size_t maxLength) {
    std::string ascii;
    for (const char character : text) {
        if (ascii.size() == maxLength) {
            break;
        }
        // A UTF-8 sequence becomes one '?', not one per byte.
        const auto byte = static_cast<unsigned char>(character);
        if ((byte & 0xC0U) == 0x80U) {  // NOLINT(readability-magic-numbers): continuation byte
            continue;
        }
        const bool printable = character >= kFirstPrintable && character <= kLastPrintable;
        ascii.push_back(printable ? character : '?');
    }
    return ascii;
}

// The longest prefix of `utf8` of at most `maxBytes` bytes that does not cut a
// character in half.
std::string_view utf8Prefix(std::string_view utf8, std::size_t maxBytes) {
    if (utf8.size() <= maxBytes) {
        return utf8;
    }
    std::size_t end = maxBytes;
    // NOLINTNEXTLINE(readability-magic-numbers): 10xxxxxx is a continuation byte
    while (end > 0 && (static_cast<unsigned char>(utf8[end]) & 0xC0U) == 0x80U) {
        --end;
    }
    return utf8.substr(0, end);
}

std::string toEdfLabel(const ChannelConfig& channel) {
    return toEdfText(std::string(kEegLabelPrefix) + channel.label, kEdfLabelLength);
}

void check(int result, const char* what) {
    if (result != 0) {
        throw std::runtime_error(std::string("EDFFormatStrategy: EDFlib rejected the ") + what);
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void reportUnwrittenMarkers(std::size_t beforeRecording, std::size_t overCapacity) {
    if (beforeRecording > 0) {
        LOG_WARNING(logger(),
                    "{} marker(s) precede the first EEG sample and are not written; EDF+ "
                    "onsets cannot be negative",
                    beforeRecording);
    }
    if (overCapacity > 0) {
        LOG_WARNING(logger(),
                    "{} marker(s) are not written: the file holds {} per data record and the "
                    "recording is too short for more",
                    overCapacity, kAnnotationSignals);
    }
}

}  // namespace

EDFFormatStrategy::EDFFormatStrategy(const DeviceConfig& config, Variant variant)
    : variant(variant),
      deviceName(config.deviceName),
      sampleRateHz(config.lsl.expectedSampleRateHz),
      physicalMin(variant == Variant::EdfPlus ? kEdfPhysicalMin : kBdfPhysicalMin),
      physicalMax(variant == Variant::EdfPlus ? kEdfPhysicalMax : kBdfPhysicalMax),
      digitalMin(variant == Variant::EdfPlus ? kEdfDigitalMin : kBdfDigitalMin),
      digitalMax(variant == Variant::EdfPlus ? kEdfDigitalMax : kBdfDigitalMax) {
    if (!(sampleRateHz > 0.0) || !std::isfinite(sampleRateHz)) {
        throw std::invalid_argument("EDFFormatStrategy: sample rate must be positive");
    }
    const RecordLayout layout = recordLayoutFor(sampleRateHz);
    samplesPerRecord          = layout.samplesPerRecord;
    recordDuration            = layout.duration;

    for (const ChannelConfig& channel : config.channels) {
        if (!channel.enabled) {
            continue;
        }
        const std::string stored = toEdfLabel(channel);
        if (stored != std::string(kEegLabelPrefix) + channel.label) {
            LOG_WARNING(logger(),
                        "EDF signal labels hold 16 ASCII characters; channel '{}' is stored as "
                        "'{}'",
                        channel.label, stored);
        }
        channels.push_back({stored, voltsPerUnit(channel) * kMicrovoltsPerVolt});
    }
    if (channels.empty()) {
        throw std::invalid_argument("EDFFormatStrategy: config enables no channels");
    }
}

// close() throws only if memory runs out. DataWriter::stop() closes the file
// before the strategy is destroyed, so this is a last resort.
// NOLINTNEXTLINE(bugprone-exception-escape)
EDFFormatStrategy::~EDFFormatStrategy() { EDFFormatStrategy::close(); }

std::string EDFFormatStrategy::fileExtension() const {
    return variant == Variant::EdfPlus ? "edf" : "bdf";
}

void EDFFormatStrategy::open(const std::string& filepath) {
    close();

    // Claim the name first: this throws if the file exists, where EDFlib would
    // silently overwrite it.
    {
        ExclusiveOutputFile claim;
        claim.open(filepath);
    }

    const int filetype =
        variant == Variant::EdfPlus ? EDFLIB_FILETYPE_EDFPLUS : EDFLIB_FILETYPE_BDFPLUS;
    handle = edfopen_file_writeonly(filepath.c_str(), filetype, static_cast<int>(channels.size()));
    if (handle < 0) {
        const int error = handle;
        handle          = -1;
        std::error_code ignored;
        std::filesystem::remove(filepath, ignored);  // the empty file we created
        throw std::runtime_error("EDFFormatStrategy: EDFlib cannot create " + filepath +
                                 " (error " + std::to_string(error) + ")");
    }
}

void EDFFormatStrategy::writeHeader(const ChannelInfo& info) {
    if (info.channels.size() != channels.size() || info.sampleRateHz != sampleRateHz) {
        throw std::invalid_argument(
            "EDFFormatStrategy: channel info does not match the device config");
    }
    for (std::size_t index = 0; index < channels.size(); ++index) {
        const ChannelConfig& channel = info.channels[index];
        channels[index] = {toEdfLabel(channel), voltsPerUnit(channel) * kMicrovoltsPerVolt};
    }

    for (std::size_t index = 0; index < channels.size(); ++index) {
        const auto signal = static_cast<int>(index);
        check(edf_set_samplefrequency(handle, signal, samplesPerRecord), "sample count");
        check(edf_set_physical_minimum(handle, signal, physicalMin), "physical minimum");
        check(edf_set_physical_maximum(handle, signal, physicalMax), "physical maximum");
        check(edf_set_digital_minimum(handle, signal, digitalMin), "digital minimum");
        check(edf_set_digital_maximum(handle, signal, digitalMax), "digital maximum");
        check(edf_set_physical_dimension(handle, signal, "uV"), "physical dimension");
        check(edf_set_label(handle, signal, channels[index].label.c_str()), "label");
    }
    check(edf_set_datarecord_duration(handle, recordDuration), "data record duration");
    if (!deviceName.empty()) {
        check(edf_set_equipment(handle, toEdfText(deviceName, deviceName.size()).c_str()),
              "equipment");
    }

    // When the recording was started, in UTC. EDF's start time has no time zone
    // and the spec calls it local, but MNE reads it as UTC; UTC keeps EDF, BDF
    // and FIFF recordings (whose date is UTC) on one clock.
    const auto now = std::chrono::system_clock::now();
    const auto sinceEpoch =
        std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch());
    const auto        seconds = std::chrono::duration_cast<std::chrono::seconds>(sinceEpoch);
    const std::time_t time    = std::chrono::system_clock::to_time_t(now);
    std::tm           utc{};
    gmtime_r(&time, &utc);
    check(edf_set_startdatetime(handle, utc.tm_year + kFirstYear, utc.tm_mon + 1, utc.tm_mday,
                                utc.tm_hour, utc.tm_min, utc.tm_sec),
          "start time");
    const long long microseconds = (sinceEpoch - seconds).count();
    check(edf_set_subsecond_starttime(
              handle, static_cast<int>(microseconds / kSubsecondResolutionUs *
                                       kSubsecondResolutionUs * kSubsecondUnitsPerUs)),
          "start time");

    check(edf_set_number_of_annotation_signals(handle, kAnnotationSignals), "annotation signals");

    record.assign(channels.size() * static_cast<std::size_t>(samplesPerRecord), 0);
}

void EDFFormatStrategy::writeEEGData(const EEGData& data) {
    if (handle < 0 || record.empty()) {
        return;
    }
    if (data.channels.size() != channels.size()) {
        // LSLReader forwards exactly the enabled channels, so this is a bug
        // upstream. Skipping keeps the file readable; report it once.
        if (!reportedFailure) {
            reportedFailure = true;
            LOG_ERROR(logger(),
                      "EDF writer got a sample with {} channels, expected {}; dropping such "
                      "samples",
                      data.channels.size(), channels.size());
        }
        return;
    }

    const auto perRecord = static_cast<std::size_t>(samplesPerRecord);
    for (std::size_t index = 0; index < channels.size(); ++index) {
        const double microvolts = data.channels[index] * channels[index].toMicrovolts;
        record[(index * perRecord) + samplesInRecord] = toDigital(microvolts, channels[index]);
    }
    timeline.add(data.timestamp);

    if (++samplesInRecord == perRecord) {
        writeRecord();
    }
}

void EDFFormatStrategy::writeMarker(const Marker& marker) { markers.push_back(marker); }

// EDFlib's own physical-to-digital conversion truncates, which is off by up to a
// whole step; rounding here halves that, and shows when a sample is clipped.
int EDFFormatStrategy::toDigital(double microvolts, const Channel& channel) {
    // EDF has no "missing" value, and NaN would otherwise clip to full scale.
    if (std::isnan(microvolts)) {
        if (!reportedNotANumber) {
            reportedNotANumber = true;
            LOG_WARNING(logger(), "Channel '{}' reads NaN; such samples are stored as 0 uV",
                        channel.label);
        }
        microvolts = 0.0;
    }
    const double steps = (microvolts - physicalMin) / (physicalMax - physicalMin) *
                         static_cast<double>(digitalMax - digitalMin);
    const double digital = std::round(static_cast<double>(digitalMin) + steps);
    if (digital >= digitalMin && digital <= digitalMax) {
        return static_cast<int>(digital);
    }
    if (clippedSamples == 0) {
        LOG_WARNING(logger(),
                    "Channel '{}' reads {} uV, outside the {} uV to {} uV the file can hold; "
                    "such samples are clipped",
                    channel.label, microvolts, physicalMin, physicalMax);
    }
    ++clippedSamples;
    return digital < digitalMin ? digitalMin : digitalMax;
}

void EDFFormatStrategy::writeRecord() {
    if (edf_blockwrite_digital_samples(handle, record.data()) == 0) {
        ++recordsWritten;
    } else if (!reportedFailure) {
        reportedFailure = true;
        LOG_ERROR(logger(), "EDFlib failed to write a data record; the recording is incomplete");
    }
    samplesInRecord = 0;
}

void EDFFormatStrategy::writeAnnotations() {
    if (markers.empty()) {
        return;
    }
    if (recordsWritten == 0) {
        LOG_WARNING(logger(),
                    "EDF file has no complete data record; its {} marker(s) are not "
                    "written",
                    markers.size());
        return;
    }

    std::size_t  beforeRecording = 0;
    std::size_t  afterRecording  = 0;
    const double recordingEnd =
        static_cast<double>(recordsWritten) * recordDuration / kRecordUnitsPerSec;
    std::size_t written = 0;
    for (const Marker& marker : markers) {
        const double onset = timeline.onsetOf(marker.timestamp);
        if (onset < 0.0) {
            ++beforeRecording;
            continue;
        }
        if (written == recordsWritten * kAnnotationSignals) {
            break;
        }
        afterRecording += onset >= recordingEnd ? 1 : 0;
        const std::string_view name =
            marker.eventName.empty() ? kUnknownMarkerName : std::string_view(marker.eventName);
        const std::string description(utf8Prefix(name, kMaxAnnotationBytes));
        if (edfwrite_annotation_utf8_hr(handle, std::llround(onset * kMicrosecondsPerSec),
                                        kNoDuration, description.c_str()) == 0) {
            ++written;
        }
    }
    if (afterRecording > 0) {
        LOG_WARNING(logger(), "{} marker(s) lie after the end of the recorded EEG", afterRecording);
    }
    reportUnwrittenMarkers(beforeRecording, markers.size() - beforeRecording - written);
}

void EDFFormatStrategy::close() {
    if (handle < 0) {
        return;
    }

    if (samplesInRecord > 0) {
        LOG_INFO(logger(), "Dropping the last {} sample(s): EDF stores whole data records only",
                 samplesInRecord);
    }
    if (clippedSamples > 0) {
        LOG_WARNING(logger(), "{} sample value(s) were clipped to the file's range",
                    clippedSamples);
    }
    writeAnnotations();
    if (edfclose_file(handle) != 0) {
        LOG_ERROR(logger(), "EDFlib failed to finish the file; it may be unreadable");
    }
    handle = -1;
    reset();
}

void EDFFormatStrategy::reset() {
    record.clear();
    samplesInRecord    = 0;
    recordsWritten     = 0;
    clippedSamples     = 0;
    reportedFailure    = false;
    reportedNotANumber = false;
    timeline.clear();
    markers.clear();
}
