// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// How a peak meter moves: up at once, down slowly, with a line that marks the
// recent maximum and a warning light that stays on long enough to be noticed.
#pragma once

namespace ampie {

class MeterBallistics {
public:
    static constexpr double kFloorDb = -60.0;

    /// The light comes on when a peak reaches `warnAt`, as a linear level.
    explicit MeterBallistics(float warnAt) : warnAt_(warnAt) {}

    /// `peak` is the highest linear level of the last `seconds`.
    void update(float peak, double seconds);

    double levelDb() const { return level_; }
    double maximumDb() const { return maximum_; }
    bool warning() const { return warningLeft_ > 0.0; }

private:
    float warnAt_;
    double level_ = kFloorDb;
    double maximum_ = kFloorDb;
    double maximumAge_ = 0.0;
    double warningLeft_ = 0.0;
};

}  // namespace ampie
