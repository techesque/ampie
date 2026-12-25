// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A private PipeWire server with simulated devices, for tests that need audio but
// no hardware. The test must be started through pw-jack.
#pragma once

#include <jack/jack.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <thread>

namespace test {

inline std::string pipewirePath;
inline std::string pipewireConfig;

/// Everything started after this, libjack included, sees only the test server,
/// and finds none of the user's settings and presets. Call it before any other
/// thread exists.
inline void usePrivateServer(const std::filesystem::path& runtimeDir)
{
    std::filesystem::create_directory(runtimeDir);
    std::filesystem::permissions(runtimeDir, std::filesystem::perms::owner_all);
    for (const char* name : {"XDG_RUNTIME_DIR", "PIPEWIRE_RUNTIME_DIR"})
        setenv(name, runtimeDir.c_str(), 1);
    setenv("XDG_CONFIG_HOME", (runtimeDir / "config").c_str(), 1);
    for (const char* name : {"PIPEWIRE_REMOTE", "PIPEWIRE_QUANTUM", "PIPEWIRE_LATENCY", "PIPEWIRE_PROPS"})
        unsetenv(name);
}

inline bool eventually(const std::function<bool()>& condition)
{
    for (int i = 0; i < 100; ++i) {
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

class Server {
public:
    explicit Server(const std::filesystem::path& runtimeDir)
    {
        pid_ = fork();
        if (pid_ == 0) {
            execl(pipewirePath.c_str(), "pipewire", "-c", pipewireConfig.c_str(), nullptr);
            _exit(127);
        }
        if (!eventually([&] { return std::filesystem::exists(runtimeDir / "pipewire-0"); }))
            throw std::runtime_error("the test server did not start");
    }
    ~Server()
    {
        kill(pid_, SIGTERM);
        waitpid(pid_, nullptr, 0);
    }
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

private:
    pid_t pid_;
};

/// A JACK client whose ports are marked as physical, like those of a sound card.
class Device {
public:
    static constexpr float kStep = 1.0f / 1024.0f;
    static constexpr jack_nframes_t kLatency = 480;

    Device(const char* name, bool isInput)
    {
        jack_status_t ignored{};
        client_ = jack_client_open(name, JackNoStartServer, &ignored);
        if (!client_)
            throw std::runtime_error("cannot create a simulated device");
        const unsigned long flags = JackPortIsPhysical | JackPortIsTerminal;
        if (isInput) {
            capture_ = jack_port_register(client_, "capture_FL", JACK_DEFAULT_AUDIO_TYPE, flags | JackPortIsOutput, 0);
        } else {
            left_ = jack_port_register(client_, "playback_FL", JACK_DEFAULT_AUDIO_TYPE, flags | JackPortIsInput, 0);
            right_ = jack_port_register(client_, "playback_FR", JACK_DEFAULT_AUDIO_TYPE, flags | JackPortIsInput, 0);
        }
        jack_set_latency_callback(
            client_,
            [](jack_latency_callback_mode_t mode, void* self) { static_cast<Device*>(self)->reportLatency(mode); }, this);
        jack_set_process_callback(
            client_, [](jack_nframes_t n, void* self) { return static_cast<Device*>(self)->process(n); }, this);
        jack_activate(client_);
    }
    ~Device() { jack_client_close(client_); }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    float level() const { return level_; }               // latest peak received
    bool sidesMatch() const { return sidesMatch_; }      // so far
    int sequenceRun() const { return sequenceRun_; }     // blocks of unbroken test signal
    int blocks() const { return blocks_; }

private:
    void reportLatency(jack_latency_callback_mode_t mode)
    {
        jack_latency_range_t range{kLatency, kLatency};
        if (capture_ && mode == JackCaptureLatency)
            jack_port_set_latency_range(capture_, mode, &range);
        if (left_ && mode == JackPlaybackLatency)
            for (jack_port_t* port : {left_, right_})
                jack_port_set_latency_range(port, mode, &range);
    }

    /// The input device sends a staircase of 100 steps, which shows whether any
    /// sample was lost, repeated or altered on the way to the output device.
    int process(jack_nframes_t n)
    {
        if (capture_) {
            if (auto* out = static_cast<float*>(jack_port_get_buffer(capture_, n)))
                for (jack_nframes_t i = 0; i < n; ++i, step_ = (step_ + 1) % 100)
                    out[i] = static_cast<float>(step_) * kStep;
            return 0;
        }
        const auto* left = static_cast<const float*>(jack_port_get_buffer(left_, n));
        const auto* right = static_cast<const float*>(jack_port_get_buffer(right_, n));
        if (!left || !right)
            return 0;
        float top = 0.0f;
        bool unbroken = true;
        for (jack_nframes_t i = 0; i < n; ++i) {
            top = std::max(top, std::fabs(left[i]));
            if (left[i] != right[i])
                sidesMatch_ = false;
            const float expected = previous_ == 99.0f * kStep ? 0.0f : previous_ + kStep;
            unbroken = unbroken && left[i] == expected;
            previous_ = left[i];
        }
        level_ = top;
        sequenceRun_ = unbroken ? sequenceRun_ + 1 : 0;
        ++blocks_;
        return 0;
    }

    jack_client_t* client_ = nullptr;
    jack_port_t* capture_ = nullptr;
    jack_port_t* left_ = nullptr;
    jack_port_t* right_ = nullptr;
    int step_ = 0;
    float previous_ = 0.0f;
    std::atomic<float> level_{0.0f};
    std::atomic<bool> sidesMatch_{true};
    std::atomic<int> sequenceRun_{0};
    std::atomic<int> blocks_{0};
};

}  // namespace test
