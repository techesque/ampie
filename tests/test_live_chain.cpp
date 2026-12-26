// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/live_chain.hpp"
#include "tests/check.hpp"
#include "tests/temp_dir.hpp"

#include <sndfile.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>

using namespace ampie;
using namespace test;

namespace {

void writeIr(const std::filesystem::path& path)
{
    SF_INFO info{};
    info.samplerate = 48000;
    info.channels = 1;
    info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
    std::vector<float> samples(1000);
    samples[0] = 1.0f;
    samples[40] = -0.5f;
    SNDFILE* file = sf_open(path.c_str(), SFM_WRITE, &info);
    sf_write_float(file, samples.data(), static_cast<sf_count_t>(samples.size()));
    sf_close(file);
}

/// Runs `in` through the chain and checks that both sides are the same.
std::vector<float> play(LiveChain& live, const std::vector<float>& in)
{
    std::vector<float> left(in.size(), 9.0f);
    std::vector<float> right(in.size(), 9.0f);
    live.process(in.data(), left.data(), right.data(), in.size());
    CHECK(left == right);
    return left;
}

}  // namespace

TEST_CASE(live_starts_muted)
{
    LiveChain live;
    const auto in = guitar(0.5, 48000);
    CHECK(live.params().muted());
    CHECK(peak(play(live, in)) == 0.0);
    live.params().setMuted(false);
    CHECK(peak(play(live, in)) > 0.01);

    // Same result as the chain on its own.
    LiveChain fresh;
    fresh.params().setMuted(false);
    AmpChain chain;
    chain.prepare(48000.0);
    std::vector<float> expected(in.size());
    std::vector<float> right(in.size());
    chain.process(in.data(), expected.data(), right.data(), in.size());
    CHECK(play(fresh, in) == expected);
}

TEST_CASE(live_missing_buffers)
{
    LiveChain live;
    live.params().setMuted(false);
    const auto in = guitar(0.5, 9600);
    std::vector<float> out(in.size(), 9.0f);
    live.process(in.data(), nullptr, nullptr, in.size());
    live.process(in.data(), nullptr, out.data(), in.size());
    CHECK(peak(out) > 0.01 && peak(out) < 1.0);
    live.process(nullptr, out.data(), out.data(), out.size());
    live.process(nullptr, out.data(), nullptr, 0);

    LiveChain idle;
    idle.params().setMuted(false);
    idle.process(nullptr, out.data(), out.data(), out.size());
    CHECK(peak(out) == 0.0);
}

TEST_CASE(live_rate_change)
{
    const TempDir dir;
    writeIr(dir / "cab.wav");
    LiveChain live;
    live.params().setMuted(false);
    live.loadIr(dir / "cab.wav");
    const auto in = guitar(0.5, 9600);
    CHECK(peak(play(live, in)) > 0.01);

    // Silent, rather than out of tune, until the worker has caught up.
    live.setSessionRate(44100);
    CHECK(peak(play(live, in)) == 0.0);
    live.update();
    CHECK(live.irPath() == dir / "cab.wav" && live.irError().empty());

    // The IR really is in use again, prepared for the new rate.
    AmpChain chain;
    chain.prepare(44100.0);
    chain.publishIr(ampie::loadIr(dir / "cab.wav", 44100.0));
    std::vector<float> expected(in.size());
    std::vector<float> right(in.size());
    chain.process(in.data(), expected.data(), right.data(), in.size());
    CHECK(play(live, in) == expected);

    // The file may be gone by the time it is needed again.
    std::filesystem::remove(dir / "cab.wav");
    live.setSessionRate(48000);
    live.update();
    CHECK(live.irPath().empty() && !live.irError().empty());
    CHECK(live.missingIr() == dir / "cab.wav");  // not forgotten
    AmpChain builtIn;
    builtIn.prepare(48000.0);
    builtIn.process(in.data(), expected.data(), right.data(), in.size());
    CHECK(play(live, in) == expected);
}

TEST_CASE(live_unsupported_rate)
{
    LiveChain live;
    live.params().setMuted(false);
    const auto in = guitar(0.5, 9600);
    for (const unsigned rate : {0u, 4000u, 1000000u}) {
        live.setSessionRate(rate);
        live.update();
        CHECK(!live.rateError().empty());
        CHECK(peak(play(live, in)) == 0.0);
    }
    live.setSessionRate(48000);
    live.update();
    CHECK(live.rateError().empty());
    CHECK(peak(play(live, in)) > 0.01);
}

TEST_CASE(live_ir_errors)
{
    const TempDir dir;
    writeIr(dir / "good.wav");
    std::ofstream(dir / "bad.wav") << "this is not audio";

    LiveChain live;
    live.loadIr(dir / "good.wav");
    CHECK(live.irPath() == dir / "good.wav" && live.irError().empty() && live.irFailures() == 0);
    unsigned failures = 0;
    for (const char* name : {"bad.wav", "missing.wav", "missing.wav"}) {
        live.loadIr(dir / name);
        CHECK(live.irFailures() == ++failures);
        CHECK(live.irPath() == dir / "good.wav");  // the old one stays in use
        CHECK(live.irError().find(name) != std::string::npos);
    }
    CHECK(live.missingIr().empty());

    // Unless the IR belongs to other settings: then the old one has to go.
    live.restoreIr(dir / "missing.wav");
    CHECK(live.irFailures() == ++failures && live.irError().find("missing.wav") != std::string::npos);
    CHECK(live.irPath().empty() && live.missingIr() == dir / "missing.wav");
    live.loadIr(dir / "bad.wav");
    CHECK(live.missingIr() == dir / "missing.wav");  // still the one that was wanted
    live.restoreIr(dir / "good.wav");
    CHECK(live.irPath() == dir / "good.wav" && live.missingIr().empty() && live.irError().empty());

    live.restoreIr(dir / "missing.wav");
    live.clearIr();
    CHECK(live.irPath().empty() && live.missingIr().empty() && live.irError().empty());
}

TEST_CASE(live_peak_levels)
{
    LiveChain live;
    const auto in = guitar(0.5, 9600);
    const auto top = static_cast<float>(peak(in));
    CHECK(live.takeInputPeak() == 0.0f && live.takeOutputPeak() == 0.0f);

    // Muted: the input can be checked before anything is heard.
    play(live, in);
    CHECK(live.takeInputPeak() == top && live.takeOutputPeak() == 0.0f);
    CHECK(live.takeInputPeak() == 0.0f);  // reading starts afresh

    // The highest of several blocks counts, and the input gain does not.
    live.params().setMuted(false);
    live.params().set(ParamId::input, 12.0f);
    const auto out = play(live, in);
    play(live, std::vector<float>(64));
    CHECK(live.takeInputPeak() == top);
    CHECK(live.takeOutputPeak() >= static_cast<float>(peak(out)) && peak(out) > 0.01);

    // A faulty sample does not hide the others.
    auto broken = in;
    broken[10] = std::numeric_limits<float>::quiet_NaN();
    play(live, broken);
    CHECK(live.takeInputPeak() == top);

    // The input is still measured while the output waits for a new rate.
    live.setSessionRate(44100);
    live.takeOutputPeak();
    play(live, in);
    CHECK(live.takeInputPeak() == top && live.takeOutputPeak() == 0.0f);
}

/// A new session must not begin with the tail of the old one, nor with the short
/// fade that muting normally causes.
TEST_CASE(live_restart_is_silent)
{
    LiveChain live;
    live.params().setMuted(false);
    const auto in = guitar(0.5, 48000);
    CHECK(peak(play(live, in)) > 0.01);
    live.params().setMuted(true);
    live.restart();
    CHECK(peak(play(live, in)) == 0.0);
}

TEST_CASE(live_stereo)
{
    LiveChain live;
    live.params().setMuted(false);
    live.params().set(ParamId::roomOn, 1.0f);
    const auto in = guitar(0.5, 48000);
    std::vector<float> left(in.size());
    std::vector<float> right(in.size());
    live.process(in.data(), left.data(), right.data(), in.size());
    CHECK(left != right);
    AmpChain chain;
    chain.prepare(48000.0);
    chain.params().set(ParamId::roomOn, 1.0f);
    std::vector<float> expectedLeft(in.size());
    std::vector<float> expectedRight(in.size());
    chain.process(in.data(), expectedLeft.data(), expectedRight.data(), in.size());
    CHECK(left == expectedLeft && right == expectedRight);
    CHECK(live.takeOutputPeak() == static_cast<float>(std::max(peak(left), peak(right))));

    // A mono device gets both sides in one.
    live.params().setMonoOutput(true);
    live.restart();
    play(live, in);  // checks that the sides are the same
}

/// Sample-rate changes, IR loads and controls while audio is running. Also
/// meant to be run with the thread sanitizer.
TEST_CASE(live_threads)
{
    const TempDir dir;
    writeIr(dir / "cab.wav");
    LiveChain live;
    live.params().setMuted(false);

    std::atomic<bool> stop{false};
    std::atomic<bool> valid{true};
    std::atomic<int> audible{0};
    std::thread audio([&] {
        const auto in = guitar(0.5, 512);
        std::vector<float> left(in.size());
        std::vector<float> right(in.size());
        while (!stop) {
            live.process(in.data(), left.data(), right.data(), in.size());
            if (!std::all_of(left.begin(), left.end(), [](float x) { return std::fabs(x) <= 1.0f; }))
                valid = false;
            if (peak(left) > 0.0)
                ++audible;
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
    });
    std::thread server([&] {
        for (unsigned i = 0; !stop; ++i) {
            live.setSessionRate(i % 2 ? 44100 : 48000);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
    });

    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    for (int i = 0; std::chrono::steady_clock::now() < end; ++i) {
        live.update();
        if (i % 7 == 0)
            live.loadIr(dir / "cab.wav");
        if (i % 11 == 0)
            live.clearIr();
        if (i % 13 == 0)
            live.restart();
    }
    stop = true;
    audio.join();
    server.join();
    CHECK(valid);
    CHECK(audible > 0);
}
