// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// What a knob does with its input, apart from any widget, so that it can be
// tested without a display.
#pragma once

#include "dsp/params.hpp"

namespace ampie {

/// Values are shown and handed out in steps of 0.1. Movements smaller than that
/// add up, so a slow drag or a smooth-scrolling touchpad is not lost.
class KnobModel {
public:
    explicit KnobModel(const ParamInfo& info) : info_(&info), exact_(info.def) {}

    const ParamInfo& info() const { return *info_; }
    float value() const;
    /// 0 at the minimum, 1 at the maximum.
    double position() const;

    /// Clamped to the range; ignored unless finite.
    void set(double value);
    void reset() { set(info_->def); }

    /// Scroll wheel and arrow keys: 1 dB or half a unit, or 0.1 when fine.
    void step(double count, bool fine);
    /// Page keys.
    void page(double count) { step(count * 5.0, false); }
    /// The full range takes 200 pixels, or ten times as many when fine.
    void drag(double pixelsUp, bool fine);

private:
    const ParamInfo* info_;
    double exact_;
};

}  // namespace ampie
