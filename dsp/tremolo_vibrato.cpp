// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/tremolo_vibrato.hpp"

#include <cmath>
#include <numbers>

namespace ampie {

namespace {
/// Half the longest travel. Vibrato delays the signal by this much on average, so
/// slow rates bend the pitch less instead of adding more latency.
constexpr double kLongestSweepSeconds = 0.004;
/// Moving the delay bends the pitch, so this is slower than the other controls.
constexpr double kSweepRampSeconds = 0.05;
}  // namespace

void TremoloVibrato::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    switch_.prepare(sampleRate);
    lfo_.prepare(sampleRate);
    for (auto* ramp : {&vibrato_, &depth_})
        ramp->setLength(kEffectRampSeconds * sampleRate);
    sweep_.setLength(kSweepRampSeconds * sampleRate);
    line_.prepare(1.0 + 2.0 * kLongestSweepSeconds * sampleRate);
    reset();
}

void TremoloVibrato::reset() noexcept
{
    lfo_.reset();
    line_.reset();
}

void TremoloVibrato::setControls(const Controls& controls, bool atOnce) noexcept
{
    const bool jump = atOnce || switch_.idle();  // nothing to hear, so nothing to smooth
    lfo_.setRate(controls.rateHz, jump);
    vibrato_.setTarget(controls.vibrato ? 1.0f : 0.0f);
    depth_.setTarget(controls.depth);
    sweep_.setTarget(static_cast<float>(
        sweepSeconds(kLargestBend * controls.depth, controls.rateHz, kLongestSweepSeconds) * sampleRate_));
    if (jump)
        for (auto* ramp : {&vibrato_, &depth_, &sweep_})
            ramp->snap(ramp->target());
    switch_.set(controls.on, atOnce);
}

void TremoloVibrato::process(float* buffer, std::size_t n) noexcept
{
    if (switch_.idle())
        return;
    for (std::size_t i = 0; i < n; ++i) {
        const float x = limitEffectInput(buffer[i]);
        const float fade = switch_.next();
        const float vibrato = vibrato_.next();
        const float depth = depth_.next();
        const auto sweep = static_cast<double>(sweep_.next());
        const double angle = 2.0 * std::numbers::pi * lfo_.next();

        // The line is kept filled in both modes, so that changing the mode has
        // something to fade to. Fading its input as well avoids the step where the
        // signal begins.
        line_.write(x * fade);
        float wet = 0.0f;
        if (vibrato < 1.0f)
            wet += (1.0f - vibrato) * x * (1.0f - depth * static_cast<float>(0.5 - 0.5 * std::cos(angle)));
        if (vibrato > 0.0f)
            wet += vibrato * line_.readCubic(1.0 + sweep * (1.0 - std::cos(angle)));
        buffer[i] = x * (1.0f - fade) + wet * fade;
    }
    if (switch_.idle())
        reset();
}

}  // namespace ampie
