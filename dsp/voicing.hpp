// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The numbers that make Clean, Crunch and Lead different amplifiers.
#pragma once

#include "dsp/params.hpp"

#include <array>

namespace ampie {

inline constexpr std::size_t kPreampStages = 3;

struct PreampStageSpec {
    float driveMinDb;   // gain into the stage with the Gain knob at 0
    float driveMaxDb;   // ... and at 10
    float bias;         // operating point; adds even harmonics
    float negativeLimit;
    float couplingHz;   // high-pass after the stage
    float rolloffHz;    // low-pass after the stage
};

struct VoicingSpec {
    // Preamp input filtering
    float inputHighpassHz;
    float brightHz;
    float brightDb;
    std::array<PreampStageSpec, kPreampStages> stages;
    // Level after the preamp, with the Gain knob at 0 and at 10
    float outputMinDb;
    float outputMaxDb;
    // Tone control centre frequencies
    float bassHz;
    float midHz;
    float midQ;
    float trebleHz;
    // Power amp
    float powerDriveDb;
    float powerOutputDb;
};

const VoicingSpec& voicingSpec(Voicing voicing) noexcept;

}  // namespace ampie
