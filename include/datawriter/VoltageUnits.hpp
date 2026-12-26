#ifndef VOLTAGEUNITS_HPP
#define VOLTAGEUNITS_HPP

struct ChannelConfig;

// Factor that turns a sample in `channel.unit` into volts. Accepts volts,
// millivolts, microvolts and nanovolts, spelled out or as V / mV / uV / µV / nV,
// in any case. Throws std::invalid_argument for any other unit: formats that
// store a physical scale (FIFF, EDF, BDF) cannot record a sample without one.
double voltsPerUnit(const ChannelConfig& channel);

#endif  // VOLTAGEUNITS_HPP
