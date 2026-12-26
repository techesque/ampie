// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/chorus.hpp"

#include <cmath>
#include <numbers>

namespace ampie {

namespace {
/// Long enough not to sound like a flanger, short enough not to be an echo.
constexpr double kShortestSeconds = 0.007;
constexpr double kLongestSweepSeconds = 0.004;
/// At full depth, about a third of a semitone each way.
constexpr double kLargestBend = 0.02;
/// Moving the delay bends the pitch, so this is slower than the other controls.
constexpr double kSweepRampSeconds = 0.05;
}  // namespace

void Chorus::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    switch_.prepare(sampleRate);
    mix_.prepare(sampleRate);
    lfo_.prepare(sampleRate);
    sweep_.setLength(kSweepRampSeconds * sampleRate);
    line_.prepare((kShortestSeconds + 2.0 * kLongestSweepSeconds) * sampleRate);
    reset();
}

void Chorus::reset() noexcept
{
    lfo_.reset();
    line_.reset();
}

void Chorus::setControls(const Controls& controls, bool atOnce) noexcept
{
    const bool jump = atOnce || switch_.idle();  // nothing to hear, so nothing to smooth
    lfo_.setRate(controls.rateHz, jump);
    mix_.set(controls.mix, jump);
    sweep_.setTarget(static_cast<float>(
        sweepSeconds(kLargestBend * controls.depth, controls.rateHz, kLongestSweepSeconds) * sampleRate_));
    if (jump)
        sweep_.snap(sweep_.target());
    switch_.set(controls.on, atOnce);
}

void Chorus::process(float* left, float* right, std::size_t n) noexcept
{
    if (switch_.idle())
        return;
    const double shortest = kShortestSeconds * sampleRate_;
    for (std::size_t i = 0; i < n; ++i) {
        const float dryLeft = limitEffectInput(left[i]);
        const float dryRight = limitEffectInput(right[i]);
        const float fade = switch_.next();
        const auto sweep = static_cast<double>(sweep_.next());
        const double angle = 2.0 * std::numbers::pi * lfo_.next();
        mix_.advance();
        // Fades in, so that the copies do not begin with a step.
        line_.write(0.5f * (dryLeft + dryRight) * fade);
        const float copyLeft = line_.readCubic(shortest + sweep * (1.0 - std::cos(angle)));
        const float copyRight = line_.readCubic(shortest + sweep * (1.0 - std::sin(angle)));
        left[i] = dryLeft * (1.0f - fade) + mix_.mix(dryLeft, copyLeft) * fade;
        right[i] = dryRight * (1.0f - fade) + mix_.mix(dryRight, copyRight) * fade;
    }
    if (switch_.idle())
        reset();
}

}  // namespace ampie
