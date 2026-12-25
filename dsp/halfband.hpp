// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Polyphase IIR half-band filters (elliptic, built from two all-pass chains)
// and a 2x resampler pair. Chosen over linear-phase FIR because the delay is a
// few samples rather than tens, which matters when playing live.
#pragma once

#include <array>
#include <cstddef>

namespace ampie {

inline constexpr std::size_t kMaxHalfbandCoefs = 12;

struct HalfbandDesign {
    std::array<double, kMaxHalfbandCoefs> coefs{};
    std::size_t count = 0;
};

/// `transition` is the width of the transition band, centred on a quarter of
/// the high sample rate, as a fraction of that rate (0 < transition < 0.5).
/// Not for the audio thread.
HalfbandDesign designHalfband(double attenuationDb, double transition);

/// The two parallel all-pass chains.
class HalfbandPaths {
public:
    void setDesign(const HalfbandDesign& design) noexcept
    {
        design_ = design;
        reset();
    }
    void reset() noexcept
    {
        x_.fill(0.0);
        y_.fill(0.0);
    }

    double pathA(double x) noexcept { return run(x, 0); }
    double pathB(double x) noexcept { return run(x, 1); }

private:
    double run(double x, std::size_t first) noexcept
    {
        for (std::size_t i = first; i < design_.count; i += 2) {
            const double y = design_.coefs[i] * (x - y_[i]) + x_[i];
            x_[i] = x;
            y_[i] = y;
            x = y;
        }
        return x;
    }

    HalfbandDesign design_;
    std::array<double, kMaxHalfbandCoefs> x_{};
    std::array<double, kMaxHalfbandCoefs> y_{};
};

class Halfband2x {
public:
    void setDesign(const HalfbandDesign& design) noexcept
    {
        up_.setDesign(design);
        down_.setDesign(design);
    }
    void reset() noexcept
    {
        up_.reset();
        down_.reset();
    }

    /// One low-rate sample in, two high-rate samples out.
    void up(double x, double* out) noexcept
    {
        out[0] = up_.pathA(x);
        out[1] = up_.pathB(x);
    }
    /// Two high-rate samples in, one low-rate sample out.
    double down(const double* in) noexcept
    {
        return 0.5 * (down_.pathA(in[1]) + down_.pathB(in[0]));
    }

private:
    HalfbandPaths up_;
    HalfbandPaths down_;
};

}  // namespace ampie
