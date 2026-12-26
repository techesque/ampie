// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// What a slider does with its input, apart from any widget, so that it can be tested
// without a display.
#pragma once

#include "ui/knob_model.hpp"

namespace ampie {

/// Like KnobModel, with values in steps of 0.1, but times are spread logarithmically:
/// from 1 to 10 ms takes as much room as from 10 to 100 ms.
class SliderModel {
public:
    explicit SliderModel(const ParamInfo& info) : model_(info) {}

    const ParamInfo& info() const { return model_.info(); }
    float value() const { return model_.value(); }
    /// 0 at the left end, 1 at the right.
    double position() const;

    /// Clamped to the range; ignored unless finite.
    void set(double value) { model_.set(value); }
    void setPosition(double position);
    void reset() { model_.reset(); }

    /// Arrow keys: 1 dB, or one fortieth of the way for times. Fine steps are a tenth
    /// of a dB, or a fifth of the usual step.
    void step(double count, bool fine);
    /// Page keys.
    void page(double count) { step(count * 5.0, false); }

private:
    bool logarithmic() const { return info().unit == "ms"; }

    KnobModel model_;
};

}  // namespace ampie
