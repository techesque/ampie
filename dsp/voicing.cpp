// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/voicing.hpp"

namespace ampie {

namespace {

constexpr std::array<VoicingSpec, kVoicingCount> kSpecs{{
    // Clean: full bass, bright, low gain in every stage so only the first one
    // breaks up, and plenty of power amp headroom.
    {
        .inputHighpassHz = 35.0f, .brightHz = 2200.0f, .brightDb = 4.0f,
        .stages = {{
            {0.0f, 15.0f, 0.15f, 1.5f, 15.0f, 14000.0f},
            {-2.0f, 6.0f, 0.10f, 1.4f, 15.0f, 12000.0f},
            {-3.0f, 2.0f, 0.05f, 1.3f, 15.0f, 11000.0f},
        }},
        .outputMinDb = 9.0f, .outputMaxDb = -1.0f,
        .bassHz = 110.0f, .midHz = 500.0f, .midQ = 0.6f, .trebleHz = 2400.0f,
        .powerDriveDb = -4.0f, .powerOutputDb = 0.0f,
    },
    // Crunch: tighter low end, gain weighted to the first two stages, and a
    // power amp that is pushed into compression.
    {
        .inputHighpassHz = 85.0f, .brightHz = 1300.0f, .brightDb = 4.0f,
        .stages = {{
            {2.0f, 24.0f, 0.25f, 1.6f, 45.0f, 9000.0f},
            {0.0f, 14.0f, 0.20f, 1.4f, 35.0f, 8000.0f},
            {-2.0f, 6.0f, 0.10f, 1.3f, 20.0f, 7500.0f},
        }},
        .outputMinDb = 8.0f, .outputMaxDb = -2.0f,
        .bassHz = 120.0f, .midHz = 700.0f, .midQ = 0.7f, .trebleHz = 2600.0f,
        .powerDriveDb = 2.0f, .powerOutputDb = -8.0f,
    },
    // Lead: bass cut hard before clipping to stay articulate, mids pushed into
    // the first stage, high gain in all three stages, darker between them.
    {
        .inputHighpassHz = 140.0f, .brightHz = 850.0f, .brightDb = 7.0f,
        .stages = {{
            {10.0f, 30.0f, 0.20f, 1.4f, 90.0f, 7500.0f},
            {8.0f, 20.0f, 0.25f, 1.5f, 70.0f, 6500.0f},
            {4.0f, 12.0f, 0.15f, 1.2f, 25.0f, 5500.0f},
        }},
        .outputMinDb = 1.0f, .outputMaxDb = -1.0f,
        .bassHz = 105.0f, .midHz = 850.0f, .midQ = 0.7f, .trebleHz = 3000.0f,
        .powerDriveDb = 0.0f, .powerOutputDb = -10.0f,
    },
}};

}  // namespace

const VoicingSpec& voicingSpec(Voicing voicing) noexcept { return kSpecs[static_cast<std::size_t>(voicing)]; }

}  // namespace ampie
