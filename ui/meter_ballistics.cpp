// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/meter_ballistics.hpp"

#include <algorithm>
#include <cmath>

namespace ampie {

namespace {
constexpr double kFallDbPerSecond = 26.0;
constexpr double kMaximumHoldSeconds = 1.2;
constexpr double kWarningSeconds = 2.0;
}  // namespace

void MeterBallistics::update(float peak, double seconds)
{
    const double now = peak > 0.0f ? std::clamp(20.0 * std::log10(peak), kFloorDb, 0.0) : kFloorDb;
    const double fallen = kFallDbPerSecond * seconds;

    level_ = std::max({now, level_ - fallen, kFloorDb});
    maximumAge_ += seconds;
    if (now >= maximum_) {
        maximum_ = now;
        maximumAge_ = 0.0;
    } else if (maximumAge_ > kMaximumHoldSeconds) {
        maximum_ = std::max(level_, maximum_ - fallen);
    }
    warningLeft_ = peak >= warnAt_ ? kWarningSeconds : std::max(0.0, warningLeft_ - seconds);
}

}  // namespace ampie
