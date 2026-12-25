// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Memoryless asymmetric soft clipper.
#pragma once

#include <cmath>

namespace ampie {

/// Unity slope at the origin before bias. The positive side saturates at 1 and
/// the negative side at `negativeLimit`; the bias shifts the operating point,
/// which adds even harmonics at low level too. Zero in gives exactly zero out.
class AsymmetricShaper {
public:
    AsymmetricShaper() = default;
    AsymmetricShaper(float bias, float negativeLimit) noexcept
        : bias_(bias), limit_(negativeLimit), inverseLimit_(1.0f / negativeLimit)
    {
        offset_ = curve(bias_);
    }

    double operator()(double x) const noexcept { return curve(static_cast<float>(x) + bias_) - offset_; }

private:
    float curve(float u) const noexcept
    {
        const bool positive = u >= 0.0f;
        return (positive ? 1.0f : limit_) * std::tanh(u * (positive ? 1.0f : inverseLimit_));
    }

    float bias_ = 0.0f;
    float limit_ = 1.0f;
    float inverseLimit_ = 1.0f;
    float offset_ = 0.0f;
};

}  // namespace ampie
