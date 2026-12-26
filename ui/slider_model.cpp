// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/slider_model.hpp"

#include <algorithm>
#include <cmath>

namespace ampie {

double SliderModel::position() const
{
    const double linear = model_.position();
    if (!logarithmic())
        return linear;
    const double low = info().min;
    const double high = info().max;
    return std::log((low + linear * (high - low)) / low) / std::log(high / low);
}

void SliderModel::setPosition(double position)
{
    if (!std::isfinite(position))
        return;
    position = std::clamp(position, 0.0, 1.0);
    const double low = info().min;
    const double high = info().max;
    model_.set(logarithmic() ? low * std::pow(high / low, position) : low + position * (high - low));
}

void SliderModel::step(double count, bool fine)
{
    if (logarithmic())
        setPosition(position() + count / (fine ? 200.0 : 40.0));
    else
        model_.step(count, fine);
}

}  // namespace ampie
