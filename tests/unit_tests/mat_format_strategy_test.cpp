#include <gtest/gtest.h>
#include <matio.h>

#include <chrono>
#include <cstdint>
#include <data_structures/EEGData.hpp>
#include <data_structures/Marker.hpp>
#include <datawriter/MATFormatStrategy.hpp>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <system_error>

namespace {
namespace fs = std::filesystem;

constexpr float  kCh1       = 1.25F;
constexpr float  kCh2       = 2.5F;
constexpr double kTs1       = 12.5;
constexpr double kTolerance = 1e-6;

fs::path makeTempFilePath(const std::string& nameStem) {
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    return fs::temp_directory_path() / (nameStem + "_" + suffix + ".mat");
}

std::string readMatCharCell(const matvar_t* cell) {
    if (cell == nullptr) {
        return {};
    }
    const std::span<const size_t> dims(cell->dims, static_cast<size_t>(cell->rank));
    const std::size_t             len = dims[0] * dims[1];
    if (cell->data_type == MAT_T_UTF16 || cell->data_type == MAT_T_UINT16) {
        const std::span<const std::uint16_t> chars(static_cast<const std::uint16_t*>(cell->data),
                                                   len);
        std::string                          result;
        result.reserve(len);
        for (const std::uint16_t codeUnit : chars) {
            result.push_back(static_cast<char>(codeUnit));
        }
        return result;
    }
    return {static_cast<const char*>(cell->data), len};
}

struct ScopedMatFile {
    explicit ScopedMatFile(const fs::path& path)
        : handle(Mat_Open(path.string().c_str(), MAT_ACC_RDONLY)) {}
    ~ScopedMatFile() {
        if (handle != nullptr) {
            Mat_Close(handle);
        }
    }

    ScopedMatFile(const ScopedMatFile&)            = delete;
    ScopedMatFile& operator=(const ScopedMatFile&) = delete;
    mat_t*         handle                          = nullptr;

    ScopedMatFile(ScopedMatFile&&)            = delete;
    ScopedMatFile& operator=(ScopedMatFile&&) = delete;
};

void verifyChannelNames(mat_t* handle) {
    matvar_t* channelNames = Mat_VarRead(handle, "channel_names");
    ASSERT_NE(channelNames, nullptr);
    EXPECT_EQ(readMatCharCell(Mat_VarGetCell(channelNames, 0)), "Fz");
    EXPECT_EQ(readMatCharCell(Mat_VarGetCell(channelNames, 1)), "Cz");
    Mat_VarFree(channelNames);
}

void verifyEegVariables(mat_t* handle, std::size_t expectedCount) {
    matvar_t* eegTs = Mat_VarRead(handle, "eeg_timestamps");
    ASSERT_NE(eegTs, nullptr);
    const std::span<const size_t> tsDims(eegTs->dims, static_cast<size_t>(eegTs->rank));
    EXPECT_EQ(tsDims[0], expectedCount);
    const std::span<const double> tsData(static_cast<const double*>(eegTs->data), tsDims[0]);
    EXPECT_NEAR(tsData[expectedCount - 1], kTs1 + static_cast<double>(expectedCount - 1),
                kTolerance);
    Mat_VarFree(eegTs);

    matvar_t* eegCh = Mat_VarRead(handle, "eeg_channels");
    ASSERT_NE(eegCh, nullptr);
    const std::span<const size_t> chDims(eegCh->dims, static_cast<size_t>(eegCh->rank));
    EXPECT_EQ(chDims[0], expectedCount);
    const std::span<const double> chData(static_cast<const double*>(eegCh->data),
                                         chDims[0] * chDims[1]);
    EXPECT_NEAR(chData[(2 * expectedCount) - 1], static_cast<double>(kCh2), kTolerance);
    Mat_VarFree(eegCh);
}
}  // namespace

TEST(MATFormatStrategyTest, OpenRefusesToOverwriteAnExistingFile) {
    const auto filePath = makeTempFilePath("mat_existing");
    {
        std::ofstream existing(filePath);
        existing << "earlier recording\n";
    }

    MATFormatStrategy strategy;
    EXPECT_THROW(strategy.open(filePath.string()), std::system_error);

    fs::remove(filePath);
}

TEST(MATFormatStrategyTest, WritesEegChannelsAndMarkersToMatFile) {
    const auto            filePath      = makeTempFilePath("mat_records");
    constexpr std::size_t kTotalRecords = 300;

    {
        MATFormatStrategy strategy({"Fz", "Cz"});
        strategy.open(filePath.string());
        strategy.writeHeader();
        for (std::size_t idx = 0; idx < kTotalRecords; ++idx) {
            const auto timestamp = kTs1 + static_cast<double>(idx);
            strategy.writeEEGData(EEGData{timestamp, {kCh1, kCh2}});
            strategy.writeMarker(Marker{"stimulus_" + std::to_string(idx), timestamp});
        }
        strategy.close();
    }

    ScopedMatFile matFile(filePath);
    ASSERT_NE(matFile.handle, nullptr);
    verifyChannelNames(matFile.handle);
    verifyEegVariables(matFile.handle, kTotalRecords);

    matvar_t* markerNames = Mat_VarRead(matFile.handle, "marker_names");
    ASSERT_NE(markerNames, nullptr);
    EXPECT_EQ(readMatCharCell(Mat_VarGetCell(markerNames, 0)), "stimulus_0");
    EXPECT_EQ(readMatCharCell(Mat_VarGetCell(markerNames, kTotalRecords - 1)), "stimulus_299");
    Mat_VarFree(markerNames);

    fs::remove(filePath);
}

TEST(MATFormatStrategyTest, HandlesEmptyCloseDoubleCloseAndDestructorFlush) {
    const auto emptyPath = makeTempFilePath("mat_empty");
    {
        MATFormatStrategy strategy;
        strategy.open(emptyPath.string());
        strategy.close();
        strategy.close();
    }
    EXPECT_TRUE(fs::exists(emptyPath));
    fs::remove(emptyPath);

    const auto dtorPath = makeTempFilePath("mat_dtor");
    {
        MATFormatStrategy strategy;
        strategy.open(dtorPath.string());
        strategy.writeEEGData(EEGData{kTs1, {kCh1}});
    }
    ScopedMatFile matFile(dtorPath);
    ASSERT_NE(matFile.handle, nullptr);
    matvar_t* eegTs = Mat_VarRead(matFile.handle, "eeg_timestamps");
    ASSERT_NE(eegTs, nullptr);
    Mat_VarFree(eegTs);

    fs::remove(dtorPath);
}

TEST(MATFormatStrategyTest, HandlesReopenEmptyChannelsAndMissingDirectory) {
    const auto firstPath  = makeTempFilePath("mat_reopen_1");
    const auto secondPath = makeTempFilePath("mat_reopen_2");

    {
        MATFormatStrategy strategy;
        strategy.open(firstPath.string());
        strategy.writeEEGData(EEGData{kTs1, {}});
        strategy.open(secondPath.string());
        strategy.close();

        const auto badPath = fs::temp_directory_path() / "nonexistent_dir" / "out.mat";
        EXPECT_THROW(strategy.open(badPath.string()), std::system_error);
    }

    fs::remove(firstPath);
    fs::remove(secondPath);
}