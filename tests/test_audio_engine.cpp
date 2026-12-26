// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs AudioEngine against a private PipeWire server with simulated devices.
// Must be started through pw-jack, so that libjack is PipeWire's.
// Arguments: pipewire, pw-metadata, the server's config file, ampie-live.
#include "audio/audio_engine.hpp"
#include "tests/check.hpp"
#include "tests/fake_audio.hpp"
#include "tests/temp_dir.hpp"

#include <sndfile.h>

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

std::string metadataPath;
std::string livePath;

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

    std::printf("stereo, and an output with one channel\n");
    CHECK(other->sidesMatch() && !engine.params().monoOutput());
    engine.params().set(ParamId::roomOn, 1.0f);
    CHECK(eventually([&] { return !other->sidesMatch(); }));
    // The same port twice is what a mono device looks like.
    engine.selectOutput("Test Speakers:playback_FL", "Test Speakers:playback_FL");
    engine.waitUntilIdle();
    CHECK(settled([](const EngineStatus& s) { return s.outputConnected && s.routeError.empty(); }));
    CHECK(engine.params().monoOutput());
    engine.selectOutput("Other Speakers:playback_FL", "Other Speakers:playback_FR");
    engine.waitUntilIdle();
    CHECK(settled([](const EngineStatus& s) { return s.outputConnected && s.routeError.empty(); }));
    CHECK(!engine.params().monoOutput());
    engine.params().set(ParamId::roomOn, 0.0f);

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
    // `commands` are typed in, and the output has to contain a line that matches.
    const auto answers = [&](const std::string& commands, const std::string& pattern) {
        const std::string line = "printf '" + commands + "\\nstatus\\nquit\\n' | '" + livePath + "' | grep -Eq '" +
                                 pattern + "'";
        CHECK_MSG(live(line) == 0, commands + ": " + pattern);
    };
    answers("chorus_on on\\ncomp_on 1", "^  chorus_on +on$");
    answers("chorus_on on\\nchorus_on off", "^  chorus_on +off$");
    answers("comp_on 1", "^  comp_on +on$");
    answers("trem_mode vibrato", "^  trem_mode +vibrato$");
    answers("room_decay 2.5", "^  room_decay +2\\.5 s ");
    answers("comp_ratio 99", "comp_ratio is out of range");
    answers("spring_on maybe", "expected \"on\" or \"off\"");
    answers("trem_mode phaser", "expected \"tremolo\" or \"vibrato\"");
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
    pipewireConfig = argv[3];
    livePath = argv[4];

    const TempDir dir;
    const std::filesystem::path runtimeDir = dir / "run";
    usePrivateServer(runtimeDir);
    writeIr(dir / "cab.wav");

    static const Register engineTest("audio_engine", [&] { testEngine(runtimeDir, dir / "cab.wav"); });
    return run("audio_engine");
}
