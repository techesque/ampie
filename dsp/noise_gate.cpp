// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/noise_gate.hpp"

#include "dsp/common.hpp"
#include "dsp/params.hpp"

#include <algorithm>
#include <cmath>

namespace ampie {

namespace {
// The envelope has to bridge the gap between peaks of a low E (about 6 ms
// between rectified peaks) without falling through the hysteresis.
constexpr double kEnvelopeSeconds = 0.020;
constexpr double kAttackSeconds = 0.0007;
constexpr double kHoldSeconds = 0.040;
constexpr double kReleaseSeconds = 0.050;
}  // namespace

void NoiseGate::prepare(double sampleRate)
{
    envelopeDecay_ = static_cast<float>(std::exp(-1.0 / (kEnvelopeSeconds * sampleRate)));
    attack_ = static_cast<float>(1.0 - std::exp(-1.0 / (kAttackSeconds * sampleRate)));
    release_ = static_cast<float>(1.0 - std::exp(-1.0 / (kReleaseSeconds * sampleRate)));
    holdSamples_ = static_cast<int>(kHoldSeconds * sampleRate);
    reset();
}

void NoiseGate::reset() noexcept
{
    envelope_ = 0.0f;
    gain_ = 0.0f;
    hold_ = 0;
    open_ = false;
}

void NoiseGate::setThreshold(float db) noexcept
{
    if (db == thresholdDb_)
        return;
    thresholdDb_ = db;
    enabled_ = db > paramInfo(ParamId::gate).min;
    openLevel_ = dbToGain(db);
    closeLevel_ = dbToGain(db - kHysteresisDb);
}

void NoiseGate::process(float* buffer, std::size_t n) noexcept
{
    for (std::size_t i = 0; i < n; ++i) {
        envelope_ = std::max(std::fabs(buffer[i]), envelope_ * envelopeDecay_);

        if (envelope_ >= (open_ ? closeLevel_ : openLevel_)) {
            open_ = true;
            hold_ = holdSamples_;
        } else if (hold_ > 0) {
            --hold_;
        } else {
            open_ = false;
        }

        if (open_ || !enabled_) {
            gain_ += attack_ * (1.0f - gain_);
        } else {
            gain_ -= release_ * gain_;
            if (gain_ < 1e-5f)
                gain_ = 0.0f;
        }
        buffer[i] *= gain_;
    }
}

}  // namespace ampie
