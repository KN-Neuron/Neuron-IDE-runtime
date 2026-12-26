#ifndef SAMPLETIMELINE_HPP
#define SAMPLETIMELINE_HPP

#include <cstddef>
#include <vector>

// The LSL timestamps of the samples written so far, for formats that store
// samples at a fixed rate without timestamps (FIFF, EDF, BDF). Places a marker
// by its LSL timestamp between the recorded samples' timestamps, so device
// clock drift and dropped samples do not shift it the way an onset computed at
// the nominal rate would.
class SampleTimeline {
   public:
    explicit SampleTimeline(double sampleRateHz) : sampleRateHz(sampleRateHz) {}

    void add(double timestamp) { timestamps.push_back(timestamp); }
    void clear() { timestamps.clear(); }

    [[nodiscard]] bool        empty() const { return timestamps.empty(); }
    [[nodiscard]] std::size_t size() const { return timestamps.size(); }
    // Length of the recorded samples in seconds at the nominal rate.
    [[nodiscard]] double duration() const;

    // Seconds from the first sample to `timestamp`: interpolated between the
    // recorded samples' timestamps, and extrapolated at real time outside them
    // (so a marker before the first sample has a negative onset).
    // Requires at least one recorded sample.
    [[nodiscard]] double onsetOf(double timestamp) const;

   private:
    double              sampleRateHz;
    std::vector<double> timestamps;
};

#endif  // SAMPLETIMELINE_HPP
