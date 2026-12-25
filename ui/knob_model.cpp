// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/knob_model.hpp"

#include <algorithm>
#include <cmath>

namespace ampie {

namespace {
constexpr double kResolution = 0.1;
constexpr double kPixelsForRange = 200.0;
}  // namespace

float KnobModel::value() const
{
    // Adding zero turns -0 into 0, which would be shown as "-0.0".
    return static_cast<float>(std::round(exact_ / kResolution) / 10.0 + 0.0);
}

double KnobModel::position() const { return (exact_ - info_->min) / (info_->max - info_->min); }

void KnobModel::set(double value)
{
    if (std::isfinite(value))
        exact_ = std::clamp(value, static_cast<double>(info_->min), static_cast<double>(info_->max));
}

void KnobModel::step(double count, bool fine)
{
    const double coarse = info_->unit == "dB" ? 1.0 : 0.5;
    set(exact_ + count * (fine ? kResolution : coarse));
}

void KnobModel::drag(double pixelsUp, bool fine)
{
    set(exact_ + pixelsUp * (info_->max - info_->min) / kPixelsForRange * (fine ? 0.1 : 1.0));
}

}  // namespace ampie
