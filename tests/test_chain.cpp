// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Whole-chain behaviour: silence, safety, block sizes, fades and level matching.
#include "dsp/amp_chain.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <random>
#include <string>

using namespace ampie;
using namespace test;

namespace {

constexpr std::array kVoicings{Voicing::clean, Voicing::crunch, Voicing::lead};

std::vector<float> process(AmpChain& chain, const std::vector<float>& in, std::size_t block = 64)
{
    std::vector<float> out(in.size());
    for (std::size_t i = 0; i < in.size(); i += block)
        chain.process(in.data() + i, out.data() + i, std::min(block, in.size() - i));
    return out;
}

bool safe(const std::vector<float>& x)
{
    return std::all_of(x.begin(), x.end(), [](float s) { return isFinite(s) && std::fabs(s) <= SafetyLimiter::kCeiling; });
}

double largestStep(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double top = 0.0;
    for (std::size_t i = from + 1; i < to; ++i)
        top = std::max(top, std::fabs(static_cast<double>(x[i]) - x[i - 1]));
    return top;
}

std::vector<float> decayingNoise(std::size_t n, unsigned seed)
{
    auto x = noise(1.0, n, seed);
    for (std::size_t i = 0; i < n; ++i)
        x[i] *= std::exp(-static_cast<float>(i) / 200.0f);
    return x;
}

}  // namespace

TEST_CASE(silence)
{
    for (const Voicing voicing : kVoicings) {
        for (const bool cab : {true, false}) {
            for (const bool ir : {true, false}) {
                AmpChain chain;
                chain.prepare(48000.0);
                AmpSettings settings;
                settings.values.fill(10.0f);  // everything up; clamped per parameter
                settings[ParamId::gate] = -90.0f;  // gate off, so it cannot hide noise
                settings.voicing = voicing;
                settings.cabEnabled = cab;
                chain.params().apply(settings);
                if (ir)
                    chain.publishIr(prepareIr(decayingNoise(3000, 5), 48000.0, 48000.0));
                CHECK(peak(process(chain, std::vector<float>(48000, 0.0f))) == 0.0);
            }
        }
    }

    // Before prepare() the output is silence too, not stale memory.
    AmpChain unprepared;
    CHECK(peak(process(unprepared, noise(1.0, 256))) == 0.0);
}

TEST_CASE(decays_to_silence)
{
    AmpChain chain;
    chain.prepare(48000.0);
    chain.params().set(ParamId::gate, -90.0f);
    chain.params().set(ParamId::gain, 10.0f);
    chain.params().setVoicing(Voicing::lead);
    process(chain, guitar(0.5, 48000));
    const auto tail = process(chain, std::vector<float>(5 * 48000, 0.0f));
    CHECK_MSG(peak(tail, 4 * 48000) < 1e-6, std::to_string(peak(tail, 4 * 48000)));
}

static void checkExtremeSettings(Voicing voicing)
{
    constexpr std::size_t n = 12000;
    std::vector<std::vector<float>> signals;
    signals.push_back(noise(1.0, n));
    signals.push_back(sine(41.0, 1.0, n));
    signals.push_back(sine(11000.0, 1.0, n));
    signals.emplace_back(n, 1.0f);  // DC
    auto square = sine(110.0, 1.0, n);
    for (float& s : square)
        s = s >= 0.0f ? 1.0f : -1.0f;
    signals.push_back(square);
    auto huge = noise(1.0, n, 2);
    for (float& s : huge)
        s *= 1e37f;
    signals.push_back(huge);

    for (const auto& signal : signals) {
        for (unsigned corner = 0; corner < (1u << kParamCount); corner += 3) {  // min/max combinations
            AmpChain chain;
            chain.prepare(48000.0);
            for (std::size_t p = 0; p < kParamCount; ++p)
                chain.params().set(kParams[p].id, (corner >> p) & 1u ? kParams[p].max : kParams[p].min);
            chain.params().setVoicing(voicing);
            chain.params().setCabEnabled(corner % 2 == 0);
            const auto out = process(chain, signal);
            CHECK_MSG(safe(out), "corner " + std::to_string(corner) + " peak " + std::to_string(peak(out)));
        }
    }
}

// One case per voicing, so that they run in parallel.
TEST_CASE(extreme_settings_clean) { checkExtremeSettings(Voicing::clean); }
TEST_CASE(extreme_settings_crunch) { checkExtremeSettings(Voicing::crunch); }
TEST_CASE(extreme_settings_lead) { checkExtremeSettings(Voicing::lead); }

TEST_CASE(extreme_automation)
{
    // Random jumps of every control, IR swaps included.
    AmpChain chain;
    chain.prepare(48000.0);
    std::mt19937 random(7);
    const auto in = noise(1.0, 64);
    std::vector<float> out(64);
    for (int block = 0; block < 6000; ++block) {
        const auto& info = kParams[random() % kParamCount];
        chain.params().set(info.id, random() % 2 ? info.max : info.min);
        if (random() % 8 == 0)
            chain.params().setVoicing(kVoicings[random() % 3]);
        if (random() % 8 == 0)
            chain.params().setCabEnabled(random() % 2);
        if (random() % 16 == 0)
            chain.params().setBypass(random() % 2);
        if (random() % 64 == 0)
            chain.publishIr(prepareIr(decayingNoise(1000, static_cast<unsigned>(block)), 48000.0, 48000.0));
        chain.process(in.data(), out.data(), 64);
        CHECK(safe(out));
    }
}

TEST_CASE(invalid_input)
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    constexpr float inf = std::numeric_limits<float>::infinity();

    for (const bool bypass : {false, true}) {
        AmpChain chain;
        chain.prepare(48000.0);
        chain.params().setBypass(bypass);
        auto in = guitar(0.3, 48000);
        for (std::size_t i = 100; i < 20000; i += 97)
            in[i] = i % 3 == 0 ? nan : (i % 3 == 1 ? inf : -inf);
        const auto out = process(chain, in);
        CHECK(safe(out));
        CHECK(rms(out, 24000) > 1e-3);  // and it still passes audio afterwards
    }

    // Input that is nothing but NaN counts as silence.
    AmpChain chain;
    chain.prepare(48000.0);
    CHECK(peak(process(chain, std::vector<float>(4800, nan))) == 0.0);
}

TEST_CASE(internal_fault)
{
    // A corrupt IR, built by hand because prepareIr() would reject it, stands in
    // for a DSP bug: the result must be silence, then recovery.
    AmpChain chain;
    chain.prepare(48000.0);
    const auto in = guitar(0.3, 48000);
    process(chain, in);

    auto corrupt = std::make_unique<CabIr>();
    corrupt->sampleRate = 48000.0;
    corrupt->reversedTaps.assign(64, std::numeric_limits<float>::quiet_NaN());
    chain.publishIr(std::move(corrupt));
    CHECK(peak(process(chain, in)) == 0.0);

    chain.publishIr(nullptr);
    const auto out = process(chain, in);
    CHECK(safe(out));
    CHECK(rms(out, 24000) > 1e-3);
}

TEST_CASE(block_sizes)
{
    const auto in = guitar(0.4, 24000);
    for (const Voicing voicing : kVoicings) {
        const auto renderWith = [&](auto nextBlock) {
            AmpChain chain;
            chain.prepare(48000.0);
            chain.params().setVoicing(voicing);
            chain.publishIr(prepareIr(decayingNoise(3000, 5), 48000.0, 48000.0));
            std::vector<float> out(in.size());
            for (std::size_t i = 0; i < in.size();) {
                // Changes on sample 9600 must land identically as well.
                if (i == 9600) {
                    chain.params().set(ParamId::gain, 9.0f);
                    chain.params().set(ParamId::treble, 8.0f);
                    chain.params().setVoicing(Voicing::crunch);
                    chain.params().setCabEnabled(false);
                }
                const std::size_t limit = i < 9600 ? 9600 : in.size();
                const std::size_t n = std::min<std::size_t>(nextBlock(), limit - i);
                chain.process(in.data() + i, out.data() + i, n);
                i += n;
            }
            return out;
        };

        const auto reference = renderWith([] { return std::size_t{64}; });
        CHECK(rms(reference) > 1e-3);
        const auto compare = [&](const std::vector<float>& out, const std::string& label) {
            double worst = 0.0;
            for (std::size_t i = 0; i < out.size(); ++i)
                worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - reference[i]));
            CHECK_MSG(worst < 1e-6, label + ": difference " + std::to_string(worst));
        };
        for (const std::size_t block : {1, 7, 16, 37, 128, 256, 512, 1024, 9600})
            compare(renderWith([block] { return block; }), "block " + std::to_string(block));
        std::mt19937 random(3);
        compare(renderWith([&] { return std::size_t{1} + random() % 700; }), "random blocks");
    }
}

TEST_CASE(in_place_processing)
{
    const auto in = guitar(0.4, 9600);
    AmpChain a, b;
    a.prepare(48000.0);
    b.prepare(48000.0);
    const auto separate = process(a, in);
    auto shared = in;
    b.process(shared.data(), shared.data(), shared.size());
    CHECK(separate == shared);
}

TEST_CASE(sample_rates)
{
    AmpChain chain;  // one instance, reconfigured repeatedly as a server might
    for (const double rate : {48000.0, 44100.0, 96000.0, 192000.0, 8000.0, 384000.0, 48000.0}) {
        chain.prepare(rate);
        chain.publishIr(prepareIr(decayingNoise(3000, 5), 48000.0, rate));
        const auto n = static_cast<std::size_t>(rate / 2);
        const auto out = process(chain, guitar(0.3, n, rate), 256);
        CHECK(safe(out));
        CHECK_MSG(rms(out) > 1e-3, std::to_string(rate));
    }
    // A buffer-size change re-prepares at the same rate and keeps the IR. A new
    // rate drops it, and one prepared for the wrong rate is ignored rather than
    // played off-pitch.
    const auto in = guitar(0.3, 9600);
    const auto fresh = [&](bool ir) {
        AmpChain other;
        other.prepare(48000.0);
        if (ir)
            other.publishIr(prepareIr(decayingNoise(3000, 5), 48000.0, 48000.0));
        return process(other, in);
    };
    const auto withIr = fresh(true);
    const auto withoutIr = fresh(false);
    CHECK(withIr != withoutIr);
    chain.prepare(48000.0);
    CHECK(process(chain, in) == withIr);
    chain.prepare(44100.0);
    chain.prepare(48000.0);
    CHECK(process(chain, in) == withoutIr);
    chain.prepare(48000.0);
    chain.publishIr(prepareIr(decayingNoise(3000, 5), 48000.0, 44100.0));
    CHECK(process(chain, in) == withoutIr);

    CHECK_THROWS(chain.prepare(0.0), std::invalid_argument);
    CHECK_THROWS(chain.prepare(std::nan("")), std::invalid_argument);
    CHECK_THROWS(chain.prepare(1e6), std::invalid_argument);
}

TEST_CASE(mute_and_bypass)
{
    AmpChain chain;
    chain.prepare(48000.0);
    chain.params().setMuted(true);
    const auto in = guitar(0.3, 9600);
    CHECK(peak(process(chain, in)) == 0.0);

    chain.params().setMuted(false);
    chain.params().setBypass(true);
    process(chain, in);
    const auto out = process(chain, in);
    double worst = 0.0;
    for (std::size_t i = 0; i < in.size(); ++i)
        worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - in[i]));
    CHECK(worst == 0.0);  // bypass is the dry input, sample for sample

    chain.params().setMuted(true);
    process(chain, in);
    CHECK(peak(process(chain, in)) == 0.0);
}

TEST_CASE(smooth_changes)
{
    // Changing a control must not add steps much larger than those the signal
    // has already. A low sine makes any click stand out.
    const auto in = sine(110.0, 0.05, 48000);
    const auto check = [&](const char* label, auto change) {
        AmpChain chain;
        chain.prepare(48000.0);
        chain.params().setVoicing(Voicing::clean);
        std::vector<float> out(in.size());
        chain.process(in.data(), out.data(), 24000);
        change(chain);
        chain.process(in.data() + 24000, out.data() + 24000, 24000);
        const double before = largestStep(out, 12000, 24000);
        const double after = largestStep(out, 40000, 48000);
        const double during = largestStep(out, 23999, 30000);
        CHECK_MSG(during < 1.5 * std::max(before, after) + 1e-4,
                  std::string(label) + ": " + std::to_string(during) + " against " +
                      std::to_string(std::max(before, after)));
    };
    check("input", [](AmpChain& c) { c.params().set(ParamId::input, 12.0f); });
    check("gain", [](AmpChain& c) { c.params().set(ParamId::gain, 0.0f); });
    check("bass", [](AmpChain& c) { c.params().set(ParamId::bass, 10.0f); });
    check("treble", [](AmpChain& c) { c.params().set(ParamId::treble, 0.0f); });
    check("presence", [](AmpChain& c) { c.params().set(ParamId::presence, 10.0f); });
    check("master", [](AmpChain& c) { c.params().set(ParamId::master, -60.0f); });
    check("mute", [](AmpChain& c) { c.params().setMuted(true); });
    check("bypass", [](AmpChain& c) { c.params().setBypass(true); });
    check("cab off", [](AmpChain& c) { c.params().setCabEnabled(false); });
    check("voicing", [](AmpChain& c) { c.params().setVoicing(Voicing::crunch); });
    check("load IR", [](AmpChain& c) { c.publishIr(prepareIr({1.0f}, 48000.0, 48000.0)); });
}

TEST_CASE(voicings_differ)
{
    // Harmonic distortion of the same note must rise from Clean to Lead, and the
    // small-signal responses must differ in shape and not only in level.
    std::array<double, 3> distortion{};
    std::array<double, 3> bassAgainstMid{};
    for (std::size_t v = 0; v < 3; ++v) {
        const auto respond = [&](double hz, double amplitude) {
            AmpChain chain;
            chain.prepare(48000.0);
            chain.params().setVoicing(kVoicings[v]);
            chain.params().set(ParamId::gate, -90.0f);
            return process(chain, sine(hz, amplitude, 48000));
        };
        const auto out = respond(220.0, 0.1);
        const double fundamental = amplitudeAt(out, 220.0, 24000);
        double harmonics = 0.0;
        for (int h = 2; h < 20; ++h)
            harmonics += std::pow(amplitudeAt(out, 220.0 * h, 24000), 2);
        distortion[v] = std::sqrt(harmonics) / fundamental;
        bassAgainstMid[v] = toDb(amplitudeAt(respond(80.0, 1e-4), 80.0, 24000) /
                                 amplitudeAt(respond(1000.0, 1e-4), 1000.0, 24000));
    }
    std::printf("  distortion %.3f %.3f %.3f, 80 Hz against 1 kHz %.1f %.1f %.1f dB\n", distortion[0], distortion[1],
                distortion[2], bassAgainstMid[0], bassAgainstMid[1], bassAgainstMid[2]);
    CHECK(distortion[0] * 2.0 < distortion[1]);
    CHECK(distortion[1] * 1.3 < distortion[2]);
    CHECK(bassAgainstMid[0] > bassAgainstMid[1] + 3.0);
    CHECK(bassAgainstMid[1] > bassAgainstMid[2] + 3.0);
}

TEST_CASE(usable_default_level)
{
    // Default settings and a typical input should be loud enough to use, yet
    // leave the safety limiter alone.
    for (const Voicing voicing : kVoicings) {
        AmpChain chain;
        chain.prepare(48000.0);
        chain.params().setVoicing(voicing);
        const auto out = process(chain, guitar(0.25, 96000));
        std::printf("  %s: %.1f dBFS RMS, %.1f dBFS peak\n", voicingKey(voicing).data(), toDb(rms(out)), toDb(peak(out)));
        CHECK(toDb(rms(out)) > -32.0);
        CHECK(peak(out) < 0.8 * SafetyLimiter::kCeiling);
    }
}
