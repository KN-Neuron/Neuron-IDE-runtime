#ifndef FIFFFORMATSTRATEGY_HPP
#define FIFFFORMATSTRATEGY_HPP

#include <cstddef>
#include <data_structures/Marker.hpp>
#include <datawriter/ExclusiveOutputFile.hpp>
#include <datawriter/IDataFormatStrategy.hpp>
#include <datawriter/SampleTimeline.hpp>
#include <string>
#include <vector>

struct DeviceConfig;

// Writes a raw FIFF file (Elekta/Neuromag format) that MNE-Python reads with
// mne.io.read_raw_fif:
//
// - one EEG channel per *enabled* config channel, in config order (the order
//   LSLReader puts them in each sample), stored as 32-bit floats in volts;
// - the sampling rate is the config's expected rate. FIFF has no per-sample
//   timestamps, so the samples are assumed to be contiguous at that rate;
// - markers become MNE annotations (FIFFB_MNE_ANNOTATIONS), with onsets in
//   seconds from the first sample. Each marker's LSL timestamp is placed
//   between the recorded samples' timestamps, so clock drift and dropped
//   samples do not shift it. They are written when the file is closed.
//
// The writer is self-contained on purpose. MNE-CPP's fiff library is far too
// heavy for a few dozen tags: it pulls in Qt >= 6.10 (Core, Gui, Network,
// Concurrent, SerialPort) and Eigen. Qt also brings licensing trouble: it is
// commercial or (L)GPLv3 only, so shipping it would put LGPL relinking and notice
// duties (or GPL terms, for some modules) on the runtime. MNE-CPP 2.4 cannot
// write FIFF annotations either. See README section 5, "Output formats".
class FIFFFormatStrategy : public IDataFormatStrategy {
   public:
    // Throws std::invalid_argument if the config enables no channels, has no
    // positive sample rate, or gives a channel a unit that is not a voltage
    // (volts, millivolts, microvolts or nanovolts), since FIFF stores volts.
    explicit FIFFFormatStrategy(const DeviceConfig& config);
    ~FIFFFormatStrategy() override;

    FIFFFormatStrategy(const FIFFFormatStrategy&)            = delete;
    FIFFFormatStrategy& operator=(const FIFFFormatStrategy&) = delete;
    FIFFFormatStrategy(FIFFFormatStrategy&&)                 = delete;
    FIFFFormatStrategy& operator=(FIFFFormatStrategy&&)      = delete;

    // MNE expects raw file names to end in "raw.fif" and warns otherwise.
    std::string fileExtension() const override { return "raw.fif"; }

    void open(const std::string& filepath) override;
    // Writes the buffered samples and the annotations, then closes the FIFF
    // blocks; a file that was never closed lacks its markers.
    void close() override;

    // `info` must describe as many channels, at the same rate, as the config the
    // strategy was built from; throws std::invalid_argument otherwise.
    void writeHeader(const ChannelInfo& info) override;
    void writeEEGData(const EEGData& data) override;
    void writeMarker(const Marker& marker) override;

   private:
    struct Channel {
        std::string label;
        double      toVolts = 1.0;
    };

    void flushSamples();
    // Logs, once, that the stream could not take what was written to it.
    void reportWriteFailure();
    void writeAnnotations();
    void reset();

    ExclusiveOutputFile  outputFile;
    std::string          deviceName;
    std::vector<Channel> channels;
    double               sampleRateHz;
    std::size_t          samplesPerBuffer;

    bool                headerWritten        = false;
    bool                reportedBadSample    = false;
    bool                reportedWriteFailure = false;
    std::vector<float>  pendingSamples;  // sample-major, volts
    SampleTimeline      timeline{sampleRateHz};
    std::vector<Marker> markers;
};

#endif  // FIFFFORMATSTRATEGY_HPP
