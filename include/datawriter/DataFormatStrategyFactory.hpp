#ifndef DATAFORMATSTRATEGYFACTORY_HPP
#define DATAFORMATSTRATEGYFACTORY_HPP

#include <datawriter/IDataFormatStrategy.hpp>
#include <memory>
#include <string>

struct DeviceConfig;

// Builds the DataWriter format strategy selected by the config's output format.
// Adding a new output format means registering it here; nothing else in the
// runtime needs to change.
class DataFormatStrategyFactory {
   public:
    // Returns the strategy for the given format (case-insensitive): "csv", or
    // "fif" / "fiff". Formats that describe their channels in the file (FIFF)
    // take them from `device`.
    // Throws std::invalid_argument if the format is unknown or `device` cannot
    // be stored in it.
    static std::unique_ptr<IDataFormatStrategy> create(const std::string&  format,
                                                       const DeviceConfig& device);
};

#endif  // DATAFORMATSTRATEGYFACTORY_HPP
