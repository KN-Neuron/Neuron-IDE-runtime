#include <data_structures/EEGData.hpp>
#include <data_structures/Marker.hpp>
#include <datawriter/CSVFormatStrategy.hpp>
#include <datawriter/ChannelInfo.hpp>
#include <limits>
#include <ostream>
#include <string>

namespace {
// Quote stuff that cannot be put in CSV normally
std::string escapeField(const std::string& field) {
    if (field.find_first_of(",\"\r\n") == std::string::npos) {
        return field;
    }
    std::string escaped = "\"";
    for (const char character : field) {
        if (character == '"') {
            escaped += '"';
        }
        escaped += character;
    }
    escaped += '"';
    return escaped;
}
}  // namespace

CSVFormatStrategy::~CSVFormatStrategy() { CSVFormatStrategy::close(); }

void CSVFormatStrategy::open(const std::string& filepath) {
    outputFile.open(filepath);
    // Override output stream precision, default is 6 digits,
    // which is far away from required precision.
    outputFile.stream().precision(std::numeric_limits<double>::max_digits10);
}

void CSVFormatStrategy::close() { outputFile.close(); }

void CSVFormatStrategy::writeHeader(const ChannelInfo& info) {
    channelCount = info.channels.size();
    sampleRateHz = info.sampleRateHz;

    std::ostream& out = outputFile.stream();
    out << "type,timestamp,sample_rate_hz,marker";

    // Add one new column per channel
    for (const ChannelConfig& channel : info.channels) {
        const std::string column =
            channel.unit.empty() ? channel.label : channel.label + " (" + channel.unit + ")";
        out << ',' << escapeField(column);
    }
    out << '\n';
}

void CSVFormatStrategy::writeEEGData(const EEGData& data) {
    std::ostream& out = outputFile.stream();
    out << "eeg," << data.timestamp << ',' << sampleRateHz << ',';
    for (const double value : data.channels) {
        out << ',' << value;
    }
    out << '\n';
}

void CSVFormatStrategy::writeMarker(const Marker& marker) {
    std::ostream& out = outputFile.stream();
    out << "marker," << marker.timestamp << ',' << sampleRateHz << ','
        << escapeField(marker.eventName) << std::string(channelCount, ',') << '\n';
}
