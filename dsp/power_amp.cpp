// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/power_amp.hpp"

#include "dsp/common.hpp"

namespace ampie {

namespace {
constexpr float kPresenceRangeDb = 10.0f;
constexpr double kPresenceHz = 3200.0;
}  // namespace

void PowerAmp::prepare(double sampleRate, Oversampling oversampling)
{
    sampleRate_ = sampleRate;
    oversampler_.prepare(oversampling);
    presenceDb_.setLength(0.03 * sampleRate / kTickSamples);
    dcBlocker_.setFrequency(10.0, sampleRate);
    updateCoefficients();
    reset();
}

void PowerAmp::reset() noexcept
{
    presence_.reset();
    oversampler_.reset();
    dcBlocker_.reset();
}

void PowerAmp::setVoicing(const VoicingSpec& spec) noexcept
{
    drive_ = dbToGain(spec.powerDriveDb);
    level_ = dbToGain(spec.powerOutputDb);
    snapToTargets();
    reset();
}

void PowerAmp::setPresence(float knob) noexcept { presenceDb_.setTarget(knob * 0.1f * kPresenceRangeDb); }

void PowerAmp::snapToTargets() noexcept
{
    presenceDb_.snap(presenceDb_.target());
    updateCoefficients();
}

void PowerAmp::tick() noexcept
{
    if (!presenceDb_.moving())
        return;
    presenceDb_.next();
    updateCoefficients();
}

void PowerAmp::updateCoefficients() noexcept
{
    // Ahead of the saturation, as in an amp where presence reduces the negative
    // feedback at high frequencies and so drives the output stage harder there.
    presence_.setHighShelf(kPresenceHz, 0.6, presenceDb_.value(), sampleRate_);
}

void PowerAmp::process(float* buffer, std::size_t n) noexcept
{
    for (std::size_t i = 0; i < n; ++i) {
        const double x = presence_.process(buffer[i]) * drive_;
        const double y = oversampler_.process(x, [this](double v) noexcept { return shaper_(v); });
        buffer[i] = static_cast<float>(dcBlocker_.highpass(y) * level_);
    }
}

}  // namespace ampie
