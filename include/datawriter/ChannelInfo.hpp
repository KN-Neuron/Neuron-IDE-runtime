#ifndef CHANNELINFO_HPP
#define CHANNELINFO_HPP

#include <config/ChannelConfig.hpp>
#include <vector>

struct ChannelInfo {
    // Enabled channels, in the order of EEGData::channels.
    std::vector<ChannelConfig> channels;
    double                     sampleRateHz = 0.0;
};

#endif  // CHANNELINFO_HPP
