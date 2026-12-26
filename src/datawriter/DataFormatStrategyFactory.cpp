#include <algorithm>
#include <cctype>
#include <datawriter/CSVFormatStrategy.hpp>
#include <datawriter/DataFormatStrategyFactory.hpp>
#include <datawriter/EDFFormatStrategy.hpp>
#include <datawriter/FIFFFormatStrategy.hpp>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace {
std::string toLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) { return std::tolower(character); });
    return value;
}

using StrategyCreator = std::function<std::unique_ptr<IDataFormatStrategy>(const DeviceConfig&)>;

std::unique_ptr<IDataFormatStrategy> createFiff(const DeviceConfig& device) {
    return std::make_unique<FIFFFormatStrategy>(device);
}

const std::unordered_map<std::string, StrategyCreator>& creators() {
    static const std::unordered_map<std::string, StrategyCreator> registry = {
        {"csv", [](const DeviceConfig&) { return std::make_unique<CSVFormatStrategy>(); }},
        {"fif", createFiff},
        {"fiff", createFiff},
        {"edf",
         [](const DeviceConfig& device) {
             return std::make_unique<EDFFormatStrategy>(device,
                                                        EDFFormatStrategy::Variant::EdfPlus);
         }},
        {"bdf",
         [](const DeviceConfig& device) {
             return std::make_unique<EDFFormatStrategy>(device,
                                                        EDFFormatStrategy::Variant::BdfPlus);
         }},
    };
    return registry;
}
}  // namespace

std::unique_ptr<IDataFormatStrategy> DataFormatStrategyFactory::create(const std::string&  format,
                                                                       const DeviceConfig& device) {
    const auto entry = creators().find(toLower(format));
    if (entry == creators().end()) {
        throw std::invalid_argument("DataFormatStrategyFactory: unknown output format '" + format +
                                    "'");
    }
    return entry->second(device);
}
