#ifndef EDFFORMATSTRATEGY_HPP
#define EDFFORMATSTRATEGY_HPP

#include <cstddef>
#include <cstdint>
#include <data_structures/Marker.hpp>
#include <datawriter/IDataFormatStrategy.hpp>
#include <datawriter/SampleTimeline.hpp>
#include <string>
#include <vector>

struct DeviceConfig;

// Writes EDF+ or BDF+ (continuous, "EDF+C" / "BDF+C") through EDFlib. Plain EDF
// and BDF are not offered: they have no annotations, so the markers would be
// lost.
//
// - One signal per *enabled* config channel, in config order, labelled
//   "EEG <label>" as EDF+ asks, in microvolts. EDF stores 16-bit samples over
//   ±3276.8 µV (0.1 µV steps); BDF 24-bit samples over ±262144 µV (1/32 µV
//   steps). Samples beyond the range are clipped (and reported).
// - Data records are the shortest of at least 0.1 s that hold a whole number of
//   samples at the config's rate (25 samples at 250 Hz, 32 at 256 Hz). Only
//   whole records are written, so up to one record at the very end is dropped.
// - Markers become EDF+ annotations with onsets in seconds from the first
//   sample, placed by LSL timestamp (see SampleTimeline). EDFlib writes them
//   when the file is closed, up to 8 per data record (80 per second on average
//   at 0.1 s records); EDFlib keeps at most 40 bytes of each name.
// - The start time is UTC (EDF has no time zone; MNE reads it as UTC, and
//   FIFF stores UTC too).
// - The patient and recording identification stay EDFlib's anonymous "X":
//   subjects' personal data never goes into recordings.
//
// EDFlib opens the file by path and overwrites what is there. To keep the
// no-overwrite contract of IDataFormatStrategy, open() first creates the file
// exclusively (failing if it exists) and only then lets EDFlib open the empty
// file it just created.
class EDFFormatStrategy : public IDataFormatStrategy {
   public:
    enum class Variant : std::uint8_t { EdfPlus, BdfPlus };

    // Throws std::invalid_argument if the config enables no channels, gives a
    // channel a unit that is not a voltage, or has a sample rate no data record
    // of 0.1 to 60 s holds a whole number of samples of.
    EDFFormatStrategy(const DeviceConfig& config, Variant variant);
    ~EDFFormatStrategy() override;

    EDFFormatStrategy(const EDFFormatStrategy&)            = delete;
    EDFFormatStrategy& operator=(const EDFFormatStrategy&) = delete;
    EDFFormatStrategy(EDFFormatStrategy&&)                 = delete;
    EDFFormatStrategy& operator=(EDFFormatStrategy&&)      = delete;

    std::string fileExtension() const override;

    void open(const std::string& filepath) override;
    // Writes the annotations and closes the file. A file that was never closed
    // lacks its markers and its record count.
    void close() override;

    // `info` must describe as many channels, at the same rate, as the config the
    // strategy was built from; throws std::invalid_argument otherwise.
    void writeHeader(const ChannelInfo& info) override;
    void writeEEGData(const EEGData& data) override;
    void writeMarker(const Marker& marker) override;

   private:
    struct Channel {
        std::string label;
        double      toMicrovolts = 1.0;
    };

    // `microvolts` on the file's digital scale, rounded and clipped to it.
    int  toDigital(double microvolts, const Channel& channel);
    void writeRecord();
    void writeAnnotations();
    void reset();

    Variant              variant;
    std::string          deviceName;
    std::vector<Channel> channels;
    double               sampleRateHz;
    int                  samplesPerRecord = 0;
    int                  recordDuration   = 0;  // in EDFlib's units of 10 µs
    double               physicalMin;           // µV
    double               physicalMax;           // µV
    int                  digitalMin;
    int                  digitalMax;

    int                 handle = -1;  // EDFlib file handle while open
    std::vector<int>    record;       // signal-major: all of signal 0, then 1, ...
    std::size_t         samplesInRecord    = 0;
    std::size_t         recordsWritten     = 0;
    std::size_t         clippedSamples     = 0;
    bool                reportedFailure    = false;
    bool                reportedNotANumber = false;
    SampleTimeline      timeline{sampleRateHz};
    std::vector<Marker> markers;
};

#endif  // EDFFORMATSTRATEGY_HPP
