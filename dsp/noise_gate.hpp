// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Noise gate with fixed hysteresis, attack, hold and release.
#pragma once

#include <cstddef>

namespace ampie {

class NoiseGate {
public:
    static constexpr float kHysteresisDb = 6.0f;

    void prepare(double sampleRate);
    void reset() noexcept;

    /// Takes effect at once: the threshold only feeds a comparator, and the
    /// gain it controls is already smoothed. The parameter minimum disables it.
    void setThreshold(float db) noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    float thresholdDb_ = 1.0f;  // out of range, so the first call always applies
    float openLevel_ = 0.0f;
    float closeLevel_ = 0.0f;
    bool enabled_ = false;

    float envelopeDecay_ = 0.0f;
    float attack_ = 0.0f;
    float release_ = 0.0f;
    int holdSamples_ = 0;

    float envelope_ = 0.0f;
    float gain_ = 0.0f;
    int hold_ = 0;
    bool open_ = false;
};

}  // namespace ampie
