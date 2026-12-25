// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The JACK side of the application: the client, its connections to physical
// devices, and the worker thread that looks after both.
#pragma once

#include "audio/live_chain.hpp"
#include "audio/port_names.hpp"

#include <array>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ampie {

/// The buffer sizes to offer, in samples.
inline constexpr std::array<unsigned, 4> kBufferSizes{64, 128, 256, 512};

/// A snapshot of the engine, for display. Error texts are complete sentences or
/// messages for the user, and empty when all is well.
struct EngineStatus {
    bool running = false;     // connected to an audio server
    std::string serverError;  // why not running, or why running silently
    std::string routeError;   // a chosen device is missing or not connected
    std::string irError;      // the last IR could not be used
    unsigned irFailures = 0;  // goes up with each IR that could not be used

    unsigned sampleRate = 0;
    unsigned bufferSize = 0;           // what the server actually uses
    unsigned requestedBufferSize = 0;  // 0 means no request was made
    double latencyMs = 0.0;            // capture plus playback, as reported by the server
    float dspLoad = 0.0f;              // percent, as reported by the server
    unsigned xruns = 0;                // since the connection was made

    std::vector<InputChannel> inputs;  // physical devices only
    std::vector<OutputPair> outputs;
    std::string input;  // chosen ports; these stay chosen while unplugged
    std::string outputLeft;
    std::string outputRight;
    bool inputConnected = false;
    bool outputConnected = false;

    std::filesystem::path irPath;     // empty means the built-in cabinet
    std::filesystem::path missingIr;  // should be in use, but could not be loaded

    bool settled = false;  // no request is waiting or being carried out

    /// The IR to save with the settings, so that a missing one is not forgotten.
    const std::filesystem::path& chosenIr() const { return missingIr.empty() ? irPath : missingIr; }
};

/// All methods may be called from any thread. Requests return at once and are
/// carried out in order by the worker thread; status() shows the outcome.
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    /// The engine itself only touches the mute control: it starts out muted, and
    /// is muted again by start() and when the server stops.
    ParamBank& params() noexcept { return live_.params(); }

    /// Highest levels since the previous call, for one reader (the meters). See
    /// LiveChain. Zero while no audio is running.
    float takeInputPeak() noexcept { return live_.takeInputPeak(); }
    float takeOutputPeak() noexcept { return live_.takeOutputPeak(); }

    /// Connect to the server if necessary, then to the chosen devices, or to the
    /// first ones found if none were chosen. Also serves to reconnect after the
    /// server or a device has gone away. Always mutes, to avoid feedback.
    void start();

    /// Full JACK port names, as listed in the status.
    void selectInput(std::string port);
    void selectOutput(std::string left, std::string right);
    /// A request: the server decides. Remembered across reconnections.
    void requestBufferSize(unsigned frames);
    /// If the file cannot be used, the cabinet stays as it is.
    void loadIr(std::filesystem::path path);
    /// For settings that include their cabinet: if the file cannot be used, the
    /// built-in cabinet takes its place, and the status keeps the path in missingIr.
    void restoreIr(std::filesystem::path path);
    void clearIr();

    EngineStatus status() const;
    /// Blocks until all requests made so far have been carried out.
    void waitUntilIdle();

private:
    struct Client;  // one connection to a server

    void post(std::function<void()> task);

    // Worker thread.
    void run();
    void maintain();
    void openClient();
    void closeClient();
    void applyBufferSize();
    void refreshDevices();
    void connectRoute();
    void updateStatus();
    std::string describeRouteProblem() const;

    LiveChain live_;

    std::unique_ptr<Client> client_;  // worker only; null while not connected

    // Worker only; copied to status_ by updateStatus().
    EngineStatus current_;
    // A request to connect stands until it first succeeds, because devices can
    // turn up some time after the server. Once connected, a device that goes
    // away is not reconnected unasked.
    bool inputPending_ = false;
    bool outputPending_ = false;

    mutable std::mutex mutex_;  // never taken by JACK's threads
    std::condition_variable wake_;
    std::deque<std::function<void()>> tasks_;
    bool busy_ = false;  // from taking a task until the status shows its outcome
    bool quit_ = false;
    EngineStatus status_;

    std::thread worker_;  // last, so that everything it uses exists
};

}  // namespace ampie
