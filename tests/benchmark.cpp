// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Processing time as a percentage of real time: 48 kHz, 64-sample blocks.
// Exits with an error if a configuration exceeds the target on average.
#include "dsp/amp_chain.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace ampie;

namespace {

constexpr double kTargetPercent = 25.0;
constexpr std::size_t kBlock = 64;

/// `moving` keeps every control in motion and the cabinet crossfading: the most
/// work a block can involve. `effects` are the ones switched on.
double measure(const std::string& label, Voicing voicing, bool ir, bool moving, double rate = 48000.0,
               const std::vector<ParamId>& effects = {})
{
    const auto makeIr = [&](unsigned seed) {
        auto taps = test::noise(1.0, 5000, seed);
        for (std::size_t i = 0; i < taps.size(); ++i)
            taps[i] *= std::exp(-static_cast<float>(i) / 500.0f);
        return prepareIr(std::move(taps), rate, rate);
    };
    const auto in = test::guitar(0.4, static_cast<std::size_t>(rate) / kBlock * kBlock, rate);
    float left[kBlock];
    float right[kBlock];

    AmpChain chain;
    chain.prepare(rate);
    chain.params().setVoicing(voicing);
    for (const ParamId id : effects)
        chain.params().set(id, 1.0f);
    if (ir)
        chain.publishIr(makeIr(1));

    using Clock = std::chrono::steady_clock;
    std::vector<double> times;
    for (int pass = 0; pass < 10; ++pass) {
        for (std::size_t i = 0; i < in.size(); i += kBlock) {
            if (moving) {
                const float wobble = static_cast<float>(times.size() % 100) / 100.0f;
                for (const auto& info : kParams)
                    if (info.id != ParamId::gate && info.kind == ParamKind::number)
                        chain.params().set(info.id, info.min + (info.max - info.min) * (0.5f + 0.4f * wobble));
                if (times.size() % 15 == 0)
                    chain.publishIr(makeIr(static_cast<unsigned>(times.size())));
            }
            const auto start = Clock::now();
            chain.process(in.data() + i, left, right, kBlock);
            times.push_back(std::chrono::duration<double>(Clock::now() - start).count());
        }
    }

    const double budget = kBlock / rate;
    double total = 0.0;
    for (const double t : times)
        total += t;
    const double mean = 100.0 * total / (budget * static_cast<double>(times.size()));
    std::sort(times.begin(), times.end());
    const double high = 100.0 * times[times.size() * 999 / 1000] / budget;
    std::printf("%-34s %6.2f%% mean  %6.2f%% 99.9th percentile\n", label.c_str(), mean, high);
    return mean;
}

}  // namespace

int main()
{
    std::printf("Share of real time on one core, %zu-sample blocks\n", kBlock);
    double worst = 0.0;
    for (const Voicing voicing : {Voicing::clean, Voicing::crunch, Voicing::lead}) {
        const std::string name(voicingKey(voicing));
        worst = std::max(worst, measure("48 kHz " + name + ", built-in cab", voicing, false, false));
        worst = std::max(worst, measure("48 kHz " + name + ", 43 ms IR", voicing, true, false));
    }
    worst = std::max(worst, measure("48 kHz lead, everything moving", Voicing::lead, true, true));
    measure("96 kHz lead, 43 ms IR", Voicing::lead, true, false, 96000.0);
    measure("192 kHz lead, 43 ms IR", Voicing::lead, true, false, 192000.0);

    const std::vector<ParamId> all{ParamId::compOn, ParamId::tremOn, ParamId::chorusOn, ParamId::springOn,
                                   ParamId::roomOn};
    for (const ParamId id : all)
        worst = std::max(worst, measure("48 kHz lead, IR, " + std::string(paramInfo(id).key), Voicing::lead, true, false,
                                        48000.0, {id}));
    worst = std::max(worst, measure("48 kHz lead, IR, all effects", Voicing::lead, true, false, 48000.0, all));
    worst = std::max(worst, measure("48 kHz, all effects, all moving", Voicing::lead, true, true, 48000.0, all));
    measure("96 kHz lead, IR, all effects", Voicing::lead, true, false, 96000.0, all);
    measure("192 kHz lead, IR, all effects", Voicing::lead, true, false, 192000.0, all);

    std::printf("Worst mean at 48 kHz: %.2f%% (target: under %.0f%%)\n", worst, kTargetPercent);
    return worst < kTargetPercent ? 0 : 1;
}
