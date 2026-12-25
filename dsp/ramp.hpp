// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Fixed-duration linear ramp, used to smooth every control value.
#pragma once

#include <algorithm>
#include <cmath>

namespace ampie {

class LinearRamp {
public:
    /// Ramp duration, in calls to next().
    void setLength(double steps) noexcept { length_ = std::max(1, static_cast<int>(std::lround(steps))); }

    void snap(float value) noexcept
    {
        value_ = target_ = value;
        remaining_ = 0;
    }

    void setTarget(float target) noexcept
    {
        if (target == target_)
            return;
        target_ = target;
        remaining_ = length_;
        step_ = (target_ - value_) / static_cast<float>(length_);
    }

    /// Advance one step. Lands on the target exactly.
    float next() noexcept
    {
        if (remaining_ > 0) {
            --remaining_;
            value_ = remaining_ == 0 ? target_ : value_ + step_;
        }
        return value_;
    }

    float value() const noexcept { return value_; }
    float target() const noexcept { return target_; }
    bool moving() const noexcept { return remaining_ > 0; }

private:
    float value_ = 0.0f;
    float target_ = 0.0f;
    float step_ = 0.0f;
    int length_ = 1;
    int remaining_ = 0;
};

}  // namespace ampie
