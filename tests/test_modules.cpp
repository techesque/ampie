// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Individual processors: resampling filters, aliasing, tone, gate, limiter.
#include "dsp/common.hpp"
#include "dsp/halfband.hpp"
#include "dsp/limiter.hpp"
#include "dsp/noise_gate.hpp"
#include "dsp/power_amp.hpp"
#include "dsp/preamp.hpp"
#include "dsp/tone_stack.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <string>

using namespace ampie;
using namespace test;

namespace {

constexpr std::array kVoicings{Voicing::clean, Voicing::crunch, Voicing::lead};

/// Process in ticks, the way AmpChain does.
template <class Module>
std::vector<float> run(Module& module, std::vector<float> x)
{
    for (std::size_t i = 0; i < x.size(); i += kTickSamples) {
        if constexpr (requires { module.tick(); })
            module.tick();
        module.process(x.data() + i, std::min(kTickSamples, x.size() - i));
    }
    return x;
}

/// Energy that is neither DC nor a harmonic of the input, relative to the
/// total, in dB. The tone sits on a prime DFT bin, so components that folded
/// back from above Nyquist fall between the true harmonics.
double aliasingDb(const std::vector<float>& x, std::size_t n, std::size_t fundamentalBin)
{
    const std::size_t from = x.size() - n;
    double total = 0.0;
    double mean = 0.0;
    for (std::size_t i = from; i < x.size(); ++i) {
        total += static_cast<double>(x[i]) * x[i];
        mean += x[i];
    }
    double wanted = mean * mean / static_cast<double>(n);
    for (std::size_t bin = fundamentalBin; bin < n / 2; bin += fundamentalBin) {
        std::complex<double> sum = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            sum += static_cast<double>(x[from + i]) *
                   std::polar(1.0, -2.0 * std::numbers::pi * static_cast<double>(bin * i % n) / static_cast<double>(n));
        wanted += 2.0 * std::norm(sum) / static_cast<double>(n);
    }
    return 10.0 * std::log10(std::max(total - wanted, 1e-30) / total);
}

}  // namespace

TEST_CASE(halfband_filters)
{
    using std::numbers::pi;
    for (const double transition : {0.06, 0.25}) {
        const auto design = designHalfband(90.0, transition);
        const auto response = [&](double f) {  // f relative to the high rate
            const std::complex<double> z1 = std::polar(1.0, -2.0 * pi * f);
            const std::complex<double> z2 = z1 * z1;
            std::complex<double> a = 1.0, b = z1;
            for (std::size_t i = 0; i < design.count; ++i)
                (i % 2 ? b : a) *= (design.coefs[i] + z2) / (1.0 + design.coefs[i] * z2);
            return std::abs(0.5 * (a + b));
        };
        double ripple = 0.0;
        double leak = 0.0;
        for (double f = 0.0; f <= 0.25 - transition / 2; f += 0.0005)
            ripple = std::max(ripple, std::fabs(toDb(response(f))));
        for (double f = 0.25 + transition / 2; f <= 0.5; f += 0.0005)
            leak = std::max(leak, response(f));
        std::printf("  transition %.2f: %zu coefficients, ripple %.6f dB, stopband %.1f dB\n", transition, design.count,
                    ripple, toDb(leak));
        CHECK(ripple < 0.001);
        CHECK(toDb(leak) < -85.0);
    }

    // The running resampler must be transparent with nothing in between.
    Oversampler oversampler;
    oversampler.prepare(Oversampling::x4);
    for (const double hz : {100.0, 5000.0, 20000.0}) {
        oversampler.reset();
        auto x = sine(hz, 0.5, 9600);
        for (float& s : x)
            s = static_cast<float>(oversampler.process(s, [](double v) noexcept { return v; }));
        CHECK(std::fabs(toDb(amplitudeAt(x, hz, 4800) / 0.5)) < 0.02);
    }
}

TEST_CASE(aliasing)
{
    constexpr std::size_t n = 16384;
    constexpr std::size_t bin = 1709;  // prime; 5007 Hz at 48 kHz
    const auto in = sine(48000.0 * bin / n, 0.3, 2 * n);

    for (const Voicing voicing : kVoicings) {
        std::array<double, 2> preampDb{};
        std::array<double, 2> powerDb{};
        for (std::size_t i = 0; i < 2; ++i) {
            const auto mode = i == 0 ? Oversampling::none : Oversampling::x4;
            Preamp preamp;
            preamp.prepare(48000.0, mode);
            preamp.setVoicing(voicingSpec(voicing), 7.0f);
            preampDb[i] = aliasingDb(run(preamp, in), n, bin);

            PowerAmp power;
            power.prepare(48000.0, mode);
            power.setVoicing(voicingSpec(voicing));
            auto driven = in;
            for (float& s : driven)
                s *= 5.0f;
            powerDb[i] = aliasingDb(run(power, driven), n, bin);
        }
        std::printf("  %-6s preamp %.1f -> %.1f dB, power amp %.1f -> %.1f dB\n", voicingKey(voicing).data(),
                    preampDb[0], preampDb[1], powerDb[0], powerDb[1]);
        CHECK(preampDb[1] < preampDb[0] - 12.0);
        CHECK(powerDb[1] < powerDb[0] - 12.0);
    }
}

TEST_CASE(tone_controls)
{
    const auto gainDb = [](const VoicingSpec& spec, float bass, float mid, float treble, double hz) {
        ToneStack tone;
        tone.prepare(48000.0);
        tone.setTargets(bass, mid, treble);
        tone.setVoicing(spec);
        return toDb(amplitudeAt(run(tone, sine(hz, 0.1, 24000)), hz, 12000) / 0.1);
    };

    for (const Voicing voicing : kVoicings) {
        const auto& spec = voicingSpec(voicing);
        const double low = 45.0, middle = spec.midHz, high = 9000.0;
        for (const double hz : {low, middle, high})
            CHECK(std::fabs(gainDb(spec, 5, 5, 5, hz)) < 0.05);  // flat at 5

        // Range of each knob at each frequency: large in its own band, small in
        // the others.
        const auto range = [&](int knob, double hz) {
            const auto at = [&](float v) {
                return gainDb(spec, knob == 0 ? v : 5.0f, knob == 1 ? v : 5.0f, knob == 2 ? v : 5.0f, hz);
            };
            return at(10.0f) - at(0.0f);
        };
        CHECK(range(0, low) > 18.0);
        CHECK(range(0, high) < 0.5);
        CHECK(range(0, middle) < 0.4 * range(0, low));
        CHECK(range(1, middle) > 20.0);
        CHECK(range(1, low) < 0.4 * range(1, middle));
        CHECK(range(1, high) < 0.4 * range(1, middle));
        CHECK(range(2, high) > 18.0);
        CHECK(range(2, low) < 0.5);
        CHECK(range(2, middle) < 0.4 * range(2, high));
    }
}

TEST_CASE(presence_control)
{
    const auto gainDb = [](float presence, double hz) {
        PowerAmp power;
        power.prepare(48000.0);
        power.setPresence(presence);
        power.setVoicing(voicingSpec(Voicing::clean));
        return toDb(amplitudeAt(run(power, sine(hz, 0.001, 24000)), hz, 12000) / 0.001);
    };
    CHECK(gainDb(10, 10000.0) - gainDb(0, 10000.0) > 8.0);
    CHECK(std::fabs(gainDb(10, 200.0) - gainDb(0, 200.0)) < 0.5);
}

TEST_CASE(noise_gate)
{
    const auto prepared = [](float threshold) {
        NoiseGate gate;
        gate.prepare(48000.0);
        gate.setThreshold(threshold);
        return gate;
    };

    // Opens above the threshold, stays shut below it, off at the minimum.
    auto gate = prepared(-40.0f);
    CHECK(std::fabs(toDb(amplitudeAt(run(gate, sine(220.0, 0.1, 24000)), 220.0, 12000) / 0.1)) < 0.05);
    gate = prepared(-40.0f);
    CHECK(peak(run(gate, sine(220.0, dbToGain(-43.0f), 24000))) == 0.0);
    gate = prepared(-90.0f);
    CHECK(peak(run(gate, sine(220.0, 1e-5, 24000)), 12000) > 0.9e-5);

    // Hysteresis: once open it holds for a signal just under the threshold, and
    // closes completely below the lower level.
    gate = prepared(-40.0f);
    run(gate, sine(82.4, 0.1, 24000));
    const auto held = run(gate, sine(82.4, dbToGain(-43.0f), 48000));
    CHECK(peak(held, 40000) > 0.95 * dbToGain(-43.0f));
    CHECK(peak(run(gate, sine(82.4, dbToGain(-50.0f), 96000)), 60000) == 0.0);

    // No chatter: a low note decaying through the threshold closes it once.
    gate = prepared(-40.0f);
    const auto openings = [&](const std::vector<float>& input) {
        const auto out = run(gate, input);
        int count = 0;
        bool open = false;
        for (std::size_t i = 0; i < out.size(); i += 480) {
            double inPeak = 0.0, outPeak = 0.0;
            for (std::size_t k = i; k < i + 480; ++k) {
                inPeak = std::max(inPeak, std::fabs(static_cast<double>(input[k])));
                outPeak = std::max(outPeak, std::fabs(static_cast<double>(out[k])));
            }
            const bool now = outPeak > 0.5 * inPeak;
            count += now && !open;
            open = now;
        }
        return count;
    };
    auto note = sine(82.4, 0.3, 4 * 48000);
    const auto hiss = noise(0.001, note.size(), 9);
    for (std::size_t i = 0; i < note.size(); ++i)
        note[i] = note[i] * std::exp(-static_cast<float>(i) / 30000.0f) + hiss[i];
    CHECK(openings(note) == 1);
}

TEST_CASE(limiter)
{
    struct Mono : SafetyLimiter {  // for run()
        void process(float* buffer, std::size_t n) noexcept { SafetyLimiter::process(buffer, buffer, n); }
    };
    Mono limiter;
    limiter.prepare(48000.0);
    CHECK(std::fabs(toDb(SafetyLimiter::kCeiling) + 1.0) < 1e-4);

    const auto quiet = sine(100.0, 0.8, 4800);
    CHECK(run(limiter, quiet) == quiet);  // untouched below the ceiling

    limiter.reset();
    auto spikes = noise(0.5, 48000);
    for (std::size_t i = 500; i < spikes.size(); i += 1777)
        spikes[i] = i % 2 ? 1e6f : -30.0f;
    CHECK(peak(run(limiter, spikes)) <= SafetyLimiter::kCeiling);

    // Both sides are turned down together, whichever is louder, so that the balance stays.
    for (const bool louderLeft : {true, false}) {
        SafetyLimiter both;
        both.prepare(48000.0);
        auto loud = sine(100.0, 2.0, 4800);
        auto soft = sine(100.0, 0.5, 4800);
        both.process((louderLeft ? loud : soft).data(), (louderLeft ? soft : loud).data(), loud.size());
        CHECK(peak(loud) <= SafetyLimiter::kCeiling);
        CHECK(std::fabs(peak(loud, 2400) / peak(soft, 2400) - 4.0) < 1e-3);
    }
}
