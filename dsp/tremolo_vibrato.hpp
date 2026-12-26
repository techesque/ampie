// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Tremolo, which moves the level, or vibrato, which moves the pitch.
#pragma once

#include "dsp/delay_line.hpp"
#include "dsp/effect_parts.hpp"
#include "dsp/ramp.hpp"

#include <cstddef>

namespace ampie {

class TremoloVibrato {
public:
    /// Pitch bend of the vibrato at full depth: half a semitone each way.
    static constexpr double kLargestBend = 0.03;

    struct Controls {
        bool on = false;
        bool vibrato = false;
        float rateHz = 5.0f;
        float depth = 0.5f;  // 0 to 1
    };

    void prepare(double sampleRate);
    void reset() noexcept;
    /// Call once per tick. `atOnce` jumps to the settings instead of gliding.
    void setControls(const Controls& controls, bool atOnce) noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    double sampleRate_ = 48000.0;
    EffectSwitch switch_;
    LfoPhase lfo_;
    LinearRamp vibrato_;  // 0 = tremolo, 1 = vibrato
    LinearRamp depth_;
    LinearRamp sweep_;  // half the travel of the delay, in samples
    DelayLine line_;
};

}  // namespace ampie
