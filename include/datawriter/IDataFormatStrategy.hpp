#ifndef IDATAFORMATSTRATEGY_HPP
#define IDATAFORMATSTRATEGY_HPP

#include <string>

struct ChannelInfo;
struct EEGData;
struct Marker;

class IDataFormatStrategy {
   public:
    IDataFormatStrategy()          = default;
    virtual ~IDataFormatStrategy() = default;

    IDataFormatStrategy(const IDataFormatStrategy&)            = delete;
    IDataFormatStrategy& operator=(const IDataFormatStrategy&) = delete;
    IDataFormatStrategy(IDataFormatStrategy&&)                 = delete;
    IDataFormatStrategy& operator=(IDataFormatStrategy&&)      = delete;

    virtual std::string fileExtension() const = 0;

    // Creates `filepath` for writing. Must throw rather than overwrite an
    // existing file - a truncated recording cannot be recovered - and must
    // write through the handle that created it (see ExclusiveOutputFile).
    virtual void open(const std::string& filepath) = 0;
    virtual void close()                           = 0;

    virtual void writeHeader(const ChannelInfo& info) = 0;
    virtual void writeEEGData(const EEGData& data)    = 0;
    virtual void writeMarker(const Marker& marker)    = 0;
};

#endif  // IDATAFORMATSTRATEGY_HPP
