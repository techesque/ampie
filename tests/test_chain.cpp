// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Whole-chain behaviour: silence, safety, block sizes, fades and level matching.
#include "dsp/amp_chain.hpp"
#include "dsp/denormals.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace ampie;
using namespace test;

namespace {

constexpr std::array kVoicings{Voicing::clean, Voicing::crunch, Voicing::lead};

bool safe(const std::vector<float>& x)
{
    return std::all_of(x.begin(), x.end(), [](float s) { return isFinite(s) && std::fabs(s) <= SafetyLimiter::kCeiling; });
}

struct Stereo {
    std::vector<float> left;
    std::vector<float> right;
    bool operator==(const Stereo&) const = default;
};

Stereo processStereo(AmpChain& chain, const std::vector<float>& in, std::size_t block = 64)
{
    Stereo out{std::vector<float>(in.size()), std::vector<float>(in.size())};
    for (std::size_t i = 0; i < in.size(); i += block)
        chain.process(in.data() + i, out.left.data() + i, out.right.data() + i, std::min(block, in.size() - i));
    return out;
}

/// The left side, for tests that do not depend on stereo. The right one still has to be
/// safe, and silent if the left one is.
std::vector<float> process(AmpChain& chain, const std::vector<float>& in, std::size_t block = 64)
{
    const Stereo out = processStereo(chain, in, block);
    CHECK(safe(out.right));
    CHECK((peak(out.left) == 0.0) == (peak(out.right) == 0.0));
    return out.left;
}

double largestStep(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double top = 0.0;
    for (std::size_t i = from + 1; i < to; ++i)
        top = std::max(top, std::fabs(static_cast<double>(x[i]) - x[i - 1]));
    return top;
}

constexpr std::array kSwitches{ParamId::compOn, ParamId::tremOn, ParamId::chorusOn, ParamId::springOn, ParamId::roomOn};

void switchEffects(AmpChain& chain, bool on)
{
    for (const ParamId id : kSwitches)
        chain.params().set(id, on ? 1.0f : 0.0f);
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
    for (const bool effects : {false, true}) {
        AmpChain chain;
        chain.prepare(48000.0);
        chain.params().set(ParamId::gate, -90.0f);
        chain.params().set(ParamId::gain, 10.0f);
        chain.params().setVoicing(Voicing::lead);
        switchEffects(chain, effects);
        process(chain, guitar(0.5, 48000));
        const auto tail = process(chain, std::vector<float>(9 * 48000, 0.0f));
        const std::size_t from = (effects ? 8 : 4) * 48000;
        CHECK_MSG(peak(tail, from) < 1e-6, std::to_string(peak(tail, from)));
        CHECK(!effects || rms(tail) > 1e-3);  // there was a tail
    }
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
        const auto check = [&](unsigned corner) {  // one bit per control: lowest or highest
            AmpChain chain;
            chain.prepare(48000.0);
            for (std::size_t p = 0; p < kParamCount; ++p)
                chain.params().set(kParams[p].id, (corner >> p) & 1u ? kParams[p].max : kParams[p].min);
            chain.params().setVoicing(voicing);
            chain.params().setCabEnabled(corner % 2 == 0);
            const auto out = process(chain, signal);
            CHECK_MSG(safe(out), "corner " + std::to_string(corner) + " peak " + std::to_string(peak(out)));
        };
        static_assert(kParamCount < 32);
        for (unsigned corner = 0; corner < (1u << kAmpParamCount); corner += 3)  // the effects are off
            check(corner);
        // With the effects there are too many combinations to try them all.
        std::mt19937 random(11);
        for (int i = 0; i < 60; ++i)
            check(static_cast<unsigned>(random()) & ((1u << kParamCount) - 1u));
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
    std::vector<float> right(64);
    for (int block = 0; block < 6000; ++block) {
        const auto& info = kParams[random() % kParamCount];
        chain.params().set(info.id, random() % 2 ? info.max : info.min);
        if (random() % 8 == 0)
            chain.params().setVoicing(kVoicings[random() % 3]);
        if (random() % 8 == 0)
            chain.params().setCabEnabled(random() % 2);
        if (random() % 16 == 0)
            chain.params().setBypass(random() % 2);
        if (random() % 16 == 0)
            chain.params().setMonoOutput(random() % 2);
        if (random() % 64 == 0)
            chain.publishIr(prepareIr(decayingNoise(1000, static_cast<unsigned>(block)), 48000.0, 48000.0));
        chain.process(in.data(), out.data(), right.data(), 64);
        CHECK(safe(out) && safe(right));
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
    // for a DSP bug: the result must be silence, then recovery. The effects are on,
    // so that a tail left in one of them would be heard.
    AmpChain chain;
    chain.prepare(48000.0);
    switchEffects(chain, true);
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
        const bool effects = voicing != Voicing::clean;  // on in some, and switched in all
        const auto renderWith = [&](auto nextBlock) {
            AmpChain chain;
            chain.prepare(48000.0);
            chain.params().setVoicing(voicing);
            chain.publishIr(prepareIr(decayingNoise(3000, 5), 48000.0, 48000.0));
            switchEffects(chain, effects);
            std::vector<float> out(in.size());
            std::vector<float> right(in.size());
            for (std::size_t i = 0; i < in.size();) {
                // Changes on sample 9600 must land identically as well.
                if (i == 9600) {
                    chain.params().set(ParamId::gain, 9.0f);
                    chain.params().set(ParamId::treble, 8.0f);
                    chain.params().setVoicing(Voicing::crunch);
                    chain.params().setCabEnabled(false);
                    chain.params().set(ParamId::tremMode, 1.0f);
                    chain.params().set(ParamId::roomSize, 9.0f);
                    switchEffects(chain, !effects);
                }
                const std::size_t limit = i < 9600 ? 9600 : in.size();
                const std::size_t n = std::min<std::size_t>(nextBlock(), limit - i);
                chain.process(in.data() + i, out.data() + i, right.data() + i, n);
                i += n;
            }
            out.insert(out.end(), right.begin(), right.end());  // both sides are compared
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
    switchEffects(a, true);
    switchEffects(b, true);
    const Stereo separate = processStereo(a, in);
    Stereo shared{in, std::vector<float>(in.size())};
    b.process(shared.left.data(), shared.left.data(), shared.right.data(), in.size());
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
    switchEffects(chain, true);  // these are bypassed as well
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
        std::vector<float> left(in.size());
        std::vector<float> right(in.size());
        chain.process(in.data(), left.data(), right.data(), 24000);
        change(chain);
        chain.process(in.data() + 24000, left.data() + 24000, right.data() + 24000, 24000);
        for (const auto* out : {&left, &right}) {
            const double before = largestStep(*out, 12000, 24000);
            const double after = largestStep(*out, 40000, 48000);
            const double during = largestStep(*out, 23999, 30000);
            CHECK_MSG(during < 1.5 * std::max(before, after) + 1e-4,
                      std::string(label) + ": " + std::to_string(during) + " against " +
                          std::to_string(std::max(before, after)));
        }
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
    for (const ParamId id : kSwitches)
        check(paramInfo(id).key.data(), [id](AmpChain& c) { c.params().set(id, 1.0f); });
    check("load IR", [](AmpChain& c) { c.publishIr(prepareIr({1.0f}, 48000.0, 48000.0)); });
}

TEST_CASE(effects_off_change_nothing)
{
    // The amplifier as it was before there were any effects, put together by hand.
    // With all of them switched off, not a single bit may differ, whatever their
    // other controls say.
    const auto in = guitar(0.4, 48000);
    for (const Voicing voicing : kVoicings) {
        const VoicingSpec& spec = voicingSpec(voicing);
        const AmpSettings defaults;
        OnePole dcBlocker;
        NoiseGate gate;
        Preamp preamp;
        ToneStack tone;
        PowerAmp power;
        Cabinet cabinet;
        SafetyLimiter limiter;
        dcBlocker.setFrequency(10.0, 48000.0);
        gate.prepare(48000.0);
        preamp.prepare(48000.0);
        tone.prepare(48000.0);
        power.prepare(48000.0);
        cabinet.prepare(48000.0);
        limiter.prepare(48000.0);

        gate.setThreshold(defaults[ParamId::gate]);
        tone.setTargets(defaults[ParamId::bass], defaults[ParamId::mid], defaults[ParamId::treble]);
        power.setPresence(defaults[ParamId::presence]);
        preamp.setVoicing(spec, defaults[ParamId::gain]);
        tone.setVoicing(spec);
        power.setVoicing(spec);
        auto expected = in;
        for (std::size_t i = 0; i < expected.size(); i += kTickSamples) {
            float* const part = expected.data() + i;
            const ScopedFlushDenormals flushDenormals;
            cabinet.tick(true, i == 0);
            for (std::size_t k = 0; k < kTickSamples; ++k)
                part[k] = static_cast<float>(dcBlocker.highpass(part[k]));
            gate.process(part, kTickSamples);
            preamp.process(part, kTickSamples);
            tone.process(part, kTickSamples);
            power.process(part, kTickSamples);
            cabinet.process(part, kTickSamples);
            for (std::size_t k = 0; k < kTickSamples; ++k)
                part[k] *= dbToGain(defaults[ParamId::master]);
            limiter.process(part, part, kTickSamples);
        }

        for (const bool moved : {false, true}) {
            AmpChain chain;
            chain.prepare(48000.0);
            chain.params().setVoicing(voicing);
            if (moved)
                for (const auto& info : kParams)
                    if (isEffectParam(info.id) && info.kind != ParamKind::onOff)
                        chain.params().set(info.id, info.max);
            CHECK_MSG((processStereo(chain, in) == Stereo{expected, expected}), voicingKey(voicing).data());
        }

        // And again after they have been in use.
        AmpChain used;
        used.prepare(48000.0);
        used.params().setVoicing(voicing);
        AmpChain unused;
        unused.prepare(48000.0);
        unused.params().setVoicing(voicing);
        switchEffects(used, true);
        CHECK(process(used, in) != process(unused, in));
        switchEffects(used, false);
        process(used, in);
        process(unused, in);
        // The limiter remembers louder passages for a while.
        process(used, std::vector<float>(96000, 0.0f));
        process(unused, std::vector<float>(96000, 0.0f));
        CHECK(processStereo(used, in) == processStereo(unused, in));
    }
}

TEST_CASE(effects_at_maximum)
{
    // Everything on and turned up, also into the longest reverbs, for every rate.
    for (const double rate : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0, 384000.0}) {
        for (const float mode : {0.0f, 1.0f}) {
            AmpChain chain;
            chain.prepare(rate);
            for (const auto& info : kParams)
                chain.params().set(info.id, info.max);
            chain.params().set(ParamId::compThreshold, -60.0f);
            chain.params().set(ParamId::tremMode, mode);
            chain.params().setVoicing(Voicing::lead);
            const auto out = process(chain, guitar(1.0, static_cast<std::size_t>(rate), rate), 256);
            CHECK_MSG(safe(out), std::to_string(rate) + ": peak " + std::to_string(peak(out)));
            CHECK_MSG(rms(out) > 0.01, std::to_string(rate));
        }
    }
}

TEST_CASE(effects_are_heard)
{
    // Each switch does something, and only its own effect.
    const auto in = guitar(0.3, 48000);
    const auto render = [&](auto change) {
        AmpChain chain;
        chain.prepare(48000.0);
        change(chain.params());
        return process(chain, in);
    };
    const auto off = render([](ParamBank&) {});
    std::vector<std::vector<float>> all{off};
    for (const ParamId id : kSwitches) {
        const auto on = render([id](ParamBank& params) { params.set(id, 1.0f); });
        for (const auto& other : all)
            CHECK_MSG(on != other, paramInfo(id).key.data());
        all.push_back(on);
        std::printf("  %-10s %+.1f dB\n", paramInfo(id).key.data(), toDb(rms(on) / rms(off)));
        CHECK(std::fabs(toDb(rms(on) / rms(off))) < 6.0);  // the defaults are not a shock
    }
    // Every other control of an effect changes the sound while the effect is on.
    for (const auto& info : kParams) {
        if (!isEffectParam(info.id) || info.kind == ParamKind::onOff)
            continue;
        const auto with = [&](float value) {
            return render([&](ParamBank& params) {
                for (const ParamId id : kSwitches)
                    if (id < info.id && info.id < static_cast<ParamId>(static_cast<std::size_t>(id) + 6))
                        params.set(id, 1.0f);
                params.set(info.id, value);
            });
        };
        CHECK_MSG(with(info.min) != with(info.max), info.key.data());
    }
}

TEST_CASE(stereo_output)
{
    const auto in = guitar(0.3, 96000);
    const auto render = [&](ParamId effect, bool mono) {
        AmpChain chain;
        chain.prepare(48000.0);
        chain.params().set(effect, 1.0f);
        chain.params().setMonoOutput(mono);
        return processStereo(chain, in);
    };
    for (const ParamId id : kSwitches) {
        const char* name = paramInfo(id).key.data();
        const Stereo out = render(id, false);
        // Only the chorus and the reverbs make the sides differ, and none favours one.
        CHECK_MSG((out.left != out.right) == isStereoEffect(id), name);
        const double balance = toDb(rms(out.left) / rms(out.right));
        std::printf("  %-10s left against right %+.2f dB\n", name, balance);
        CHECK_MSG(std::fabs(balance) < 1.0, name + std::string(": ") + std::to_string(balance));

        // For a mono output, both sides carry the average. The effect is still there.
        const Stereo mono = render(id, true);
        CHECK_MSG(mono.left == mono.right, name);
        double worst = 0.0;
        for (std::size_t i = 0; i < in.size(); ++i)
            worst = std::max(worst, std::fabs(0.5 * (static_cast<double>(out.left[i]) + out.right[i]) - mono.left[i]));
        CHECK_MSG(worst < 1e-6, name + std::string(": ") + std::to_string(worst));
    }

    // Switching between the two does not click.
    AmpChain chain;
    chain.prepare(48000.0);
    chain.params().setVoicing(Voicing::clean);
    chain.params().set(ParamId::roomOn, 1.0f);
    chain.params().set(ParamId::roomMix, 10.0f);
    const auto low = sine(110.0, 0.05, 48000);
    processStereo(chain, low);
    const Stereo before = processStereo(chain, low);
    chain.params().setMonoOutput(true);
    const Stereo after = processStereo(chain, low);
    CHECK(largestStep(after.right, 0, 4800) < 1.5 * largestStep(before.right, 0, 48000) + 1e-4);
}

TEST_CASE(compressor_position)
{
    // Before the preamp: turning down a loud note there makes it distort less. After
    // the distortion, it would only be quieter.
    const auto distortion = [](bool compress) {
        AmpChain chain;
        chain.prepare(48000.0);
        chain.params().set(ParamId::compOn, compress ? 1.0f : 0.0f);
        chain.params().set(ParamId::compThreshold, -60.0f);
        chain.params().set(ParamId::compRatio, 20.0f);
        chain.params().set(ParamId::compMakeup, 0.0f);
        const auto out = process(chain, sine(220.0, 0.3, 48000));
        double harmonics = 0.0;
        for (int h = 2; h < 20; ++h)
            harmonics += std::pow(amplitudeAt(out, 220.0 * h, 24000), 2);
        return std::sqrt(harmonics) / amplitudeAt(out, 220.0, 24000);
    };
    std::printf("  distortion %.3f, compressed %.3f\n", distortion(false), distortion(true));
    CHECK(distortion(true) < 0.3 * distortion(false));

    // After the gate: make-up gain does not open it.
    AmpChain chain;
    chain.prepare(48000.0);
    chain.params().set(ParamId::compOn, 1.0f);
    chain.params().set(ParamId::compMakeup, 24.0f);
    CHECK(peak(process(chain, sine(100.0, dbToGain(-75.0f), 48000))) == 0.0);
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
