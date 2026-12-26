// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The effects, each on its own. test_chain.cpp covers them as part
// of the amplifier.
#include "dsp/chorus.hpp"
#include "dsp/common.hpp"
#include "dsp/compressor.hpp"
#include "dsp/delay_line.hpp"
#include "dsp/denormals.hpp"
#include "dsp/room_reverb.hpp"
#include "dsp/spring_reverb.hpp"
#include "dsp/tremolo_vibrato.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace ampie;
using namespace test;

namespace {

/// One side of a stereo effect, so that it can be tested like a mono one.
template <class Effect, bool kRight>
class OneSide : public Effect {
public:
    void process(float* buffer, std::size_t n) noexcept
    {
        float other[kTickSamples];
        std::copy_n(buffer, n, other);
        if constexpr (kRight)
            Effect::process(other, buffer, n);
        else
            Effect::process(buffer, other, n);
    }
};
template <class Effect>
using Left = OneSide<Effect, false>;
template <class Effect>
using Right = OneSide<Effect, true>;

/// Runs an effect the way AmpChain does: the controls are set on every tick, and the
/// blocks may end anywhere in between. `nextBlock` returns the size of each block.
template <class Effect, class NextBlock>
std::vector<float> runBlocks(Effect& effect, const typename Effect::Controls& controls, std::vector<float> x,
                             NextBlock nextBlock, bool atOnce = true)
{
    const ScopedFlushDenormals flushDenormals;
    for (std::size_t i = 0; i < x.size();) {
        std::size_t left = std::min<std::size_t>(nextBlock(), x.size() - i);
        while (left > 0) {
            if (i % kTickSamples == 0)
                effect.setControls(controls, atOnce && i == 0);
            const std::size_t n = std::min(left, kTickSamples - i % kTickSamples);
            effect.process(x.data() + i, n);
            i += n;
            left -= n;
        }
    }
    return x;
}

template <class Effect>
std::vector<float> run(Effect& effect, const typename Effect::Controls& controls, std::vector<float> x,
                       bool atOnce = true)
{
    return runBlocks(effect, controls, std::move(x), [] { return kTickSamples; }, atOnce);
}

/// Continues with a running effect, as if the user had moved a control.
template <class Effect>
std::vector<float> goOn(Effect& effect, const typename Effect::Controls& controls, std::vector<float> x)
{
    return run(effect, controls, std::move(x), false);
}

template <class Effect>
std::vector<float> fresh(const typename Effect::Controls& controls, std::vector<float> x, double rate = 48000.0)
{
    Effect effect;
    effect.prepare(rate);
    return run(effect, controls, std::move(x));
}

/// Calls `test` with a name, a value that carries the type, and several settings: the
/// usual ones first, then the extremes that the controls allow.
template <class Test>
void forEachEffect(Test test)
{
    using C = Compressor::Controls;
    test("compressor", Compressor{},
         std::vector<C>{{true}, {true, -60.0f, 20.0f, 0.5f, 10.0f, 24.0f}, {true, -60.0f, 20.0f, 100.0f, 1000.0f, 24.0f},
                        {true, 0.0f, 1.0f, 0.5f, 10.0f, 0.0f}});
    using T = TremoloVibrato::Controls;
    test("tremolo", TremoloVibrato{}, std::vector<T>{{true}, {true, false, 12.0f, 1.0f}, {true, false, 0.5f, 0.0f}});
    test("vibrato", TremoloVibrato{},
         std::vector<T>{{true, true}, {true, true, 12.0f, 1.0f}, {true, true, 0.5f, 1.0f}, {true, true, 0.5f, 0.0f}});
    using H = Chorus::Controls;
    const std::vector<H> chorusSettings{{true}, {true, 5.0f, 1.0f, 1.0f}, {true, 0.1f, 1.0f, 1.0f}, {true, 0.1f, 0.0f, 0.0f}};
    test("chorus, left", Left<Chorus>{}, chorusSettings);
    test("chorus, right", Right<Chorus>{}, chorusSettings);
    using S = SpringReverb::Controls;
    const std::vector<S> springReverbSettings{{true}, {true, 1.0f, 5.0f, 1.0f}, {true, 1.0f, 5.0f, 0.0f}, {true, 1.0f, 0.5f, 1.0f}};
    test("spring reverb, left", Left<SpringReverb>{}, springReverbSettings);
    test("spring reverb, right", Right<SpringReverb>{}, springReverbSettings);
    using R = RoomReverb::Controls;
    const std::vector<R> roomReverbSettings{{true}, {true, 1.0f, 0.0f, 8.0f, 0.0f}, {true, 1.0f, 1.0f, 8.0f, 0.0f},
                                            {true, 1.0f, 0.0f, 0.2f, 1.0f}};
    test("room reverb, left", Left<RoomReverb>{}, roomReverbSettings);
    test("room reverb, right", Right<RoomReverb>{}, roomReverbSettings);
}

bool allFinite(const std::vector<float>& x) { return std::all_of(x.begin(), x.end(), isFinite); }

double largestStep(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double top = 0.0;
    for (std::size_t i = from + 1; i < to; ++i)
        top = std::max(top, std::fabs(static_cast<double>(x[i]) - x[i - 1]));
    return top;
}

/// The step that a click-free 110 Hz sine makes at most, if it is as loud as `x` gets.
/// An effect may well make a note louder, and that is not a click.
double stepOfNote(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    const std::vector<float> part(x.begin() + static_cast<std::ptrdiff_t>(from), x.begin() + static_cast<std::ptrdiff_t>(to));
    return peak(part) * 2.0 * std::numbers::pi * 110.0 / 48000.0;
}

double largestDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        worst = std::max(worst, std::fabs(static_cast<double>(a[i]) - b[i]));
    return worst;
}

std::vector<float> impulse(std::size_t n)
{
    std::vector<float> x(n, 0.0f);
    x[0] = 0.5f;
    return x;
}

/// Reverberation time: how long an impulse response takes to fall by 60 dB, from the
/// slope between -5 and -35 dB of the energy that is still to come.
double decaySeconds(const std::vector<float>& response, double rate = 48000.0)
{
    std::vector<double> left(response.size() + 1, 0.0);
    for (std::size_t i = response.size(); i-- > 0;)
        left[i] = left[i + 1] + static_cast<double>(response[i]) * response[i];
    const auto reaches = [&](double db) {
        const double level = left[0] * std::pow(10.0, db / 10.0);
        return std::find_if(left.begin(), left.end(), [&](double e) { return e < level; }) - left.begin();
    };
    return 2.0 * static_cast<double>(reaches(-35.0) - reaches(-5.0)) / rate;
}

/// How the phase of a tone moves, in radians, one value every 5 ms.
std::vector<float> phaseOf(const std::vector<float>& x, double hz, std::size_t from)
{
    constexpr std::size_t kStep = 240;
    std::vector<float> phases;
    double previous = 0.0;
    for (std::size_t i = from; i + kStep <= x.size(); i += kStep) {
        std::complex<double> sum = 0.0;
        for (std::size_t k = i; k < i + kStep; ++k)
            sum += static_cast<double>(x[k]) *
                   std::polar(1.0, -2.0 * std::numbers::pi * std::fmod(hz * static_cast<double>(k) / 48000.0, 1.0));
        double phase = std::arg(sum);
        phase += 2.0 * std::numbers::pi * std::round((previous - phase) / (2.0 * std::numbers::pi));
        phases.push_back(static_cast<float>(phase));
        previous = phase;
    }
    return phases;
}

}  // namespace

TEST_CASE(delay_line)
{
    DelayLine line;
    line.prepare(100.0);
    CHECK(line.read(0) == 0.0f && line.readLinear(50.5) == 0.0f && line.readCubic(100.0) == 0.0f);
    for (int i = 0; i < 1000; ++i)  // around the end several times
        line.write(static_cast<float>(i));
    CHECK(line.read(0) == 999.0f && line.read(100) == 899.0f);
    // Both kinds of interpolation are exact on a straight line.
    CHECK(std::fabs(line.readLinear(40.25) - 958.75f) < 1e-3f);
    CHECK(std::fabs(line.readCubic(40.25) - 958.75f) < 1e-3f);
    CHECK(line.readCubic(7.0) == 992.0f && line.readLinear(100.0) == 899.0f);

    line.reset();  // nothing old comes back
    line.write(5.0f);
    CHECK(line.read(0) == 5.0f && line.read(1) == 0.0f && line.read(100) == 0.0f);
}

TEST_CASE(effects_silence)
{
    forEachEffect([](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        for (const auto& controls : settings)
            CHECK_MSG(peak(fresh<Effect>(controls, std::vector<float>(24000, 0.0f))) == 0.0, name);
    });
}

TEST_CASE(effects_switched_off)
{
    // Not a single bit changes.
    const auto in = guitar(0.5, 9600);
    forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        for (auto controls : settings) {
            controls.on = false;
            CHECK_MSG(fresh<Effect>(controls, in) == in, name);
        }
    });
}

TEST_CASE(effects_extreme_settings)
{
    // Every supported kind of rate, with input up to the largest numbers there are.
    for (const double rate : {8000.0, 44100.0, 48000.0, 96000.0, 192000.0, 384000.0}) {
        const auto n = static_cast<std::size_t>(rate / 5.0);
        auto huge = noise(1.0, n, 2);
        for (float& s : huge)
            s *= 3e38f;
        auto square = sine(110.0, 1.0, n, rate);
        for (float& s : square)
            s = s >= 0.0f ? 1.0f : -1.0f;
        const std::vector<std::vector<float>> signals{noise(1.0, n), square, std::vector<float>(n, 1.0f), huge};
        forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
            using Effect = decltype(prototype);
            for (std::size_t s = 0; s < settings.size(); ++s) {
                for (std::size_t k = 0; k < signals.size(); ++k) {
                    const auto out = fresh<Effect>(settings[s], signals[k], rate);
                    const std::string label = name + ", settings " + std::to_string(s) + ", signal " +
                                              std::to_string(k) + ", " + std::to_string(rate) + " Hz";
                    CHECK_MSG(allFinite(out), label);
                    // Make-up gain is 24 dB, and nothing else should come close to that.
                    if (k < 3)
                        CHECK_MSG(peak(out) < 20.0, label + ": " + std::to_string(peak(out)));
                }
            }
        });
    }
}

TEST_CASE(effects_stay_stable)
{
    // The longest decays with a steady tone, which is what makes a feedback loop
    // build up if anything does. The level has to settle.
    forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        for (const double hz : {200.0, 1000.0}) {
            const auto in = sine(hz, 0.9, 10 * 48000);
            for (std::size_t s = 1; s < 3; ++s) {
                const auto out = fresh<Effect>(settings[s], in);
                const std::vector<float> before(out.begin() + 7 * 48000, out.begin() + 8 * 48000);
                const std::vector<float> after(out.begin() + 9 * 48000, out.end());
                CHECK_MSG(allFinite(out) && peak(after) < 1.5 * peak(before) + 0.01,
                          name + ": " + std::to_string(peak(before)) + " to " + std::to_string(peak(after)));
            }
        }
    });
}

TEST_CASE(effects_block_sizes)
{
    const auto in = guitar(0.4, 24000);
    forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        const auto render = [&](auto nextBlock) {
            Effect effect;
            effect.prepare(48000.0);
            return runBlocks(effect, settings[0], in, nextBlock);
        };
        const auto reference = render([] { return std::size_t{64}; });
        for (const std::size_t block : {1, 7, 37, 512}) {
            const double worst = largestDifference(render([=] { return block; }), reference);
            CHECK_MSG(worst < 1e-6, name + ", block " + std::to_string(block) + ": " + std::to_string(worst));
        }
        std::mt19937 random(3);
        CHECK_MSG(largestDifference(render([&] { return std::size_t{1} + random() % 700; }), reference) < 1e-6, name);
    });
}

TEST_CASE(effects_switching)
{
    // A low sine makes any click stand out. The switch is thrown at its peak.
    constexpr std::size_t kPeak = 24109;  // about a quarter period after a zero
    const auto in = sine(110.0, 0.3, 48000);
    const std::vector<float> first(in.begin(), in.begin() + kPeak / kTickSamples * kTickSamples);
    const std::vector<float> second(in.begin() + static_cast<std::ptrdiff_t>(first.size()), in.end());
    const auto join = [](std::vector<float> a, const std::vector<float>& b) {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    };
    forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        for (const auto& on : settings) {
            auto off = on;
            off.on = false;
            for (const bool switchOn : {true, false}) {
                Effect effect;
                effect.prepare(48000.0);
                const auto before = run(effect, switchOn ? off : on, first);
                const auto after = goOn(effect, switchOn ? on : off, second);
                const auto out = join(before, after);
                const double steady = std::max({largestStep(out, 12000, before.size()),
                                                largestStep(out, before.size() + 12000, out.size()),
                                                stepOfNote(out, before.size(), before.size() + 4800)});
                const double during = largestStep(out, before.size() - 1, before.size() + 4800);
                CHECK_MSG(during < 1.5 * steady + 1e-3, name + (switchOn ? " on: " : " off: ") +
                                                            std::to_string(during) + " against " +
                                                            std::to_string(steady));
                if (!switchOn) {
                    // Exactly dry again, and an old tail does not come back later.
                    CHECK_MSG(std::equal(after.begin() + 2000, after.end(), second.begin() + 2000), name);
                    CHECK_MSG(peak(goOn(effect, on, std::vector<float>(24000, 0.0f))) == 0.0, name);
                }
            }
        }
    });
}

TEST_CASE(effects_smooth_controls)
{
    // From one extreme to the other while a note sounds.
    const auto in = sine(110.0, 0.3, 24000);
    forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        for (std::size_t from = 0; from < settings.size(); ++from) {
            for (std::size_t to = 0; to < settings.size(); ++to) {
                Effect effect;
                effect.prepare(48000.0);
                const auto before = run(effect, settings[from], in);
                const auto after = goOn(effect, settings[to], in);
                const double steady = std::max({largestStep(before, 12000, before.size()),
                                                largestStep(after, 16000, after.size()), stepOfNote(after, 0, 9600)});
                // The input itself is continuous here: 110 Hz fits the length exactly.
                const double join = std::fabs(static_cast<double>(after[0]) - before.back());
                const double during = std::max(join, largestStep(after, 0, 9600));
                CHECK_MSG(during < 2.0 * steady + 1e-3, name + " " + std::to_string(from) + " to " + std::to_string(to) +
                                                            ": " + std::to_string(during) + " against " +
                                                            std::to_string(steady));
            }
        }
    });
}

TEST_CASE(effects_reset)
{
    // After a reset, an effect sounds as if it had just been prepared.
    const auto in = guitar(0.4, 12000);
    forEachEffect([&](const std::string& name, auto prototype, const auto& settings) {
        using Effect = decltype(prototype);
        Effect effect;
        effect.prepare(48000.0);
        const auto once = run(effect, settings[0], in);
        effect.reset();
        CHECK_MSG(run(effect, settings[0], in) == once, name);
        // And so does one that is prepared again, after another rate.
        effect.prepare(96000.0);
        run(effect, settings[0], in);
        effect.prepare(48000.0);
        CHECK_MSG(run(effect, settings[0], in) == once, name);
    });
}

TEST_CASE(compressor)
{
    const auto levelDb = [](const Compressor::Controls& controls, double inputDb) {
        const double amplitude = dbToGain(static_cast<float>(inputDb));
        return toDb(peak(fresh<Compressor>(controls, sine(441.0, amplitude, 48000)), 36000));
    };

    // Below the threshold it does nothing at all.
    const auto quiet = sine(441.0, dbToGain(-24.0f), 9600);
    CHECK(fresh<Compressor>({true, -20.0f, 4.0f, 10.0f, 150.0f, 0.0f}, quiet) == quiet);

    // Above it, the level rises by 1 dB for every `ratio` dB.
    for (const float ratio : {1.0f, 2.0f, 4.0f, 20.0f}) {
        for (const double inputDb : {-10.0, -4.0}) {
            const double expected = -20.0 + (inputDb + 20.0) / ratio;
            const double got = levelDb({true, -20.0f, ratio, 5.0f, 500.0f, 0.0f}, inputDb);
            CHECK_MSG(std::fabs(got - expected) < 0.4,
                      "ratio " + std::to_string(ratio) + ": " + std::to_string(got) + ", not " + std::to_string(expected));
        }
    }
    // At the threshold, in the middle of the knee, only a little.
    const double knee = levelDb({true, -20.0f, 4.0f, 5.0f, 500.0f, 0.0f}, -20.0);
    CHECK_MSG(knee < -20.2 && knee > -21.0, std::to_string(knee));
    CHECK(std::fabs(levelDb({true, -20.0f, 4.0f, 10.0f, 150.0f, 12.0f}, -40.0) + 28.0) < 0.01);  // make-up gain

    // Attack and release, as the time for 63 % of the change in dB.
    const auto timeTo63 = [](float attackMs, float releaseMs, bool attack) {
        Compressor effect;
        effect.prepare(48000.0);
        const Compressor::Controls controls{true, -40.0f, 20.0f, attackMs, releaseMs, 0.0f};
        const std::vector<float> loud(48000, 0.5f);  // steady levels, to see the gain itself
        const std::vector<float> soft(96000, 0.001f);
        run(effect, controls, attack ? soft : loud);
        const auto out = goOn(effect, controls, attack ? loud : soft);
        const double start = toDb(out.front());
        const double end = toDb(out.back());
        const auto reached = std::find_if(out.begin(), out.end(), [&](float s) {
            return std::fabs(toDb(s) - start) > 0.632 * std::fabs(end - start);
        });
        return 1000.0 * static_cast<double>(reached - out.begin()) / 48000.0;
    };
    CHECK(std::fabs(timeTo63(10.0f, 100.0f, true) - 10.0) < 1.0);
    CHECK(std::fabs(timeTo63(50.0f, 100.0f, true) - 50.0) < 3.0);
    CHECK(std::fabs(timeTo63(1.0f, 200.0f, false) - 200.0) < 10.0);
}

TEST_CASE(tremolo)
{
    // A modulated level puts a component on each side of a tone, at a distance of
    // exactly the rate.
    for (const float rate : {2.0f, 5.0f, 12.0f}) {
        const auto out = fresh<TremoloVibrato>({true, false, rate, 1.0f}, sine(1000.0, 0.5, 5 * 48000));
        const auto at = [&](double hz) { return amplitudeAt(out, hz, 48000) / 0.5; };
        CHECK(std::fabs(at(1000.0) - 0.5) < 0.01);
        CHECK(std::fabs(at(1000.0 - rate) - 0.25) < 0.01 && std::fabs(at(1000.0 + rate) - 0.25) < 0.01);
        CHECK(at(1000.0 + 1.5 * rate) < 0.01 && at(1000.0 + 2.0 * rate) < 0.01);
    }
    // Between full level and nothing at full depth, and untouched at none.
    const auto level = [](float depth) {
        return fresh<TremoloVibrato>({true, false, 1.0f, depth}, std::vector<float>(48000, 0.5f));
    };
    const auto full = level(1.0f);
    CHECK(std::fabs(peak(full) - 0.5) < 1e-4 && *std::min_element(full.begin(), full.end()) < 1e-4f);
    const auto half = level(0.5f);
    CHECK(std::fabs(*std::min_element(half.begin(), half.end()) - 0.25f) < 1e-3f);
    CHECK(level(0.0f) == std::vector<float>(48000, 0.5f));
}

TEST_CASE(vibrato)
{
    for (const float rate : {3.0f, 5.0f, 8.0f}) {
        const auto out = fresh<TremoloVibrato>({true, true, rate, 1.0f}, sine(1000.0, 0.5, 5 * 48000));
        const auto phases = phaseOf(out, 1000.0, 48000);
        const auto at = [&](double hz) { return amplitudeAt(phases, hz, 0, 200.0); };
        // The pitch is the slope of the phase, so this is the largest bend.
        const double bend = at(rate) * rate / 1000.0;
        CHECK_MSG(std::fabs(bend - TremoloVibrato::kLargestBend) < 0.002, std::to_string(bend));
        CHECK(at(1.5 * rate) < 0.05 * at(rate) && at(2.0 * rate) < 0.05 * at(rate));
        CHECK(std::fabs(peak(out, 48000) - 0.5) < 0.01);  // the level stays
    }
    // Without depth it only delays, by one sample.
    const auto in = guitar(0.4, 9600);
    const auto out = fresh<TremoloVibrato>({true, true, 5.0f, 0.0f}, in);
    CHECK(std::equal(out.begin() + 1, out.end(), in.begin()));

    // Changing the mode does not click.
    const auto low = sine(110.0, 0.3, 24000);
    for (const bool toVibrato : {true, false}) {
        TremoloVibrato effect;
        effect.prepare(48000.0);
        run(effect, {true, !toVibrato, 5.0f, 0.5f}, low);
        const auto after = goOn(effect, {true, toVibrato, 5.0f, 0.5f}, low);
        CHECK(largestStep(after, 0, 4800) < 1.5 * largestStep(low, 0, low.size()));
    }
}

TEST_CASE(chorus)
{
    const auto in = guitar(0.4, 48000);
    CHECK(fresh<Left<Chorus>>({true, 0.8f, 1.0f, 0.0f}, in) == in);  // mix 0 is dry, bit for bit
    double previous = 0.0;
    for (const float mix : {0.1f, 0.3f, 0.6f, 1.0f}) {
        const auto out = fresh<Left<Chorus>>({true, 0.8f, 1.0f, mix}, in);
        const double difference = largestDifference(out, in);
        CHECK(difference > previous);
        previous = difference;
        CHECK(std::fabs(toDb(rms(out) / rms(in))) < 3.0);  // about as loud as before
    }
    CHECK(previous > 0.1);

    // The pitch of the copy moves at the set rate.
    const auto out = fresh<Left<Chorus>>({true, 2.0f, 1.0f, 1.0f}, sine(1000.0, 0.5, 5 * 48000));
    const auto phases = phaseOf(out, 1000.0, 48000);
    CHECK(amplitudeAt(phases, 2.0, 0, 200.0) > 1.0);
    CHECK(amplitudeAt(phases, 3.0, 0, 200.0) < 0.05 * amplitudeAt(phases, 2.0, 0, 200.0));
}

TEST_CASE(spring_reverb)
{
    const auto respond = [](float mix, float decay, float tone) {
        return fresh<Left<SpringReverb>>({true, mix, decay, tone}, impulse(6 * 48000));
    };
    const auto in = guitar(0.4, 24000);
    CHECK(fresh<Left<SpringReverb>>({true, 0.0f, 2.0f, 0.5f}, in) == in);  // mix 0 is dry
    const auto wet = respond(1.0f, 2.0f, 0.5f);
    CHECK(std::fabs(peak({wet.begin(), wet.begin() + 1200})) < 1e-6);  // and at 1, nothing of the dry signal is left
    const auto tail = [&](float mix) { return rms(respond(mix, 2.0f, 0.5f), 4800); };
    CHECK(tail(0.2f) < tail(0.5f) && tail(0.5f) < tail(1.0f));

    for (const float decay : {0.5f, 2.0f, 5.0f}) {
        const double seconds = decaySeconds(respond(1.0f, decay, 0.5f));
        std::printf("  decay %.1f s: measured %.2f s\n", static_cast<double>(decay), seconds);
        CHECK(seconds > 0.75 * decay && seconds < 1.25 * decay);
    }

    // Tone takes away treble, not bass.
    const auto dark = respond(1.0f, 2.0f, 0.0f);
    const auto bright = respond(1.0f, 2.0f, 1.0f);
    CHECK(toDb(amplitudeAt(bright, 3000.0) / amplitudeAt(dark, 3000.0)) > 12.0);
    CHECK(std::fabs(toDb(amplitudeAt(bright, 200.0) / amplitudeAt(dark, 200.0))) < 1.0);

    // Dispersion: within the first echo, high notes arrive later than low ones.
    const auto arrival = [&](double hz) {
        std::size_t best = 0;
        double top = 0.0;
        for (std::size_t from = 0; from < 3600; from += 48) {
            const std::vector<float> part(bright.begin() + static_cast<std::ptrdiff_t>(from),
                                          bright.begin() + static_cast<std::ptrdiff_t>(from) + 480);
            if (const double level = amplitudeAt(part, hz); level > top) {
                top = level;
                best = from;
            }
        }
        return static_cast<double>(best) / 48.0;
    };
    std::printf("  first echo: 400 Hz after %.0f ms, 3600 Hz after %.0f ms\n", arrival(400.0), arrival(3600.0));
    CHECK(arrival(3600.0) > arrival(400.0) + 10.0);
}

TEST_CASE(spring_reverb_drip)
{
    // The drive is not linear: a hard pluck splashes more than a soft one, but does
    // not become louder without limit.
    const auto splash = [](double amplitude) {
        return peak(fresh<Left<SpringReverb>>({true, 1.0f, 2.0f, 1.0f}, guitar(amplitude, 24000))) / amplitude;
    };
    CHECK(splash(1.0) < 0.9 * splash(0.01));
    CHECK(splash(100.0) * 100.0 < 5.0);

    // The start of a note is driven harder than the rest of it, unless it is too quiet
    // to be a pluck.
    const auto startAgainstRest = [](double amplitude) {
        const auto out = fresh<Left<SpringReverb>>({true, 1.0f, 0.5f, 1.0f}, sine(1000.0, amplitude, 48000));
        return rms({out.begin() + 1700, out.begin() + 2600}) / rms(out, 36000);
    };
    CHECK_MSG(startAgainstRest(0.1) > 1.3 * startAgainstRest(1e-5),
              std::to_string(startAgainstRest(0.1)) + " against " + std::to_string(startAgainstRest(1e-5)));
}

TEST_CASE(spring_reverb_aliasing)
{
    // The drive runs at the plain sample rate. Harmonics above half of it fold back;
    // this measures how strong they are at the level of a loud guitar.
    for (const double hz : {1511.0, 2503.0, 3701.0}) {
        const auto out = fresh<Left<SpringReverb>>({true, 1.0f, 0.5f, 1.0f}, sine(hz, 0.5, 3 * 48000));
        const double wanted = amplitudeAt(out, hz, 96000);
        double worst = 0.0;
        for (int harmonic = 3; harmonic < 60; harmonic += 2) {
            double folded = std::fmod(hz * harmonic, 48000.0);
            if (hz * harmonic < 24000.0)
                continue;
            folded = std::min(folded, 48000.0 - folded);
            worst = std::max(worst, amplitudeAt(out, folded, 96000));
        }
        std::printf("  %.0f Hz: strongest folded harmonic %.1f dB\n", hz, toDb(worst / wanted));
        CHECK(toDb(worst / wanted) < -70.0);
    }
}

TEST_CASE(room_reverb)
{
    const auto respond = [](float mix, float size, float decay, float damping) {
        return fresh<Left<RoomReverb>>({true, mix, size, decay, damping}, impulse(6 * 48000));
    };
    const auto in = guitar(0.4, 24000);
    CHECK(fresh<Left<RoomReverb>>({true, 0.0f, 0.5f, 1.5f, 0.5f}, in) == in);  // mix 0 is dry
    const auto tail = [&](float mix) { return rms(respond(mix, 0.5f, 1.5f, 0.5f), 4800); };
    CHECK(tail(0.2f) < tail(0.5f) && tail(0.5f) < tail(1.0f));

    for (const float decay : {0.3f, 1.5f, 5.0f}) {
        const double seconds = decaySeconds(respond(1.0f, 0.5f, decay, 0.0f));
        const double damped = decaySeconds(respond(1.0f, 0.5f, decay, 1.0f));
        std::printf("  decay %.1f s: measured %.2f s, damped %.2f s\n", static_cast<double>(decay), seconds, damped);
        CHECK(seconds > 0.7 * decay && seconds < 1.3 * decay);
        CHECK(damped < seconds);
    }

    // In a larger room, the first echo takes longer.
    const auto firstEcho = [&](float size) {
        const auto out = respond(1.0f, size, 1.5f, 0.0f);
        return std::find_if(out.begin() + 1, out.end(), [](float s) { return std::fabs(s) > 1e-4f; }) - out.begin();
    };
    CHECK(firstEcho(0.0f) * 2 < firstEcho(0.5f) && firstEcho(0.5f) < firstEcho(1.0f));

    // The echoes become dense: no gaps in a stretch of 5 ms.
    const auto dense = respond(1.0f, 0.5f, 1.5f, 0.3f);
    for (std::size_t from = 9600; from < 14400; from += 240) {
        const std::vector<float> part(dense.begin() + static_cast<std::ptrdiff_t>(from),
                                      dense.begin() + static_cast<std::ptrdiff_t>(from) + 240);
        CHECK(rms(part) > 0.2 * rms({dense.begin() + 9600, dense.begin() + 14400}));
    }
}

TEST_CASE(effects_stereo)
{
    // Noise, because a held note happens to be louder on one side than on the other.
    const auto in = noise(0.3, 96000);
    const auto check = [&](const char* name, auto effect, auto controls, double highestLikeness) {
        const auto render = [&](std::vector<float> left, std::vector<float> right) {
            const ScopedFlushDenormals flushDenormals;
            effect.prepare(48000.0);
            for (std::size_t i = 0; i < left.size(); i += kTickSamples) {
                effect.setControls(controls, i == 0);
                effect.process(left.data() + i, right.data() + i, kTickSamples);
            }
            return std::pair(left, right);
        };
        controls.on = true;
        controls.mix = 1.0f;
        const auto [left, right] = render(in, in);
        double product = 0.0;
        std::vector<float> middle(in.size());
        for (std::size_t i = 0; i < in.size(); ++i) {
            product += static_cast<double>(left[i]) * right[i];
            middle[i] = 0.5f * (left[i] + right[i]);
        }
        const double likeness = product / (static_cast<double>(in.size()) * rms(left) * rms(right));
        const double balance = toDb(rms(left) / rms(right));
        const double loss = toDb(rms(middle) / rms(left));
        std::printf("  %-7s likeness of the sides %.2f, balance %+.1f dB, mixed to mono %+.1f dB\n", name, likeness,
                    balance, loss);
        CHECK_MSG(likeness < highestLikeness, name);
        CHECK_MSG(std::fabs(balance) < 0.5, name);
        CHECK_MSG(loss > -6.0, name);  // nothing cancels out in mono

        // A signal that is stereo already keeps its sides.
        controls.mix = 0.0f;
        const auto other = guitar(0.1, 96000, 44100.0);
        CHECK_MSG(render(in, other) == std::pair(in, other), name);
    };
    check("chorus", Chorus{}, Chorus::Controls{}, 0.7);
    check("spring", SpringReverb{}, SpringReverb::Controls{}, 0.7);
    check("room", RoomReverb{}, RoomReverb::Controls{}, 0.5);
}

TEST_CASE(reverbs_decay_to_silence)
{
    const auto tail = [](auto effect, const auto& controls) {
        effect.prepare(48000.0);
        run(effect, controls, guitar(0.5, 48000));
        return goOn(effect, controls, std::vector<float>(5 * 48000, 0.0f));
    };
    const auto check = [](const std::vector<float>& out, const char* name) {
        CHECK_MSG(peak(out) > 1e-3, name);
        CHECK_MSG(peak(out, 4 * 48000) < 1e-6, std::string(name) + ": " + std::to_string(peak(out, 4 * 48000)));
    };
    check(tail(Left<SpringReverb>{}, SpringReverb::Controls{true, 1.0f, 1.5f, 1.0f}), "spring reverb");
    check(tail(Left<RoomReverb>{}, RoomReverb::Controls{true, 1.0f, 0.5f, 1.5f, 0.5f}), "room reverb");
}
