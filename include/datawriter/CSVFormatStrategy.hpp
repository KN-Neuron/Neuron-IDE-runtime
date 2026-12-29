#ifndef CSVFORMATSTRATEGY_HPP
#define CSVFORMATSTRATEGY_HPP

#include <cstddef>
#include <datawriter/ExclusiveOutputFile.hpp>
#include <datawriter/IDataFormatStrategy.hpp>
#include <string>

// One row per EEG sample or marker, one column per channel:
//
//   type,timestamp,sample_rate_hz,marker,Fz (uV),Pz (uV)
//   eeg,1234.567891,250,,1.25,2.5
//   marker,1234.570012,250,stimulus_on,,
class CSVFormatStrategy : public IDataFormatStrategy {
   public:
    CSVFormatStrategy() = default;
    ~CSVFormatStrategy() override;

    CSVFormatStrategy(const CSVFormatStrategy&)            = delete;
    CSVFormatStrategy& operator=(const CSVFormatStrategy&) = delete;
    CSVFormatStrategy(CSVFormatStrategy&&)                 = delete;
    CSVFormatStrategy& operator=(CSVFormatStrategy&&)      = delete;

    std::string fileExtension() const override { return "csv"; }

    void open(const std::string& filepath) override;
    void close() override;

    void writeHeader(const ChannelInfo& info) override;
    void writeEEGData(const EEGData& data) override;
    void writeMarker(const Marker& marker) override;

   private:
    ExclusiveOutputFile outputFile;
    std::size_t         channelCount = 0;
    double              sampleRateHz = 0.0;
};

#endif  // CSVFORMATSTRATEGY_HPP
