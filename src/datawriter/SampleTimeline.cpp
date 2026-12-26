#include <algorithm>
#include <cstddef>
#include <datawriter/SampleTimeline.hpp>
#include <vector>

double SampleTimeline::duration() const {
    return static_cast<double>(timestamps.size()) / sampleRateHz;
}

double SampleTimeline::onsetOf(double timestamp) const {
    const double last = static_cast<double>(timestamps.size() - 1) / sampleRateHz;

    if (timestamp <= timestamps.front()) {
        return timestamp - timestamps.front();
    }
    if (timestamp >= timestamps.back()) {
        return last + (timestamp - timestamps.back());
    }

    // timestamps[after - 1] < timestamp <= timestamps[after]
    const auto after = static_cast<std::size_t>(
        std::upper_bound(timestamps.begin(), timestamps.end(), timestamp) - timestamps.begin());
    const double start  = timestamps[after - 1];
    const double span   = timestamps[after] - start;
    const double offset = span > 0.0 ? (timestamp - start) / span : 0.0;
    return (static_cast<double>(after - 1) + offset) / sampleRateHz;
}
