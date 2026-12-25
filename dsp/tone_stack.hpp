// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Bass, mid and treble controls. 5 is flat; each band is adjusted separately.
#pragma once

#include "dsp/filters.hpp"
#include "dsp/ramp.hpp"
#include "dsp/voicing.hpp"

#include <cstddef>

namespace ampie {

class ToneStack {
public:
    void prepare(double sampleRate);
    void reset() noexcept;

    /// Changes band frequencies and jumps to the current knob targets.
    void setVoicing(const VoicingSpec& spec) noexcept;
    void setTargets(float bass, float mid, float treble) noexcept;
    void snapToTargets() noexcept;
    /// Call once per tick: advances the smoothing and updates coefficients.
    void tick() noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    void updateCoefficients() noexcept;

    double sampleRate_ = 48000.0;
    const VoicingSpec* spec_ = &voicingSpec(Voicing::clean);
    LinearRamp bassDb_, midDb_, trebleDb_;
    Svf bass_, mid_, treble_;
};

}  // namespace ampie
