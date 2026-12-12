#ifndef MATFORMATSTRATEGY_HPP
#define MATFORMATSTRATEGY_HPP

#include <matio.h>

#include <datawriter/IDataFormatStrategy.hpp>
#include <string>
#include <vector>

class MATFormatStrategy : public IDataFormatStrategy {
   public:
    MATFormatStrategy() = default;
    ~MATFormatStrategy() override;

    MATFormatStrategy(const MATFormatStrategy&)            = delete;
    MATFormatStrategy& operator=(const MATFormatStrategy&) = delete;
    MATFormatStrategy(MATFormatStrategy&&)                 = delete;
    MATFormatStrategy& operator=(MATFormatStrategy&&)      = delete;

    [[nodiscard]] std::string fileExtension() const override { return "mat"; }

    void open(const std::string& filepath) override;
    void close() override;

    void writeHeader() override;
    void writeEEGData(const EEGData& data) override;
    void writeMarker(const Marker& marker) override;

   private:
    void flushToMatFile(mat_t* targetFile);

    mat_t*                           matFile = nullptr;
    std::vector<double>              eegTimestamps;
    std::vector<std::vector<double>> eegChannels;
    std::vector<double>              markerTimestamps;
    std::vector<std::string>         markerNames;
};

#endif  // MATFORMATSTRATEGY_HPP
