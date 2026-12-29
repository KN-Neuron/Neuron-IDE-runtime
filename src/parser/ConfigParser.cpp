#include "parser/ConfigParser.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {
using nlohmann::json;

const json* requireMember(const json& obj, const char* key, std::string_view ctx) {
    const auto member = obj.find(key);
    if (member == obj.end()) {
        throw std::invalid_argument("ConfigParser: missing '" + std::string(key) + "' in " +
                                    std::string(ctx));
    }
    return &(*member);
}

template <typename T>
T requireField(const json& obj, const char* key, std::string_view ctx) {
    return requireMember(obj, key, ctx)->get<T>();
}

template <typename T>
T optionalField(const json& obj, const char* key, const T& fallback) {
    const auto member = obj.find(key);
    return member == obj.end() ? fallback : member->get<T>();
}

bool toUnsigned(std::string_view text, int& out) {
    const bool digitsOnly =
        !text.empty() && std::all_of(text.begin(), text.end(), [](unsigned char character) {
            return std::isdigit(character) != 0;
        });
    if (!digitsOnly) {
        return false;
    }

    const char* const first   = text.data();
    const char* const last    = text.data() + text.size();
    const auto [parsed, code] = std::from_chars(first, last, out);
    return code == std::errc{} && parsed == last;
}

// "MAJOR.MINOR" -> ConfigVersion. Anything else ("1", "v1", "1.2.3", "") is
// rejected: a version that cannot be compared is worse than no version at all.
ConfigVersion parseConfigVersion(const std::string& text) {
    const std::size_t dot = text.find('.');
    ConfigVersion     version;

    if (dot == std::string::npos ||
        !toUnsigned(std::string_view(text).substr(0, dot), version.major) ||
        !toUnsigned(std::string_view(text).substr(dot + 1), version.minor)) {
        throw std::invalid_argument(
            "ConfigParser: 'config_version' must be \"MAJOR.MINOR\", got \"" + text + "\"");
    }
    return version;
}

// Checked before anything else is parsed: on an unsupported schema every later
// error would be a misleading missing/renamed field complaint.
ConfigVersion requireSupportedVersion(const json& root) {
    const ConfigVersion version =
        parseConfigVersion(requireField<std::string>(root, "config_version", "config root"));

    if (version.major != config_parser::kSupportedConfigMajor) {
        throw std::invalid_argument("ConfigParser: config_version " + version.toString() +
                                    " is not supported by this runtime (supports " +
                                    std::to_string(config_parser::kSupportedConfigMajor) + ".x)");
    }
    return version;
}

std::vector<ChannelConfig> parseChannels(const json& root) {
    const json& channelsJson = *requireMember(root, "channels", "config root");
    if (!channelsJson.is_array()) {
        throw std::invalid_argument("ConfigParser: 'channels' must be an array");
    }

    std::vector<ChannelConfig> channels;
    channels.reserve(channelsJson.size());

    for (const auto& entry : channelsJson) {
        ChannelConfig channel;
        channel.index   = requireField<int>(entry, "index", "channel");
        channel.label   = requireField<std::string>(entry, "label", "channel");
        channel.enabled = requireField<bool>(entry, "enabled", "channel");
        channel.unit    = requireField<std::string>(entry, "unit", "channel");

        channels.push_back(std::move(channel));
    }

    return channels;
}

LSLConfig parseLSLStream(const json& root) {
    const json& streamJson = *requireMember(root, "lsl_stream", "config root");

    LSLConfig lsl;
    lsl.name     = requireField<std::string>(streamJson, "name", "lsl_stream");
    lsl.type     = requireField<std::string>(streamJson, "type", "lsl_stream");
    lsl.sourceId = requireField<std::string>(streamJson, "source_id", "lsl_stream");
    lsl.expectedChannelCount =
        requireField<int>(streamJson, "expected_channel_count", "lsl_stream");
    lsl.expectedSampleRateHz =
        requireField<double>(streamJson, "expected_sample_rate_hz", "lsl_stream");

    return lsl;
}

ReferenceConfig parseReference(const json& root) {
    ReferenceConfig reference;
    if (root.contains("reference")) {
        const json& ref  = root.at("reference");
        reference.label  = requireField<std::string>(ref, "label", "reference");
        reference.scheme = requireField<std::string>(ref, "scheme", "reference");
    }
    return reference;
}

GroundConfig parseGround(const json& root) {
    GroundConfig ground;
    if (root.contains("ground")) {
        ground.label = requireField<std::string>(root.at("ground"), "label", "ground");
    }
    return ground;
}

OutputConfig parseOutput(const json& root) {
    OutputConfig output;
    if (root.contains("output")) {
        output.format = requireField<std::string>(root.at("output"), "format", "output");
    }
    return output;
}

// Unlike the other optional sections, every key in `display` is optional on its
// own: `{ "index": 1 }` alone is a complete statement ("fullscreen on monitor 1").
DisplayConfig parseDisplay(const json& root) {
    DisplayConfig display;
    if (root.contains("display")) {
        const json& displayJson = root.at("display");
        if (!displayJson.is_object()) {
            throw std::invalid_argument("ConfigParser: 'display' must be an object");
        }
        display.index      = optionalField(displayJson, "index", display.index);
        display.fullscreen = optionalField(displayJson, "fullscreen", display.fullscreen);
        display.width      = optionalField(displayJson, "width", display.width);
        display.height     = optionalField(displayJson, "height", display.height);
    }
    return display;
}

ImpedanceConfig parseImpedance(const json& root) {
    ImpedanceConfig impedance;
    if (root.contains("impedance_check")) {
        const json& imp         = root.at("impedance_check");
        impedance.supported     = requireField<bool>(imp, "supported", "impedance_check");
        impedance.thresholdKohm = requireField<double>(imp, "threshold_kohm", "impedance_check");
    }
    return impedance;
}
}  // namespace

DeviceConfig config_parser::parse(const std::string& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        throw std::runtime_error("ConfigParser: cannot open file: " + filePath);
    }

    try {
        return parseStream(file);
    } catch (const std::exception& e) {
        throw std::runtime_error("ConfigParser: failed to parse file " + filePath + " - " +
                                 e.what());
    }
}

DeviceConfig config_parser::parseStream(std::istream& stream) {
    json root;
    try {
        root = json::parse(stream);
    } catch (const json::parse_error& e) {
        throw std::runtime_error(std::string("ConfigParser: invalid JSON: ") + e.what());
    }

    if (!root.is_object()) {
        throw std::invalid_argument("ConfigParser: config root must be a JSON object");
    }

    try {
        DeviceConfig config;
        config.configVersion   = requireSupportedVersion(root);
        config.deviceName      = requireField<std::string>(root, "device_name", "config root");
        config.montageStandard = requireField<std::string>(root, "montage_standard", "config root");
        config.lsl             = parseLSLStream(root);
        config.reference       = parseReference(root);
        config.ground          = parseGround(root);
        config.channels        = parseChannels(root);
        config.impedance       = parseImpedance(root);
        config.display         = parseDisplay(root);
        config.output          = parseOutput(root);

        // Mapping is done; the semantic rules belong to the types themselves.
        config.validate();
        return config;
    } catch (const json::type_error& e) {
        throw std::invalid_argument(std::string("ConfigParser: field has wrong type: ") + e.what());
    }
}
