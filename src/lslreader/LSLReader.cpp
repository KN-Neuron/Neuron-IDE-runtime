#include "lslreader/LSLReader.hpp"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <data_structures/EEGData.hpp>
#include <exception>
#include <logging/Logging.hpp>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lsl_cpp.h"

namespace {
constexpr double kResolveTimeout     = 1.0;  // seconds per resolve attempt
constexpr double kPullTimeout        = 0.2;  // seconds; bounds stop-token check latency
constexpr int    kInletBufferSeconds = 360;  // liblsl default inlet buffer length
constexpr int    kSenderChunkLength  = 0;    // 0: the sender decides chunk granularity
// Disables liblsl's silent recovery so a dropped stream surfaces as lsl::lost_error
// and is re-resolved (and re-validated) here instead.
constexpr bool   kRecoverSilently     = false;
constexpr double kSampleRateTolerance = 0.5;  // Hz

quill::Logger* logger() { return logging::logger(logging::Subsystem::LslReader); }

// Offsets of the enabled channels within a pulled sample, in the order the
// config declares them. Validates the config first: the reader indexes into raw
// samples with these offsets, so it cannot take the config's invariants on
// trust, and a hand-built DeviceConfig has not been through config_parser.
std::vector<std::size_t> validatedChannelOffsets(const DeviceConfig& config) {
    config.validate();

    std::vector<std::size_t> indices;
    indices.reserve(config.channels.size());

    for (const ChannelConfig& channel : config.channels) {
        if (channel.enabled) {
            indices.push_back(static_cast<std::size_t>(channel.index));
        }
    }

    if (indices.empty()) {
        throw std::invalid_argument("LSLReader: config for stream '" + config.lsl.name +
                                    "' enables no channels");
    }
    return indices;
}

// True when the enabled channels are the whole sample in stream order, so it can
// be forwarded without copying.
bool coversWholeSample(const std::vector<std::size_t>& indices, int expectedChannelCount) {
    if (indices.size() != static_cast<std::size_t>(expectedChannelCount)) {
        return false;
    }
    for (std::size_t position = 0; position < indices.size(); ++position) {
        if (indices[position] != position) {
            return false;
        }
    }
    return true;
}

std::vector<double> pickChannels(const std::vector<double>&      sample,
                                 const std::vector<std::size_t>& indices) {
    std::vector<double> selected;
    selected.reserve(indices.size());
    for (const std::size_t index : indices) {
        selected.push_back(sample[index]);
    }
    return selected;
}

void validateStream(const lsl::stream_info& info, const LSLConfig& config) {
    if (info.channel_count() != config.expectedChannelCount) {
        throw std::runtime_error("LSLReader: stream '" + config.name + "' exposes " +
                                 std::to_string(info.channel_count()) +
                                 " channels but config expects " +
                                 std::to_string(config.expectedChannelCount));
    }

    const double srate = info.nominal_srate();
    if (std::abs(srate - config.expectedSampleRateHz) > kSampleRateTolerance) {
        throw std::runtime_error("LSLReader: stream '" + config.name + "' reports " +
                                 std::to_string(srate) + " Hz but config expects " +
                                 std::to_string(config.expectedSampleRateHz) + " Hz");
    }
}

std::optional<lsl::stream_info> resolveStream(const LSLConfig&       config,
                                              const std::stop_token& stopToken) {
    while (!stopToken.stop_requested()) {
        std::vector<lsl::stream_info> results =
            lsl::resolve_stream("name", config.name, 1, kResolveTimeout);

        if (!results.empty()) {
            validateStream(results.front(), config);
            return results.front();
        }
    }
    return std::nullopt;
}

void logStreamingStarted(const lsl::stream_info& info, std::size_t forwardedChannels) {
    LOG_INFO(logger(), "Streaming from '{}' at {} Hz, forwarding {} of {} channels", info.name(),
             info.nominal_srate(), forwardedChannels, info.channel_count());
}
}  // namespace

LSLReader::LSLReader(DeviceConfig deviceConfig)
    : config(std::move(deviceConfig)),
      enabledChannelIndices(validatedChannelOffsets(config)),
      forwardsWholeSample(
          coversWholeSample(enabledChannelIndices, config.lsl.expectedChannelCount)) {}

LSLReader::~LSLReader() { stop(); }

void LSLReader::start(std::shared_ptr<moodycamel::ConcurrentQueue<EEGData>> eegQueue,
                      FailureCallback                                       onFailure) {
    stop();

    this->eegQueue  = std::move(eegQueue);
    this->onFailure = std::move(onFailure);
    {
        const std::scoped_lock lock(stateMutex);
        failureReason = nullptr;
        currentState  = AcquisitionState::Resolving;
    }
    stateChanged.notify_all();

    readerThread = std::jthread([this](const std::stop_token& stopToken) {
        try {
            readLoop(stopToken);
        } catch (const std::exception& e) {
            LOG_ERROR(logger(), "Acquisition stopped: {}", e.what());
            fail(std::current_exception());
        }
    });
}

void LSLReader::stop() {
    if (readerThread.joinable()) {
        readerThread.request_stop();
    }
    if (readerThread.joinable()) {
        readerThread.join();
    }

    {
        const std::scoped_lock lock(stateMutex);
        if (currentState != AcquisitionState::Failed) {
            currentState = AcquisitionState::Idle;
        }
    }
    stateChanged.notify_all();
}

AcquisitionState LSLReader::state() const {
    const std::scoped_lock lock(stateMutex);
    return currentState;
}

AcquisitionState LSLReader::waitWhileResolving(std::chrono::steady_clock::time_point deadline,
                                               const std::stop_token& stopToken) const {
    std::unique_lock lock(stateMutex);
    stateChanged.wait_until(lock, stopToken, deadline,
                            [this] { return currentState != AcquisitionState::Resolving; });
    return currentState;
}

std::exception_ptr LSLReader::failure() const {
    const std::scoped_lock lock(stateMutex);
    return failureReason;
}

void LSLReader::setState(AcquisitionState next) {
    {
        const std::scoped_lock lock(stateMutex);
        currentState = next;
    }
    stateChanged.notify_all();
}

void LSLReader::fail(std::exception_ptr reason) {
    {
        const std::scoped_lock lock(stateMutex);
        failureReason = std::move(reason);
        currentState  = AcquisitionState::Failed;
    }
    stateChanged.notify_all();

    if (onFailure) {
        onFailure();
    }
}

void LSLReader::readLoop(const std::stop_token& stopToken) {
    while (!stopToken.stop_requested()) {
        setState(AcquisitionState::Resolving);

        const std::optional<lsl::stream_info> info = resolveStream(config.lsl, stopToken);
        if (!info.has_value()) {
            return;  // stop requested while waiting for the cap
        }

        try {
            lsl::stream_inlet inlet(*info, kInletBufferSeconds, kSenderChunkLength,
                                    kRecoverSilently);
            inlet.set_postprocessing(lsl::post_clocksync | lsl::post_dejitter |
                                     lsl::post_monotonize);

            std::vector<double> sample;
            bool                streaming = false;
            while (!stopToken.stop_requested()) {
                const double timestamp = inlet.pull_sample(sample, kPullTimeout);
                if (timestamp == 0.0) {
                    continue;
                }

                if (forwardsWholeSample) {
                    eegQueue->enqueue(EEGData{timestamp, std::move(sample)});
                } else {
                    eegQueue->enqueue(
                        EEGData{timestamp, pickChannels(sample, enabledChannelIndices)});
                }

                // Reported on the first queued sample, not on resolve: a stream
                // that resolves but never delivers is not acquiring anything.
                if (!streaming) {
                    streaming = true;
                    setState(AcquisitionState::Streaming);
                    logStreamingStarted(*info, enabledChannelIndices.size());
                }
            }
        } catch (const lsl::lost_error& e) {
            LOG_WARNING(logger(), "Stream '{}' lost ({}); re-resolving", config.lsl.name, e.what());
        }
    }
}
