#ifndef CONFIGPARSER_HPP
#define CONFIGPARSER_HPP

#include <config/DeviceConfig.hpp>
#include <istream>
#include <string>

namespace config_parser {

// Schema major version this runtime understands. Configs declaring another
// major are rejected; any minor of this major is accepted (see README §5).
inline constexpr int kSupportedConfigMajor = 1;

DeviceConfig parse(const std::string& filePath);
DeviceConfig parseStream(std::istream& stream);

}  // namespace config_parser

#endif  // CONFIGPARSER_HPP
