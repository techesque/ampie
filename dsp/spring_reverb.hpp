// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Spring reverb: two springs of different length, one more to the left and one more to
// the right.
//
// Designed from the published descriptions of how springs carry sound, not from any
// existing program:
// - J. Abel, D. Berners, S. Costello, J. O. Smith, "Spring Reverb Emulation Using
//   Dispersive Allpass Filters in a Waveguide Structure", AES 121st Convention, 2006
// - V. Välimäki, J. Parker, J. Abel, "Parametric Spring Reverberation Effect",
//   Journal of the AES 58 (7/8), 2010
//
// What is taken from them is the principle. Below a transition frequency of around
// 4 kHz, a spring delays high frequencies more than low ones, so that each echo is a
// rising chirp. A long chain of all-pass filters with a stretched delay does the
// same. The chain is part of a feedback loop, so every further echo is more smeared.
// The numbers, and the way transients drive the springs harder (the "drip"), were
// chosen for ampie.
#pragma once

#include "dsp/delay_line.hpp"
#include "dsp/effect_parts.hpp"
#include "dsp/filters.hpp"
#include "dsp/ramp.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace ampie {

class SpringReverb {
public:
    struct Controls {
        bool on = false;
        float mix = 0.3f;  // 0 to 1
        float decaySeconds = 2.0f;  // for a drop of 60 dB
        float tone = 0.5f;  // 0 to 1
    };

    void prepare(double sampleRate);
    void reset() noexcept;
    /// Call once per tick. `atOnce` jumps to the settings instead of gliding.
    void setControls(const Controls& controls, bool atOnce) noexcept;
    /// Stereo, and also what makes the signal stereo: the sides may be the same before.
    void process(float* left, float* right, std::size_t n) noexcept;

private:
    /// A cascade of the same all-pass filter, (a + z^-K) / (1 + a z^-K).
    class DispersiveChain {
    public:
        void prepare(std::size_t stages, std::size_t stretch, float coefficient);
        void reset() noexcept;
        /// At most kTickSamples.
        void process(float* buffer, std::size_t n) noexcept;
        /// In samples, at a frequency given as a fraction of the sample rate.
        double groupDelay(double frequency) const noexcept;

    private:
        std::vector<float> state_;  // `stretch_` values per stage
        std::size_t stages_ = 0;
        std::size_t stretch_ = 1;
        std::size_t position_ = 0;
        float coefficient_ = 0.0f;
    };

    struct Spring {
        DispersiveChain chain;
        DelayLine line;
        OnePole damping;
        LfoPhase wobble;
        double delay = 0.0;  // of the line alone, in samples
        double roundTripSeconds = 0.0;
        float feedback = 0.0f;
        float sendGain = 1.0f;
    };

    float drive(float x) noexcept;
    void updateCoefficients() noexcept;

    double sampleRate_ = 48000.0;
    EffectSwitch switch_;
    WetDryMix mix_;
    // One over the decay time. The gains depend on this, so it is what has to move evenly.
    LinearRamp decayRate_;
    LinearRamp tone_;

    OnePole lowCut_;
    Svf beforeDrive_;
    Svf afterDrive_;
    float fast_ = 0.0f;  // two views of the level: a rise shows as a difference
    float slow_ = 0.0f;
    float fastDecay_ = 0.0f;
    float slowRate_ = 0.0f;

    std::array<Spring, 2> springs_;
    double wobbleDepth_ = 0.0;  // in samples
    std::array<Svf, 2> toneFilters_;  // left and right
};

}  // namespace ampie
