// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Cabinet impulse responses: loading and preparation. Everything here allocates
// and may throw, so it belongs on a worker thread, never the audio thread.
#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ampie {

inline constexpr double kIrSeconds = 0.043;
inline constexpr double kMinSampleRate = 8000.0;
inline constexpr double kMaxSampleRate = 384000.0;

/// Number of taps kept at a given rate (2064 at 48 kHz).
std::size_t maxIrTaps(double sampleRate);

/// An IR ready for the audio thread: already at the session rate, truncated,
/// normalised, reversed, and zero-padded to a multiple of kIrTapAlignment.
struct CabIr {
    std::vector<float> reversedTaps;  // empty means "use the fallback cabinet"
    double sampleRate = 0.0;
    CabIr* nextRetired = nullptr;  // used by IrMailbox

    bool empty() const noexcept { return reversedTaps.empty(); }
};

inline constexpr std::size_t kIrTapAlignment = 32;

struct IrError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Prepare an IR from samples in memory. Throws IrError if it is unusable.
std::unique_ptr<CabIr> prepareIr(std::vector<float> samples, double sourceRate, double sessionRate);

/// Load a WAV (or any format libsndfile reads). Files with several channels
/// contribute their first channel only. Throws IrError with a readable message.
std::unique_ptr<CabIr> loadIr(const std::filesystem::path& path, double sessionRate);

/// RMS gain of an impulse response over the guitar range, 80 Hz to 5 kHz, on a
/// logarithmic frequency scale. Used for level matching because, unlike the
/// energy of the taps, it does not depend on the sample rate.
double guitarBandGain(const std::vector<float>& taps, double sampleRate);

}  // namespace ampie
