// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Impulse responses: convolution accuracy, preparation, files and hand-over.
#include "dsp/amp_chain.hpp"
#include "dsp/cab_ir.hpp"
#include "dsp/cabinet.hpp"
#include "tests/check.hpp"
#include "tests/temp_dir.hpp"

#include <sndfile.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <thread>

using namespace ampie;
using namespace test;

namespace {

std::vector<float> decayingNoise(std::size_t n, unsigned seed, float decay = 200.0f)
{
    auto x = noise(1.0, n, seed);
    for (std::size_t i = 0; i < n; ++i)
        x[i] *= std::exp(-static_cast<float>(i) / decay);
    return x;
}

/// Prepared taps in natural order, without the padding.
std::vector<float> tapsOf(const CabIr& ir) { return {ir.reversedTaps.rbegin(), ir.reversedTaps.rend()}; }

std::vector<float> convolve(const std::vector<float>& x, const std::vector<float>& taps)
{
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        double sum = 0.0;
        for (std::size_t k = 0; k < std::min(taps.size(), i + 1); ++k)
            sum += static_cast<double>(taps[k]) * x[i - k];
        y[i] = static_cast<float>(sum);
    }
    return y;
}

double maxDifference(const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0)
{
    double worst = 0.0;
    for (std::size_t i = from; i < a.size(); ++i)
        worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
    return worst;
}

std::vector<float> run(Cabinet& cabinet, std::vector<float> x, bool enabled = true, bool immediate = false)
{
    for (std::size_t i = 0; i < x.size(); i += kTickSamples) {
        cabinet.tick(enabled, immediate && i == 0);
        cabinet.process(x.data() + i, std::min(kTickSamples, x.size() - i));
    }
    return x;
}

void writeWav(const std::filesystem::path& path, const std::vector<float>& interleaved, int rate, int channels)
{
    SF_INFO info{};
    info.samplerate = rate;
    info.channels = channels;
    info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
    SNDFILE* file = sf_open(path.c_str(), SFM_WRITE, &info);
    CHECK(file != nullptr);
    sf_write_float(file, interleaved.data(), static_cast<sf_count_t>(interleaved.size()));
    sf_close(file);
}

}  // namespace

TEST_CASE(ir_convolution)
{
    const auto in = noise(0.5, 9000, 11);
    // Lengths around the alignment and history limits, including one that gets
    // truncated (2064 taps are kept at 48 kHz).
    for (const std::size_t length : {1, 31, 32, 33, 500, 2063, 2064, 2065, 5000}) {
        auto ir = prepareIr(decayingNoise(length, 5, 900.0f), 48000.0, 48000.0);
        const auto reference = convolve(in, tapsOf(*ir));
        Cabinet cabinet;
        cabinet.prepare(48000.0);
        cabinet.mailbox().publish(std::move(ir));
        const double error = maxDifference(run(cabinet, in, true, true), reference);
        CHECK_MSG(error < 1e-5 * std::max(1.0, peak(reference)), std::to_string(length) + " taps: " + std::to_string(error));
    }

    // Zero added latency: a unit impulse comes out on the sample it went in.
    Cabinet cabinet;
    cabinet.prepare(48000.0);
    cabinet.mailbox().publish(prepareIr({1.0f}, 48000.0, 48000.0));
    std::vector<float> impulse(64, 0.0f);
    impulse[0] = 1.0f;
    const auto out = run(cabinet, impulse, true, true);
    CHECK(std::fabs(out[0] - 1.0f) < 1e-5f);
    CHECK(peak(out, 1) == 0.0);
}

TEST_CASE(ir_preparation)
{
    // Truncated to 43 ms and faded, with the part before the fade unchanged.
    const auto source = decayingNoise(6000, 5, 3000.0f);
    const auto taps = tapsOf(*prepareIr(source, 48000.0, 48000.0));
    CHECK(maxIrTaps(48000.0) == 2064);
    CHECK(peak(taps, 2064) == 0.0);  // only padding beyond
    const double scale = taps[0] / source[0];
    for (std::size_t i = 0; i < 2064 - 240; ++i)
        CHECK(std::fabs(taps[i] - source[i] * scale) < 1e-5);
    CHECK(std::fabs(taps[2063]) < 1e-3 * peak(taps));

    // A short IR is not faded.
    const auto shortTaps = tapsOf(*prepareIr({1.0f, 0.5f, 0.25f}, 48000.0, 48000.0));
    CHECK(std::fabs(shortTaps[2] / shortTaps[0] - 0.25f) < 1e-6f);

    // Level is normalised whatever the source level or rate, and the frequency
    // response survives resampling.
    const auto response = [](const std::vector<float>& t, double hz, double rate) {
        auto padded = t;
        padded.resize(8192);
        std::complex<double> sum = 0.0;
        for (std::size_t i = 0; i < padded.size(); ++i)
            sum += static_cast<double>(padded[i]) * std::polar(1.0, -2.0 * 3.14159265358979 * hz * static_cast<double>(i) / rate);
        return toDb(std::abs(sum));
    };
    const auto makeResonance = [](double rate) {  // smooth onset, two damped modes
        std::vector<float> x(static_cast<std::size_t>(0.04 * rate));
        for (std::size_t i = 0; i < x.size(); ++i) {
            const double t = static_cast<double>(i) / rate;
            x[i] = static_cast<float>(std::exp(-t * 400.0) * std::sin(2.0 * 3.14159265358979 * 120.0 * t) +
                                      std::exp(-t * 3000.0) * std::sin(2.0 * 3.14159265358979 * 2500.0 * t));
        }
        return x;
    };
    for (const double from : {44100.0, 48000.0, 96000.0}) {
        for (const double to : {44100.0, 48000.0, 96000.0}) {
            for (const float level : {0.001f, 1.0f, 1000.0f}) {
                auto x = makeResonance(from);
                for (float& s : x)
                    s *= level;
                const auto prepared = tapsOf(*prepareIr(x, from, to));
                CHECK(std::fabs(guitarBandGain(prepared, to) - 1.0) < 1e-3);
                const auto direct = tapsOf(*prepareIr(makeResonance(to), to, to));
                for (const double hz : {80.0, 120.0, 500.0, 2500.0, 5000.0}) {
                    const double error = response(prepared, hz, to) - response(direct, hz, to);
                    CHECK_MSG(std::fabs(error) < 0.3, std::to_string(from) + " to " + std::to_string(to) + " at " +
                                                          std::to_string(hz) + " Hz: " + std::to_string(error) + " dB");
                }
            }
        }
    }

    // Unusable data is refused.
    CHECK_THROWS(prepareIr({}, 48000.0, 48000.0), IrError);
    CHECK_THROWS(prepareIr(std::vector<float>(100, 0.0f), 48000.0, 48000.0), IrError);
    CHECK_THROWS(prepareIr({1.0f, std::numeric_limits<float>::quiet_NaN()}, 48000.0, 48000.0), IrError);
    CHECK_THROWS(prepareIr({1.0f}, 0.0, 48000.0), IrError);
    std::vector<float> late(4800, 0.0f);
    late[4000] = 1.0f;
    CHECK_THROWS(prepareIr(late, 48000.0, 48000.0), IrError);
}

TEST_CASE(ir_files)
{
    const TempDir dir;
    const auto left = decayingNoise(3000, 5);
    writeWav(dir / "mono.wav", left, 48000, 1);
    std::vector<float> stereo;
    for (const float s : left) {
        stereo.push_back(s);
        stereo.push_back(-0.3f);
    }
    writeWav(dir / "stereo.wav", stereo, 48000, 2);
    writeWav(dir / "silent.wav", std::vector<float>(3000, 0.0f), 48000, 1);
    writeWav(dir / "empty.wav", {}, 48000, 1);
    writeWav(dir / "nan.wav", std::vector<float>(3000, std::numeric_limits<float>::quiet_NaN()), 48000, 1);
    writeWav(dir / "rate.wav", left, 1000, 1);
    std::ofstream(dir / "text.wav") << "this is not audio";

    const auto expected = prepareIr(left, 48000.0, 48000.0)->reversedTaps;
    CHECK(loadIr(dir / "mono.wav", 48000.0)->reversedTaps == expected);
    CHECK(loadIr(dir / "stereo.wav", 48000.0)->reversedTaps == expected);  // first channel
    CHECK(loadIr(dir / "mono.wav", 96000.0)->sampleRate == 96000.0);

    for (const char* bad : {"silent.wav", "empty.wav", "nan.wav", "rate.wav", "text.wav", "missing.wav"}) {
        try {
            loadIr(dir / bad, 48000.0);
            CHECK_MSG(false, std::string("accepted ") + bad);
        } catch (const IrError& e) {
            std::printf("  %s\n", e.what());
            CHECK(std::string(e.what()).find(bad) != std::string::npos);  // names the file
        }
    }
}

TEST_CASE(cabinet_switching)
{
    const auto in = noise(0.3, 9600, 21);
    auto first = prepareIr(decayingNoise(2000, 5), 48000.0, 48000.0);
    auto second = prepareIr(decayingNoise(2000, 6), 48000.0, 48000.0);
    const auto firstReference = convolve(in, tapsOf(*first));
    const auto secondReference = convolve(in, tapsOf(*second));

    // During a swap the output is a weighted average of the two cabinets, and
    // afterwards it is exactly the new one: no gap while its history fills.
    Cabinet cabinet;
    cabinet.prepare(48000.0);
    cabinet.mailbox().publish(std::move(first));
    std::vector<float> out = in;
    for (std::size_t i = 0; i < out.size(); i += kTickSamples) {
        if (i == 4800)
            cabinet.mailbox().publish(std::move(second));
        cabinet.tick(true, i == 0);
        cabinet.process(out.data() + i, kTickSamples);
    }
    const std::size_t fade = 960;
    double worst = 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double mix = i < 4800 ? 0.0 : std::min(1.0, static_cast<double>(i - 4800) / static_cast<double>(fade));
        worst = std::max(worst, std::fabs(out[i] - (firstReference[i] * (1.0 - mix) + secondReference[i] * mix)));
    }
    CHECK_MSG(worst < 1e-4, std::to_string(worst));

    // Off passes the signal through. The fallback is a level-matched cabinet.
    Cabinet plain;
    plain.prepare(48000.0);
    CHECK(run(plain, in, false, true) == in);
    FallbackCab fallback;
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        fallback.prepare(rate);
        std::vector<float> response(static_cast<std::size_t>(rate / 4), 0.0f);
        response[0] = 1.0f;
        for (float& s : response)
            s = fallback.process(s);
        CHECK(std::fabs(guitarBandGain(response, rate) - 1.0) < 1e-2);
        CHECK(toDb(amplitudeAt(response, 12000.0, 0, rate) / amplitudeAt(response, 1000.0, 0, rate)) < -20.0);
    }
}

TEST_CASE(ir_handover_threads)
{
    // A worker publishes and collects as fast as it can while audio runs. Run
    // this under the thread and address sanitizers for its full value.
    AmpChain chain;
    chain.prepare(48000.0);
    std::atomic<bool> done{false};
    std::thread worker([&] {
        for (int i = 0; i < 400; ++i) {
            if (i % 10 == 9)
                chain.publishIr(nullptr);
            else
                chain.publishIr(prepareIr(decayingNoise(300, static_cast<unsigned>(i)), 48000.0, 48000.0));
            chain.params().setCabEnabled(i % 7 != 0);
            chain.collectRetiredIrs();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        done = true;
    });
    const auto in = guitar(0.3, 4800);
    std::vector<float> out(in.size());
    std::vector<float> right(in.size());
    bool good = true;
    while (!done) {
        for (std::size_t i = 0; i < in.size(); i += 64)
            chain.process(in.data() + i, out.data() + i, right.data() + i, 64);
        good = good && std::all_of(out.begin(), out.end(), isFinite);
    }
    worker.join();
    CHECK(good);
}
