// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs a per-sample function at 4x the session rate.
#pragma once

#include "dsp/halfband.hpp"

namespace ampie {

/// `none` exists so that tests can measure what oversampling buys.
enum class Oversampling { none = 1, x4 = 4 };

class Oversampler {
public:
    /// Not for the audio thread.
    void prepare(Oversampling mode)
    {
        mode_ = mode;
        // Outer stage (1x <-> 2x): flat to 0.44 of the session rate, i.e. over
        // 20 kHz at 48 kHz. Only content above that can fold.
        outer_.setDesign(designHalfband(90.0, 0.06));
        // Inner stage (2x <-> 4x): only has to protect the lowest quarter.
        inner_.setDesign(designHalfband(90.0, 0.25));
    }
    void reset() noexcept
    {
        outer_.reset();
        inner_.reset();
    }

    int factor() const noexcept { return static_cast<int>(mode_); }

    template <class Fn>
    double process(double x, Fn&& fn) noexcept
    {
        if (mode_ == Oversampling::none)
            return fn(x);

        double two[2];
        outer_.up(x, two);
        for (double& half : two) {
            double four[2];
            inner_.up(half, four);
            four[0] = fn(four[0]);
            four[1] = fn(four[1]);
            half = inner_.down(four);
        }
        return outer_.down(two);
    }

private:
    Oversampling mode_ = Oversampling::x4;
    Halfband2x outer_;
    Halfband2x inner_;
};

}  // namespace ampie
