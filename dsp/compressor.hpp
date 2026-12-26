// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Feed-forward compressor with a soft knee. It has no look-ahead, so it adds no
// latency.
#pragma once

#include "dsp/effect_parts.hpp"
#include "dsp/ramp.hpp"

#include <cstddef>

namespace ampie {

class Compressor {
public:
    /// Width of the range around the threshold in which compression sets in.
    static constexpr float kKneeDb = 6.0f;

    struct Controls {
        bool on = false;
        float thresholdDb = -20.0f;
        float ratio = 4.0f;
        float attackMs = 10.0f;
        float releaseMs = 150.0f;
        float makeupDb = 0.0f;
    };

    void prepare(double sampleRate);
    void reset() noexcept;
    /// Call once per tick. `atOnce` jumps to the settings instead of gliding.
    void setControls(const Controls& controls, bool atOnce) noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    double sampleRate_ = 48000.0;
    EffectSwitch switch_;
    LinearRamp thresholdDb_;
    LinearRamp slope_;  // dB of reduction per dB over the threshold
    LinearRamp makeup_;
    float attackMs_ = 0.0f;
    float releaseMs_ = 0.0f;
    float makeupDb_ = -1.0f;
    float attack_ = 0.0f;
    float release_ = 0.0f;

    float held_ = 0.0f;       // reduction in dB, before the attack
    float reduction_ = 0.0f;  // and after it
};

}  // namespace ampie
