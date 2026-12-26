// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Room reverb: a feedback delay network. Eight delay lines feed each other through a
// matrix that mixes them all without changing the total energy, so that the decay is
// set only by the gain and the damping of each line. Left and right add up the same lines
// with different signs, so that they have nothing in common, as in a real room.
#pragma once

#include "dsp/delay_line.hpp"
#include "dsp/effect_parts.hpp"
#include "dsp/filters.hpp"
#include "dsp/ramp.hpp"

#include <array>
#include <cstddef>

namespace ampie {

class RoomReverb {
public:
    struct Controls {
        bool on = false;
        float mix = 0.3f;   // 0 to 1
        float size = 0.5f;  // 0 to 1
        float decaySeconds = 1.5f;  // for a drop of 60 dB, below the damping
        float damping = 0.5f;  // 0 to 1
    };

    void prepare(double sampleRate);
    void reset() noexcept;
    /// Call once per tick. `atOnce` jumps to the settings instead of gliding.
    void setControls(const Controls& controls, bool atOnce) noexcept;
    /// Stereo, and also what makes the signal stereo: the sides may be the same before.
    void process(float* left, float* right, std::size_t n) noexcept;

private:
    static constexpr std::size_t kLines = 8;

    /// Turns single echoes into dense groups, before they reach the network.
    struct Diffuser {
        DelayLine line;
        std::size_t delay = 1;
        float process(float x) noexcept;
    };

    struct Line {
        DelayLine delay;
        OnePole damping;
        double length = 0.0;  // in samples, at a scale of 1
        float feedback = 0.0f;
    };

    void updateCoefficients() noexcept;

    double sampleRate_ = 48000.0;
    EffectSwitch switch_;
    WetDryMix mix_;
    LinearRamp scale_;  // of the lengths, per sample
    // One over the decay time. The gains depend on this, so it is what has to move evenly.
    LinearRamp decayRate_;  // this and the next per tick
    LinearRamp damping_;

    OnePole lowCut_;
    std::array<Diffuser, 3> diffusers_;
    std::array<Line, kLines> lines_;
    LfoPhase wobble_;
    double wobbleDepth_ = 0.0;  // in samples
    float usedScale_ = 0.0f;  // for the gains
    float sendGain_ = 1.0f;
};

}  // namespace ampie
