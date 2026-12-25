// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Small helpers shared by the DSP modules.
#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ampie {

/// Parameters are read, and filter coefficients updated, once per this many
/// samples. The grid runs independently of the host's block size, which is why
/// the output does not depend on how the audio is divided into blocks.
inline constexpr std::size_t kTickSamples = 16;

inline float dbToGain(float db) noexcept { return std::pow(10.0f, db * 0.05f); }

/// Bit test rather than std::isfinite, so it holds whatever the FP flags are.
inline bool isFinite(float x) noexcept
{
    return (std::bit_cast<std::uint32_t>(x) & 0x7f800000u) != 0x7f800000u;
}

}  // namespace ampie
