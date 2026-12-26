// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Chorus: a copy of the signal whose short delay, and so its pitch, moves slowly. The
// copies on the left and on the right move a quarter of a cycle apart, which spreads the
// sound between them.
#pragma once

#include "dsp/delay_line.hpp"
#include "dsp/effect_parts.hpp"
#include "dsp/ramp.hpp"

#include <cstddef>

namespace ampie {

class Chorus {
public:
    struct Controls {
        bool on = false;
        float rateHz = 0.8f;
        float depth = 0.5f;  // 0 to 1
        float mix = 0.5f;    // 0 to 1
    };

    void prepare(double sampleRate);
    void reset() noexcept;
    /// Call once per tick. `atOnce` jumps to the settings instead of gliding.
    void setControls(const Controls& controls, bool atOnce) noexcept;
    /// Stereo, and also what makes the signal stereo: the sides may be the same before.
    void process(float* left, float* right, std::size_t n) noexcept;

private:
    double sampleRate_ = 48000.0;
    EffectSwitch switch_;
    WetDryMix mix_;
    LfoPhase lfo_;
    LinearRamp sweep_;  // half the travel of the delay, in samples
    DelayLine line_;
};

}  // namespace ampie
