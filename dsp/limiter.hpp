// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Zero-latency safety limiter. The gain drops instantly and recovers slowly, so
// no sample can exceed the ceiling. This is a safeguard, not a loudness tool.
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

    void process(float* buffer, std::size_t n) noexcept
    {
        for (std::size_t i = 0; i < n; ++i) {
            envelope_ = std::max(std::fabs(buffer[i]), envelope_ * release_);
            if (envelope_ > kCeiling)
                buffer[i] = std::clamp(buffer[i] * (kCeiling / envelope_), -kCeiling, kCeiling);
        }
    }

private:
    float release_ = 0.0f;
    float envelope_ = 0.0f;
};

}  // namespace ampie
