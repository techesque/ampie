// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Gentle, nearly symmetric output-stage saturation with a presence control.
#pragma once

#include "dsp/filters.hpp"
#include "dsp/oversampler.hpp"
#include "dsp/ramp.hpp"
#include "dsp/shaper.hpp"
#include "dsp/voicing.hpp"

#include <cstddef>

namespace ampie {

class PowerAmp {
public:
    void prepare(double sampleRate, Oversampling oversampling = Oversampling::x4);
    void reset() noexcept;

    void setVoicing(const VoicingSpec& spec) noexcept;
    void setPresence(float knob) noexcept;
    void snapToTargets() noexcept;
    void tick() noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    void updateCoefficients() noexcept;

    double sampleRate_ = 48000.0;
    float drive_ = 1.0f;
    float level_ = 1.0f;
    LinearRamp presenceDb_;
    Svf presence_;
    AsymmetricShaper shaper_{0.05f, 1.1f};
    Oversampler oversampler_;
    OnePole dcBlocker_;
};

}  // namespace ampie
