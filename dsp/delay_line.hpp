// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A delay line with whole, linear and cubic reading.
#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <vector>

namespace ampie {

/// A delay of 0 is the sample written last. What was written before the last
/// reset reads as silence.
class DelayLine {
public:
    /// Allocates. `longest` is the longest delay that will be read, in samples.
    void prepare(double longest)
    {
        // Interpolation reads up to two samples further back.
        const auto needed = static_cast<std::size_t>(std::ceil(longest)) + 3;
        buffer_.assign(std::bit_ceil(needed), 0.0f);
        mask_ = buffer_.size() - 1;
        reset();
    }

    /// Takes the same short time whatever the length, because it only forgets how
    /// much has been written. Clearing a long line would hold up the audio thread.
    void reset() noexcept { filled_ = 0; }

    void write(float x) noexcept
    {
        position_ = (position_ + 1) & mask_;
        buffer_[position_] = x;
        if (filled_ <= mask_)
            ++filled_;
    }

    float read(std::size_t delay) const noexcept
    {
        return delay < filled_ ? buffer_[(position_ - delay) & mask_] : 0.0f;
    }

    /// Never louder than the samples it lies between, which makes it the one to
    /// use inside a feedback loop. `delay` must not be negative.
    float readLinear(double delay) const noexcept
    {
        const auto whole = static_cast<std::size_t>(delay);
        const auto t = static_cast<float>(delay - static_cast<double>(whole));
        const float a = read(whole);
        return a + t * (read(whole + 1) - a);
    }

    /// Catmull-Rom interpolation. It loses less treble than the linear kind while
    /// the delay moves. `delay` must be at least 1.
    float readCubic(double delay) const noexcept
    {
        const auto whole = static_cast<std::size_t>(delay);
        const auto t = static_cast<float>(delay - static_cast<double>(whole));
        const float before = read(whole - 1);
        const float a = read(whole);
        const float b = read(whole + 1);
        const float after = read(whole + 2);
        const float c1 = 0.5f * (b - before);
        const float c2 = before - 2.5f * a + 2.0f * b - 0.5f * after;
        const float c3 = 0.5f * (after - before) + 1.5f * (a - b);
        return ((c3 * t + c2) * t + c1) * t + a;
    }

private:
    std::vector<float> buffer_ = std::vector<float>(1, 0.0f);
    std::size_t mask_ = 0;
    std::size_t position_ = 0;
    std::size_t filled_ = 0;
};

}  // namespace ampie
