// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Trapezoidal-integrated (TPT) one-pole and state-variable filters. Unlike
// direct-form biquads these stay well behaved while coefficients are moving.
// State is double precision: it costs nothing in scalar code and avoids noise
// from low corner frequencies at oversampled rates.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampie {

/// Pre-warped integrator gain, with the corner kept safely below Nyquist.
inline double warpFrequency(double hz, double sampleRate) noexcept
{
    return std::tan(std::numbers::pi * std::clamp(hz / sampleRate, 1e-6, 0.47));
}

class OnePole {
public:
    void setFrequency(double hz, double sampleRate) noexcept
    {
        const double g = warpFrequency(hz, sampleRate);
        g_ = g / (1.0 + g);
    }
    void reset() noexcept { s_ = 0.0; }

    double lowpass(double x) noexcept
    {
        const double v = (x - s_) * g_;
        const double lp = v + s_;
        s_ = lp + v;
        return lp;
    }
    double highpass(double x) noexcept { return x - lowpass(x); }

private:
    double g_ = 0.0;
    double s_ = 0.0;
};

class Svf {
public:
    void setLowpass(double hz, double q, double sampleRate) noexcept
    {
        set(warpFrequency(hz, sampleRate), 1.0 / q, 0.0, 0.0, 1.0);
    }
    void setHighpass(double hz, double q, double sampleRate) noexcept
    {
        set(warpFrequency(hz, sampleRate), 1.0 / q, 1.0, -1.0 / q, -1.0);
    }
    void setBell(double hz, double q, double db, double sampleRate) noexcept
    {
        const double a = std::pow(10.0, db / 40.0);
        const double k = 1.0 / (q * a);
        set(warpFrequency(hz, sampleRate), k, 1.0, k * (a * a - 1.0), 0.0);
    }
    void setLowShelf(double hz, double q, double db, double sampleRate) noexcept
    {
        const double a = std::pow(10.0, db / 40.0);
        const double k = 1.0 / q;
        set(warpFrequency(hz, sampleRate) / std::sqrt(a), k, 1.0, k * (a - 1.0), a * a - 1.0);
    }
    void setHighShelf(double hz, double q, double db, double sampleRate) noexcept
    {
        const double a = std::pow(10.0, db / 40.0);
        const double k = 1.0 / q;
        set(warpFrequency(hz, sampleRate) * std::sqrt(a), k, a * a, k * (1.0 - a) * a, 1.0 - a * a);
    }

    void reset() noexcept { ic1_ = ic2_ = 0.0; }

    double process(double x) noexcept
    {
        const double v3 = x - ic2_;
        const double v1 = a1_ * ic1_ + a2_ * v3;
        const double v2 = ic2_ + a2_ * ic1_ + a3_ * v3;
        ic1_ = 2.0 * v1 - ic1_;
        ic2_ = 2.0 * v2 - ic2_;
        return m0_ * x + m1_ * v1 + m2_ * v2;
    }

private:
    void set(double g, double k, double m0, double m1, double m2) noexcept
    {
        a1_ = 1.0 / (1.0 + g * (g + k));
        a2_ = g * a1_;
        a3_ = g * a2_;
        m0_ = m0;
        m1_ = m1;
        m2_ = m2;
    }

    double a1_ = 1.0, a2_ = 0.0, a3_ = 0.0;
    double m0_ = 1.0, m1_ = 0.0, m2_ = 0.0;
    double ic1_ = 0.0, ic2_ = 0.0;
};

}  // namespace ampie
