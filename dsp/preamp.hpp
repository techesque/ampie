// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Three cascaded asymmetric clipping stages, run at 4x the session rate.
#pragma once

#include "dsp/filters.hpp"
#include "dsp/oversampler.hpp"
#include "dsp/ramp.hpp"
#include "dsp/shaper.hpp"
#include "dsp/voicing.hpp"

#include <array>
#include <cstddef>

namespace ampie {

class Preamp {
public:
    void prepare(double sampleRate, Oversampling oversampling = Oversampling::x4);
    void reset() noexcept;

    /// Switches abruptly and clears the filters; the caller hides the change
    /// behind a short fade.
    void setVoicing(const VoicingSpec& spec, float gainKnob) noexcept;
    void setGain(float knob) noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    struct Stage {
        LinearRamp drive;
        AsymmetricShaper shaper;
        OnePole coupling;
        OnePole rolloff;
    };

    double sampleRate_ = 48000.0;
    const VoicingSpec* spec_ = &voicingSpec(Voicing::clean);
    float gainKnob_ = -1.0f;
    Svf inputHighpass_;
    Svf bright_;
    Oversampler oversampler_;
    std::array<Stage, kPreampStages> stages_;
    LinearRamp level_;
};

}  // namespace ampie
