#include <algorithm>
#include <array>
#include <config/ChannelConfig.hpp>
#include <datawriter/VoltageUnits.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

double voltsPerUnit(const ChannelConfig& channel) {
    constexpr double kMilli = 1e-3;
    constexpr double kMicro = 1e-6;
    constexpr double kNano  = 1e-9;

    static constexpr std::array<std::pair<std::string_view, double>, 14> kUnits{{
        {"v", 1.0},
        {"volt", 1.0},
        {"volts", 1.0},
        {"mv", kMilli},
        {"millivolt", kMilli},
        {"millivolts", kMilli},
        {"uv", kMicro},
        {"\xC2\xB5v", kMicro},  // µV, micro sign
        {"\xCE\xBCv", kMicro},  // μV, Greek small mu
        {"microvolt", kMicro},
        {"microvolts", kMicro},
        {"nv", kNano},
        {"nanovolt", kNano},
        {"nanovolts", kNano},
    }};

    // ASCII only: std::tolower follows the locale, which the embedded Python
    // sets to the user's, and on macOS it then rewrites the bytes of "µ".
    std::string unit = channel.unit;
    std::transform(unit.begin(), unit.end(), unit.begin(), [](char character) {
        return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                    : character;
    });
    for (const auto& [name, factor] : kUnits) {
        if (unit == name) {
            return factor;
        }
    }
    throw std::invalid_argument("channel '" + channel.label + "' has unit '" + channel.unit +
                                "', which is not a voltage; use volts, millivolts, microvolts or "
                                "nanovolts");
}
