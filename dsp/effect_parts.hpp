// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// What the effects have in common: switching on and off without
// a click, the balance of dry and wet, and a slow oscillator.
#pragma once

#include "dsp/ramp.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampie {

/// 60 dB above full scale. Effects limit their input to this, so that no finite
/// input can overflow in a feedback loop or with make-up gain.
inline constexpr float kEffectInputLimit = 1000.0f;
inline float limitEffectInput(float x) noexcept { return std::clamp(x, -kEffectInputLimit, kEffectInputLimit); }

inline constexpr double kEffectRampSeconds = 0.02;

/// Fades between the untouched signal (0) and the effect (1).
///
/// An effect that is idle must leave its buffer alone, so that it costs nothing
/// and the signal is exactly what it was. It clears its state when it becomes idle,
/// so that an old tail does not come back when it is switched on again.
class EffectSwitch {
public:
    void prepare(double sampleRate) noexcept
    {
        fade_.setLength(kEffectRampSeconds * sampleRate);
        fade_.snap(0.0f);
    }
    void set(bool on, bool atOnce) noexcept
    {
        if (atOnce)
            fade_.snap(on ? 1.0f : 0.0f);
        else
            fade_.setTarget(on ? 1.0f : 0.0f);
    }
    bool idle() const noexcept { return fade_.value() == 0.0f && fade_.target() == 0.0f; }
    float next() noexcept { return fade_.next(); }

private:
    LinearRamp fade_;
};

/// Dry and wet gains for a mix from 0 (exactly the dry signal) to 1 (wet only).
/// The two together have constant power, because a chorus or reverb is not in phase
/// with the dry signal.
class WetDryMix {
public:
    void prepare(double sampleRate) noexcept
    {
        for (auto* ramp : {&dry_, &wet_})
            ramp->setLength(kEffectRampSeconds * sampleRate);
    }
    void set(float mix, bool atOnce) noexcept
    {
        if (mix != mix_) {
            mix_ = mix;
            const float angle = mix * std::numbers::pi_v<float> / 2.0f;
            dry_.setTarget(std::cos(angle));
            wet_.setTarget(std::sin(angle));
        }
        if (atOnce) {
            dry_.snap(dry_.target());
            wet_.snap(wet_.target());
        }
    }
    /// Call once per sample, before mix().
    void advance() noexcept
    {
        dry_.next();
        wet_.next();
    }
    float mix(float dry, float wet) const noexcept { return dry * dry_.value() + wet * wet_.value(); }

private:
    float mix_ = -1.0f;  // out of range, so the first call always applies
    LinearRamp dry_;
    LinearRamp wet_;
};

/// The phase of a slow oscillator, in cycles from 0 to 1.
class LfoPhase {
public:
    void prepare(double sampleRate) noexcept
    {
        sampleRate_ = sampleRate;
        step_.setLength(kEffectRampSeconds * sampleRate);
    }
    void reset() noexcept { phase_ = 0.0; }
    void setRate(double hz, bool atOnce) noexcept
    {
        step_.setTarget(static_cast<float>(hz / sampleRate_));
        if (atOnce)
            step_.snap(step_.target());
    }
    double next() noexcept
    {
        const double phase = phase_;
        phase_ += static_cast<double>(step_.next());
        if (phase_ >= 1.0)
            phase_ -= 1.0;
        return phase;
    }

private:
    double sampleRate_ = 48000.0;
    double phase_ = 0.0;
    LinearRamp step_;  // cycles per sample
};

/// Half the travel of a modulated delay, in seconds. A sine that moves the delay by
/// this much each way bends the pitch by up to `bend` (0.01 is 1 %) at any rate,
/// except that slow rates are held to `longest`.
inline double sweepSeconds(double bend, double rateHz, double longest) noexcept
{
    return std::min(longest, bend / (2.0 * std::numbers::pi * rateHz));
}

}  // namespace ampie
