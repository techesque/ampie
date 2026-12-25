// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/halfband.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampie {

// Design method: R. A. Valenzuela and A. G. Constantinides, "Digital signal
// processing schemes for efficient interpolation and decimation", IEE Proc. G,
// 1983. The series below are the rapidly converging elliptic theta functions.
HalfbandDesign designHalfband(double attenuationDb, double transition)
{
    using std::numbers::pi;

    double k = std::tan((1.0 - 2.0 * transition) * pi / 4.0);
    k *= k;
    const double root = std::pow(1.0 - k * k, 0.25);
    const double e = 0.5 * (1.0 - root) / (1.0 + root);
    const double e4 = e * e * e * e;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));

    const double power = std::pow(10.0, -attenuationDb / 10.0);
    const double a = power / (1.0 - power);
    int order = static_cast<int>(std::ceil(std::log(a * a / 16.0) / std::log(q)));
    order |= 1;  // must be odd
    order = std::clamp(order, 3, static_cast<int>(2 * kMaxHalfbandCoefs + 1));

    HalfbandDesign design;
    design.count = static_cast<std::size_t>((order - 1) / 2);

    for (std::size_t index = 0; index < design.count; ++index) {
        const double angle = static_cast<double>(index + 1) * pi / order;
        double num = 0.0;
        double den = 0.5;
        double sign = 1.0;
        for (int i = 0; i < 12; ++i) {
            num += sign * std::pow(q, i * (i + 1)) * std::sin((2 * i + 1) * angle);
            sign = -sign;
            den += sign * std::pow(q, (i + 1) * (i + 1)) * std::cos(2 * (i + 1) * angle);
        }
        const double w = num * std::pow(q, 0.25) / den;
        const double w2 = w * w;
        const double x = std::sqrt((1.0 - w2 * k) * (1.0 - w2 / k)) / (1.0 + w2);
        design.coefs[index] = (1.0 - x) / (1.0 + x);
    }
    return design;
}

}  // namespace ampie
