#ifndef MATFORMATSTRATEGY_HPP
#define MATFORMATSTRATEGY_HPP

#include <matio.h>

#include <cstddef>
#include <datawriter/IDataFormatStrategy.hpp>
#include <string>
#include <vector>

class MATFormatStrategy : public IDataFormatStrategy {
   public:
    explicit MATFormatStrategy(std::vector<std::string> channelNames = {});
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
    void flushEegBatch();
    void flushMarkerBatch();

    mat_t*                           matFile = nullptr;
    std::vector<std::string>         channelNames;
    std::vector<double>              eegTimestamps;
    std::vector<std::vector<double>> eegChannels;
    std::vector<double>              markerTimestamps;
    std::vector<std::string>         markerNames;
    std::size_t                      writtenEegSamples = 0;
};

#endif  // MATFORMATSTRATEGY_HPP
