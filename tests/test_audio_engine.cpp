// Runs AudioEngine against a private PipeWire server with simulated devices.
// Must be started through pw-jack, so that libjack is PipeWire's.
// Arguments: pipewire, pw-metadata, the server's config file, ampie-live.
#include "audio/audio_engine.hpp"
#include "tests/check.hpp"
#include "tests/temp_dir.hpp"

#include <jack/jack.h>
#include <signal.h>
#include <sndfile.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

using namespace ampie;
using namespace test;

namespace {

std::string pipewirePath;
std::string metadataPath;
std::string configPath;
std::string livePath;

bool eventually(const std::function<bool()>& condition)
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
            execl(pipewirePath.c_str(), "pipewire", "-c", configPath.c_str(), nullptr);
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

void writeIr(const std::filesystem::path& path)
{
    SF_INFO info{};
    info.samplerate = 48000;
    info.channels = 1;
    info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
    const auto samples = noise(0.5, 2000);
    SNDFILE* file = sf_open(path.c_str(), SFM_WRITE, &info);
    sf_write_float(file, samples.data(), static_cast<sf_count_t>(samples.size()));
    sf_close(file);
}

/// Lets the signal chain run for a while before looking at its output.
void waitForBlocks(const Device& device, int count)
{
    const int goal = device.blocks() + count;
    CHECK(eventually([&] { return device.blocks() >= goal; }));
}

std::string describe(const EngineStatus& s)
{
    return (s.running ? "running, " : "stopped, ") + std::to_string(s.sampleRate) + " Hz, buffer " +
           std::to_string(s.bufferSize) + ", " + std::to_string(s.inputs.size()) + " inputs, " +
           std::to_string(s.outputs.size()) + " outputs; " + s.serverError + s.routeError + s.irError;
}

void testEngine(const std::filesystem::path& runtimeDir, const std::filesystem::path& irPath)
{
    AudioEngine engine;
    const auto settled = [&](const std::function<bool(const EngineStatus&)>& condition) {
        return eventually([&] { return condition(engine.status()); });
    };
    CHECK(engine.params().muted());

    std::printf("no server\n");
    engine.start();
    engine.waitUntilIdle();
    CHECK(!engine.status().running && !engine.status().serverError.empty());
    engine.loadIr(irPath);
    engine.waitUntilIdle();
    CHECK(engine.status().irPath == irPath);

    auto server = std::make_unique<Server>(runtimeDir);

    std::printf("server without devices\n");
    engine.start();
    engine.waitUntilIdle();
    CHECK(engine.status().running && engine.status().serverError.empty());
    CHECK(engine.status().inputs.empty() && engine.status().outputs.empty());
    CHECK(!engine.status().routeError.empty());

    std::printf("devices appear\n");
    auto guitarIn = std::make_unique<Device>("Test Guitar", true);
    auto speakers = std::make_unique<Device>("Test Speakers", false);
    CHECK(settled([](const EngineStatus& s) { return s.inputs.size() == 1 && s.outputs.size() == 1; }));
    CHECK(!engine.status().inputConnected);  // nothing is connected unasked
    engine.start();
    CHECK(settled([](const EngineStatus& s) { return s.inputConnected && s.outputConnected && s.routeError.empty(); }));
    CHECK(engine.status().inputs.at(0).label == "Test Guitar, input 1 (FL)");
    CHECK(engine.status().outputs.at(0).label == "Test Speakers, outputs 1-2 (FL/FR)");
    CHECK(engine.status().sampleRate == 48000);

    std::printf("mute and unmute\n");
    CHECK(engine.params().muted());
    waitForBlocks(*speakers, 20);
    CHECK(speakers->level() == 0.0f);
    engine.params().setMuted(false);
    CHECK(eventually([&] { return speakers->level() > 0.01f; }));

    std::printf("reported latency\n");
    CHECK(settled([](const EngineStatus& s) { return std::fabs(s.latencyMs - 2000.0 * Device::kLatency / 48000.0) < 0.01; }));

    std::printf("buffer sizes, with every sample accounted for\n");
    engine.params().setBypass(true);
    for (const unsigned frames : {64u, 128u, 256u, 512u}) {
        engine.requestBufferSize(frames);
        CHECK_MSG(settled([&](const EngineStatus& s) { return s.bufferSize == frames; }), std::to_string(frames));
        CHECK_MSG(eventually([&] { return speakers->sequenceRun() > 50; }), std::to_string(frames));
    }
    CHECK(speakers->sidesMatch());
    engine.params().setBypass(false);

    std::printf("sample-rate change\n");
    const auto forceRate = [](const char* rate) {
        return std::system(("'" + metadataPath + "' -n settings 0 clock.force-rate " + rate + " >/dev/null").c_str());
    };
    CHECK(forceRate("44100") == 0);
    CHECK(settled([](const EngineStatus& s) { return s.sampleRate == 44100; }));
    waitForBlocks(*speakers, 50);
    CHECK(eventually([&] { return speakers->level() > 0.01f; }));
    CHECK(engine.status().irPath == irPath && engine.status().irError.empty());
    CHECK(engine.status().serverError.empty());
    CHECK(forceRate("0") == 0);

    std::printf("unplugged output\n");
    speakers.reset();
    CHECK(settled([](const EngineStatus& s) { return !s.outputConnected && s.outputs.empty() && s.inputConnected; }));
    CHECK(engine.status().routeError.find("Test Speakers") != std::string::npos);
    speakers = std::make_unique<Device>("Test Speakers", false);
    CHECK(settled([](const EngineStatus& s) { return s.outputs.size() == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(!engine.status().outputConnected);
    engine.start();
    CHECK(engine.params().muted());
    CHECK(settled([](const EngineStatus& s) { return s.outputConnected && s.routeError.empty(); }));

    std::printf("choosing devices\n");
    auto other = std::make_unique<Device>("Other Speakers", false);
    CHECK(settled([](const EngineStatus& s) { return s.outputs.size() == 2; }));
    engine.params().setMuted(false);
    engine.selectOutput("Other Speakers:playback_FL", "Other Speakers:playback_FR");
    CHECK(eventually([&] { return other->level() > 0.01f && speakers->level() == 0.0f; }));
    CHECK(settled([](const EngineStatus& s) { return s.outputConnected && s.routeError.empty(); }));
    engine.selectInput("No Such Device:capture_FL");
    CHECK(settled([](const EngineStatus& s) { return s.routeError.find("No Such Device") != std::string::npos; }));
    CHECK(eventually([&] { return other->level() < 1e-4f; }));
    engine.selectInput("Test Guitar:capture_FL");
    CHECK(settled([](const EngineStatus& s) { return s.inputConnected && s.routeError.empty(); }));

    std::printf("server stops and comes back\n");
    engine.params().setMuted(false);
    server.reset();
    CHECK(settled([](const EngineStatus& s) { return !s.running && !s.serverError.empty(); }));
    CHECK(engine.params().muted());
    CHECK(engine.status().inputs.empty() && engine.status().input == "Test Guitar:capture_FL");
    // Abandoned, not closed: see AudioEngine::closeClient().
    for (auto* device : {&guitarIn, &speakers, &other})
        static_cast<void>(device->release());
    server = std::make_unique<Server>(runtimeDir);
    // Real devices, too, appear some time after the server.
    engine.start();
    CHECK(settled([](const EngineStatus& s) { return s.running && !s.routeError.empty(); }));
    guitarIn = std::make_unique<Device>("Test Guitar", true);
    other = std::make_unique<Device>("Other Speakers", false);
    const bool reconnected = settled([](const EngineStatus& s) {
        return s.running && s.serverError.empty() && s.inputConnected && s.outputConnected && s.bufferSize == 512;
    });
    CHECK_MSG(reconnected, describe(engine.status()));
    CHECK(engine.params().muted());
    engine.params().setMuted(false);
    CHECK(eventually([&] { return other->level() > 0.01f; }));

    std::printf("ampie-live\n");
    // Run after the engine's own checks; a second client is allowed.
    const auto live = [](const std::string& arguments) {
        return std::system((arguments.starts_with("printf") ? arguments : "'" + livePath + "' " + arguments).c_str());
    };
    CHECK(live("--list | grep -q 'Test Guitar, input 1 (FL)'") == 0);
    CHECK(live("printf 'unmute\\ngain 7.5\\nvoicing lead\\nstatus\\nquit\\n' | '" + livePath +
               "' --buffer 128 | grep -q 'Sound on, voicing lead'") == 0);
    CHECK(live("--buffer 100 2>/dev/null") != 0);
    CHECK(live("--input 99 </dev/null >/dev/null 2>&1") != 0);
}

}  // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);  // keeps the log useful after a crash
    if (argc != 5) {
        std::fprintf(stderr, "usage: pw-jack test-audio-engine pipewire pw-metadata server.conf ampie-live\n");
        return 2;
    }
    pipewirePath = argv[1];
    metadataPath = argv[2];
    configPath = argv[3];
    livePath = argv[4];

    // Everything started from here, libjack included, sees only the test server.
    const TempDir dir;
    const std::filesystem::path runtimeDir = dir / "run";
    std::filesystem::create_directory(runtimeDir);
    for (const char* name : {"XDG_RUNTIME_DIR", "PIPEWIRE_RUNTIME_DIR"})
        setenv(name, runtimeDir.c_str(), 1);
    for (const char* name : {"PIPEWIRE_REMOTE", "PIPEWIRE_QUANTUM", "PIPEWIRE_LATENCY", "PIPEWIRE_PROPS"})
        unsetenv(name);
    writeIr(dir / "cab.wav");

    static const Register engineTest("audio_engine", [&] { testEngine(runtimeDir, dir / "cab.wav"); });
    return run("audio_engine");
}
