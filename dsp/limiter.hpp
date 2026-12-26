// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Zero-latency safety limiter. The gain drops instantly and recovers slowly, so
// no sample can exceed the ceiling. This is a safeguard, not a loudness tool. Both sides
// get the same gain, because otherwise a loud sound would move to the other side.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ampie {

class SafetyLimiter {
public:
    /// -1 dBFS (sample peak).
    static constexpr float kCeiling = 0.8912509f;

    void prepare(double sampleRate)
    {
        release_ = static_cast<float>(std::exp(-1.0 / (0.08 * sampleRate)));
        reset();
    }
    void reset() noexcept { envelope_ = 0.0f; }

    /// Both may be the same buffer.
    void process(float* left, float* right, std::size_t n) noexcept
    {
        for (std::size_t i = 0; i < n; ++i) {
            const float l = left[i];
            const float r = right[i];
            envelope_ = std::max({std::fabs(l), std::fabs(r), envelope_ * release_});
            if (envelope_ > kCeiling) {
                left[i] = std::clamp(l * (kCeiling / envelope_), -kCeiling, kCeiling);
                right[i] = std::clamp(r * (kCeiling / envelope_), -kCeiling, kCeiling);
            }
        }
    }

private:
    float release_ = 0.0f;
    float envelope_ = 0.0f;
};

}  // namespace ampie
