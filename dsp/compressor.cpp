// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/compressor.hpp"

#include "dsp/common.hpp"

#include <algorithm>
#include <cmath>

namespace ampie {

namespace {
/// Share of the old value that is left after one sample.
float smoothing(float milliseconds, double sampleRate) noexcept
{
    return static_cast<float>(std::exp(-1000.0 / (static_cast<double>(milliseconds) * sampleRate)));
}
constexpr float kSilence = 1e-6f;  // far below the lowest threshold
}  // namespace

void Compressor::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    switch_.prepare(sampleRate);
    for (auto* ramp : {&thresholdDb_, &slope_, &makeup_})
        ramp->setLength(kEffectRampSeconds * sampleRate);
    attackMs_ = releaseMs_ = 0.0f;  // the coefficients depend on the rate
    reset();
}

void Compressor::reset() noexcept { held_ = reduction_ = 0.0f; }

void Compressor::setControls(const Controls& controls, bool atOnce) noexcept
{
    const bool jump = atOnce || switch_.idle();  // nothing to hear, so nothing to smooth
    thresholdDb_.setTarget(controls.thresholdDb);
    slope_.setTarget(1.0f - 1.0f / controls.ratio);
    if (controls.makeupDb != makeupDb_) {
        makeupDb_ = controls.makeupDb;
        makeup_.setTarget(dbToGain(makeupDb_));
    }
    if (jump)
        for (auto* ramp : {&thresholdDb_, &slope_, &makeup_})
            ramp->snap(ramp->target());
    // These only change how fast the gain moves, so they can jump.
    if (controls.attackMs != attackMs_) {
        attackMs_ = controls.attackMs;
        attack_ = smoothing(attackMs_, sampleRate_);
    }
    if (controls.releaseMs != releaseMs_) {
        releaseMs_ = controls.releaseMs;
        release_ = smoothing(releaseMs_, sampleRate_);
    }
    switch_.set(controls.on, atOnce);
}

void Compressor::process(float* buffer, std::size_t n) noexcept
{
    if (switch_.idle())
        return;
    for (std::size_t i = 0; i < n; ++i) {
        const float x = limitEffectInput(buffer[i]);
        const float threshold = thresholdDb_.next();
        const float slope = slope_.next();

        const float level = std::fabs(x);
        const float over = level > kSilence ? 20.0f * std::log10(level) - threshold : -kKneeDb;
        float wanted = 0.0f;
        if (over >= kKneeDb / 2.0f)
            wanted = slope * over;
        else if (over > -kKneeDb / 2.0f)
            wanted = slope * (over + kKneeDb / 2.0f) * (over + kKneeDb / 2.0f) / (2.0f * kKneeDb);

        // The release holds the reduction between the peaks of a wave, and the
        // attack smooths it after that. In this order the attack time does not
        // depend on the release time.
        held_ = std::max(wanted, wanted + release_ * (held_ - wanted));
        reduction_ = held_ + attack_ * (reduction_ - held_);

        const float compressed = x * dbToGain(-reduction_) * makeup_.next();
        const float fade = switch_.next();
        buffer[i] = x * (1.0f - fade) + compressed * fade;
    }
    if (switch_.idle())
        reset();
}

}  // namespace ampie
