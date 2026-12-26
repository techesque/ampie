// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The effects after the cabinet, each on its own. test_chain.cpp covers them as part
// of the amplifier.
#include "dsp/common.hpp"
#include "dsp/compressor.hpp"
#include "dsp/delay_line.hpp"
#include "dsp/denormals.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <string>

using namespace ampie;
using namespace test;

namespace {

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
