#include <gtest/gtest.h>
#include <matio.h>

#include <chrono>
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
constexpr float  kCh3       = 3.75F;
constexpr float  kCh4       = 4.25F;
constexpr double kTs1       = 12.5;
constexpr double kTs2       = 12.75;
constexpr double kMarkerTs  = 13.25;
constexpr double kTolerance = 1e-6;

fs::path makeTempFilePath(const std::string& nameStem) {
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    return fs::temp_directory_path() / (nameStem + "_" + suffix + ".mat");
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
    const auto filePath = makeTempFilePath("mat_records");

    {
        MATFormatStrategy strategy;
        strategy.open(filePath.string());
        strategy.writeHeader();
        strategy.writeEEGData(EEGData{kTs1, {kCh1, kCh2}});
        strategy.writeEEGData(EEGData{kTs2, {kCh3, kCh4}});
        strategy.writeMarker(Marker{"stimulus_on", kMarkerTs});
        strategy.close();
    }

    ScopedMatFile matFile(filePath);
    ASSERT_NE(matFile.handle, nullptr);

    matvar_t* eegTs = Mat_VarRead(matFile.handle, "eeg_timestamps");
    ASSERT_NE(eegTs, nullptr);

    const std::span<const size_t> tsDims(eegTs->dims, static_cast<size_t>(eegTs->rank));
    ASSERT_GE(tsDims.size(), 1U);
    EXPECT_EQ(tsDims[0], 2U);
    const std::span<const double> tsData(static_cast<const double*>(eegTs->data), tsDims[0]);
    EXPECT_NEAR(tsData[0], kTs1, kTolerance);
    Mat_VarFree(eegTs);

    matvar_t* eegCh = Mat_VarRead(matFile.handle, "eeg_channels");
    ASSERT_NE(eegCh, nullptr);

    const std::span<const size_t> chDims(eegCh->dims, static_cast<size_t>(eegCh->rank));
    ASSERT_GE(chDims.size(), 2U);
    EXPECT_EQ(chDims[0], 2U);
    EXPECT_EQ(chDims[1], 2U);
    const std::span<const double> chData(static_cast<const double*>(eegCh->data),
                                         chDims[0] * chDims[1]);
    EXPECT_NEAR(chData[1], static_cast<double>(kCh3), kTolerance);
    EXPECT_NEAR(chData[2], static_cast<double>(kCh2), kTolerance);
    Mat_VarFree(eegCh);

    matvar_t* markerNames = Mat_VarRead(matFile.handle, "marker_names");
    ASSERT_NE(markerNames, nullptr);
    matvar_t* cell = Mat_VarGetCell(markerNames, 0);
    ASSERT_NE(cell, nullptr);

    const std::span<const size_t> cellDims(cell->dims, static_cast<size_t>(cell->rank));
    ASSERT_GE(cellDims.size(), 2U);
    EXPECT_EQ(std::string(static_cast<const char*>(cell->data), cellDims[1]), "stimulus_on");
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
