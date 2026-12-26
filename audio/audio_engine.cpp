// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/audio_engine.hpp"

#include <jack/jack.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <string_view>
#include <utility>

namespace ampie {

namespace {

/// How often the worker looks for changes reported by the audio side.
constexpr auto kPollInterval = std::chrono::milliseconds(50);
/// Long enough for the mute fade to reach the output at any usual buffer size.
constexpr auto kFadeOutTime = std::chrono::milliseconds(50);

struct JackFree {
    void operator()(const char** names) const { jack_free(names); }
};
using JackNames = std::unique_ptr<const char*[], JackFree>;

std::vector<std::string> toStrings(const JackNames& names)
{
    std::vector<std::string> strings;
    for (std::size_t i = 0; names && names[i]; ++i)
        strings.emplace_back(names[i]);
    return strings;
}

/// Physical ports only, which leaves out other applications and the monitor
/// ports that would feed the output back into the input.
std::vector<std::string> physicalPorts(jack_client_t* client, unsigned long direction)
{
    return toStrings(JackNames(jack_get_ports(client, nullptr, JACK_DEFAULT_AUDIO_TYPE, JackPortIsPhysical | direction)));
}

/// PipeWire's libjack (seen in 1.6.2) aborts with a double free when a client
/// that still had connections is closed after the server has died.
bool closingDeadClientCrashes()
{
    return std::string_view(jack_get_version_string()).find("PipeWire") != std::string_view::npos;
}

}  // namespace

// --- Client -----------------------------------------------------------------

/// Everything JACK's threads can reach. Kept apart from the engine because an
/// abandoned client may still make callbacks; see AudioEngine::closeClient().
struct AudioEngine::Client {
    jack_client_t* handle = nullptr;
    jack_port_t* in = nullptr;
    jack_port_t* left = nullptr;
    jack_port_t* right = nullptr;
    std::atomic<LiveChain*> live{nullptr};

    // The callbacks only set these, because calling back into JACK from them is
    // not allowed.
    std::atomic<bool> serverLost{false};
    std::atomic<bool> portsChanged{false};
    std::atomic<unsigned> xruns{0};

    /// Returns false if the server refuses. Audio starts as soon as it succeeds.
    bool activate();
    /// Make `wanted` the only connection of one of our ports, or leave it with
    /// none if `wanted` is empty.
    void connect(jack_port_t* ours, const std::string& wanted);

    static int onProcess(jack_nframes_t frames, void* arg);
    static int onSampleRate(jack_nframes_t rate, void* arg);
    static int onXrun(void* arg);
    static void onPortRegistration(jack_port_id_t, int, void* arg);
    static void onShutdown(void* arg);
};

int AudioEngine::Client::onProcess(jack_nframes_t frames, void* arg)
{
    auto& self = *static_cast<Client*>(arg);
    const auto buffer = [frames](jack_port_t* port) {
        return static_cast<float*>(jack_port_get_buffer(port, frames));
    };
    if (LiveChain* live = self.live)
        live->process(buffer(self.in), buffer(self.left), buffer(self.right), frames);
    return 0;
}

int AudioEngine::Client::onSampleRate(jack_nframes_t rate, void* arg)
{
    if (LiveChain* live = static_cast<Client*>(arg)->live)
        live->setSessionRate(rate);
    return 0;
}

int AudioEngine::Client::onXrun(void* arg)
{
    static_cast<Client*>(arg)->xruns.fetch_add(1, std::memory_order_relaxed);
    return 0;
}

void AudioEngine::Client::onPortRegistration(jack_port_id_t, int, void* arg)
{
    static_cast<Client*>(arg)->portsChanged = true;
}

void AudioEngine::Client::onShutdown(void* arg) { static_cast<Client*>(arg)->serverLost = true; }

bool AudioEngine::Client::activate()
{
    jack_on_shutdown(handle, onShutdown, this);
    // The buffer size may change at any time without preparation, because
    // LiveChain::process() accepts any block size.
    if (jack_set_process_callback(handle, onProcess, this) != 0 ||
        jack_set_sample_rate_callback(handle, onSampleRate, this) != 0 ||
        jack_set_xrun_callback(handle, onXrun, this) != 0 ||
        jack_set_port_registration_callback(handle, onPortRegistration, this) != 0)
        return false;

    in = jack_port_register(handle, "input", JACK_DEFAULT_AUDIO_TYPE, JackPortIsInput, 0);
    left = jack_port_register(handle, "output_left", JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
    right = jack_port_register(handle, "output_right", JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
    return in && left && right && jack_activate(handle) == 0;
}

void AudioEngine::Client::connect(jack_port_t* ours, const std::string& wanted)
{
    const char* name = jack_port_name(ours);
    const bool isInput = jack_port_flags(ours) & JackPortIsInput;

    for (const auto& existing : toStrings(JackNames(jack_port_get_connections(ours))))
        if (existing != wanted)
            jack_disconnect(handle, isInput ? existing.c_str() : name, isInput ? name : existing.c_str());
    // The status shows whether this worked.
    if (!wanted.empty() && !jack_port_connected_to(ours, wanted.c_str()))
        jack_connect(handle, isInput ? wanted.c_str() : name, isInput ? name : wanted.c_str());
}

// --- Engine -----------------------------------------------------------------

AudioEngine::AudioEngine()
{
    // libjack prints to stderr by default, possibly from the audio thread.
    // Failures that matter are reported through the status instead.
    jack_set_error_function([](const char*) {});
    jack_set_info_function([](const char*) {});
    worker_ = std::thread([this] { run(); });
}

AudioEngine::~AudioEngine()
{
    {
        const std::lock_guard lock(mutex_);
        quit_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

// --- Requests ---------------------------------------------------------------

void AudioEngine::post(std::function<void()> task)
{
    {
        const std::lock_guard lock(mutex_);
        tasks_.push_back(std::move(task));
    }
    wake_.notify_one();
}

void AudioEngine::start()
{
    // Here rather than on the worker, so a later unmute cannot be overridden.
    params().setMuted(true);
    post([this] {
        inputPending_ = outputPending_ = true;
        if (client_ && client_->serverLost)
            closeClient();
        if (!client_)
            openClient();
        if (client_) {
            refreshDevices();
            if (current_.input.empty() && !current_.inputs.empty())
                current_.input = current_.inputs.front().port;
            if (current_.outputLeft.empty() && !current_.outputs.empty()) {
                current_.outputLeft = current_.outputs.front().left;
                current_.outputRight = current_.outputs.front().right;
            }
            connectRoute();
        }
    });
}

void AudioEngine::selectInput(std::string port)
{
    post([this, port = std::move(port)] {
        current_.input = port;
        inputPending_ = true;
        connectRoute();
    });
}

void AudioEngine::selectOutput(std::string left, std::string right)
{
    post([this, left = std::move(left), right = std::move(right)] {
        current_.outputLeft = left;
        current_.outputRight = right;
        outputPending_ = true;
        connectRoute();
    });
}

void AudioEngine::requestBufferSize(unsigned frames)
{
    post([this, frames] {
        current_.requestedBufferSize = frames;
        applyBufferSize();
    });
}

void AudioEngine::loadIr(std::filesystem::path path)
{
    post([this, path = std::move(path)] { live_.loadIr(path); });
}

void AudioEngine::restoreIr(std::filesystem::path path)
{
    post([this, path = std::move(path)] { live_.restoreIr(path); });
}

void AudioEngine::clearIr()
{
    post([this] { live_.clearIr(); });
}

EngineStatus AudioEngine::status() const
{
    const std::lock_guard lock(mutex_);
    EngineStatus status = status_;
    status.settled = tasks_.empty() && !busy_;
    return status;
}

void AudioEngine::waitUntilIdle()
{
    std::promise<void> done;
    post([&done] { done.set_value(); });
    done.get_future().wait();
}

// --- Worker thread ----------------------------------------------------------

void AudioEngine::run()
{
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, kPollInterval, [this] { return quit_ || !tasks_.empty(); });
            if (quit_)
                break;
            if (!tasks_.empty()) {
                task = std::move(tasks_.front());
                tasks_.pop_front();
                busy_ = true;
            }
        }
        if (task)
            task();
        maintain();
    }

    if (client_ && !client_->serverLost && !params().muted()) {
        params().setMuted(true);
        std::this_thread::sleep_for(kFadeOutTime);
    }
    closeClient();
}

void AudioEngine::maintain()
{
    if (client_ && client_->serverLost) {
        closeClient();
        params().setMuted(true);
        current_.serverError = "The audio server has stopped. Reconnect once it is running again.";
    }
    live_.update();
    if (client_ && client_->portsChanged.exchange(false)) {
        refreshDevices();
        connectRoute();
    }
    updateStatus();
}

void AudioEngine::openClient()
{
    jack_status_t ignored{};
    jack_client_t* handle = jack_client_open("ampie", JackNoStartServer, &ignored);
    if (!handle) {
        current_.serverError =
            "No audio server was found. With PipeWire, check that it is running and start this program "
            "through pw-jack. Otherwise, start a JACK server.";
        return;
    }
    client_ = std::make_unique<Client>();
    client_->handle = handle;

    live_.setSessionRate(jack_get_sample_rate(handle));
    live_.restart();
    client_->live = &live_;

    if (!client_->activate()) {
        closeClient();
        current_.serverError = "The audio server refused the connection.";
        return;
    }
    current_.serverError.clear();
    applyBufferSize();
}

void AudioEngine::closeClient()
{
    if (client_ && client_->serverLost && closingDeadClientCrashes()) {
        // Stop it, cut it off from the engine, and abandon it together with the
        // state its callbacks use. This costs a little memory each time the
        // server goes away. A real JACK library, on the other hand, has to be
        // closed before it can connect again.
        jack_deactivate(client_->handle);
        client_->live = nullptr;
        static_cast<void>(client_.release());
    } else if (client_) {
        jack_client_close(client_->handle);
        client_.reset();
    }
    current_.inputs.clear();
    current_.outputs.clear();
}

void AudioEngine::applyBufferSize()
{
    if (client_ && current_.requestedBufferSize > 0)
        jack_set_buffer_size(client_->handle, current_.requestedBufferSize);  // the status shows what came of it
}

void AudioEngine::refreshDevices()
{
    current_.inputs = describeInputs(physicalPorts(client_->handle, JackPortIsOutput));
    current_.outputs = describeOutputs(physicalPorts(client_->handle, JackPortIsInput));
}

void AudioEngine::connectRoute()
{
    if (!client_ || client_->serverLost)
        return;
    if (inputPending_)
        client_->connect(client_->in, current_.input);
    if (outputPending_) {
        // A mono device gets the mix of both sides, through the left port. Connecting
        // both ports to it would double the level.
        const bool mono = !current_.outputLeft.empty() && current_.outputRight == current_.outputLeft;
        params().setMonoOutput(mono);
        client_->connect(client_->left, current_.outputLeft);
        client_->connect(client_->right, mono ? std::string() : current_.outputRight);
    }
}

void AudioEngine::updateStatus()
{
    current_.running = client_ != nullptr;
    if (client_) {
        current_.sampleRate = jack_get_sample_rate(client_->handle);
        current_.bufferSize = jack_get_buffer_size(client_->handle);
        current_.dspLoad = jack_cpu_load(client_->handle);
        current_.xruns = client_->xruns.load(std::memory_order_relaxed);

        const auto connected = [](jack_port_t* ours, const std::string& other) {
            return !other.empty() && jack_port_connected_to(ours, other.c_str());
        };
        const bool mono = current_.outputLeft == current_.outputRight;
        current_.inputConnected = connected(client_->in, current_.input);
        current_.outputConnected =
            connected(client_->left, current_.outputLeft) && (mono || connected(client_->right, current_.outputRight));

        inputPending_ = inputPending_ && !current_.inputConnected;
        outputPending_ = outputPending_ && !current_.outputConnected;

        jack_latency_range_t capture{};
        jack_latency_range_t playback{};
        jack_port_get_latency_range(client_->in, JackCaptureLatency, &capture);
        jack_port_get_latency_range(client_->left, JackPlaybackLatency, &playback);
        current_.latencyMs = 1000.0 * (capture.max + playback.max) / std::max(1u, current_.sampleRate);

        current_.serverError = live_.rateError();
        current_.routeError = describeRouteProblem();
    } else {
        current_.sampleRate = current_.bufferSize = 0;
        current_.latencyMs = 0.0;
        current_.dspLoad = 0.0f;
        current_.inputConnected = current_.outputConnected = false;
        current_.routeError.clear();
    }
    current_.irPath = live_.irPath();
    current_.missingIr = live_.missingIr();
    current_.irError = live_.irError();
    current_.irFailures = live_.irFailures();

    const std::lock_guard lock(mutex_);
    status_ = current_;
    busy_ = false;
}

std::string AudioEngine::describeRouteProblem() const
{
    const auto describe = [](const char* side, const std::string& port, bool present, bool connected) -> std::string {
        if (connected)
            return {};
        if (port.empty())
            return std::string("No audio ") + side + " is selected. ";
        if (!present)
            return std::string("The ") + side + " \"" + port + "\" is not available. ";
        return std::string("The ") + side + " \"" + port + "\" is not connected. ";
    };
    const bool inputPresent = std::any_of(current_.inputs.begin(), current_.inputs.end(),
                                          [&](const InputChannel& i) { return i.port == current_.input; });
    const bool outputPresent =
        std::any_of(current_.outputs.begin(), current_.outputs.end(), [&](const OutputPair& o) {
            return o.left == current_.outputLeft && o.right == current_.outputRight;
        });
    std::string problem = describe("input", current_.input, inputPresent, current_.inputConnected) +
                          describe("output", current_.outputLeft, outputPresent, current_.outputConnected);
    if (!problem.empty())
        problem += "Choose another device, or plug it in and reconnect.";
    return problem;
}

}  // namespace ampie
