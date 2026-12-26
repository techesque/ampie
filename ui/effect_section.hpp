// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The part of the window that belongs to one effect: its switch, name and controls.
#pragma once

#include "ui/choice_box.hpp"
#include "ui/knob.hpp"
#include "ui/slider.hpp"

#include <gtkmm.h>

#include <memory>
#include <optional>
#include <vector>

namespace ampie {

/// Which controls an effect has, and how each is shown.
struct EffectSpec {
    ParamId onOff;  // its label is the name of the effect
    const char* tooltip;
    std::optional<ParamId> mode;
    std::vector<ParamId> sliders;
    std::vector<ParamId> knobs;
};

class EffectSection : public Gtk::Box {
public:
    /// The parameters must outlive the section.
    EffectSection(const EffectSpec& spec, ParamBank& params);

    /// Shows the current values, for when something else has set them.
    void showControls();
    /// To be called now and then: a ChoiceBox needs its choice confirmed.
    void showMode();

private:
    ParamBank& params_;
    const ParamId onOff_;
    const std::optional<ParamId> mode_;
    bool updating_ = false;  // while the switch is set by the program

    Gtk::Box header_{Gtk::Orientation::HORIZONTAL, 10};
    Gtk::Switch switch_;
    Gtk::Label title_;
    Gtk::Box controls_{Gtk::Orientation::HORIZONTAL, 6};  // greyed out while the effect is off
    Gtk::Box modeBox_{Gtk::Orientation::VERTICAL, 4};
    Gtk::Label modeCaption_;
    ChoiceBox modeChoice_{"", ""};
    Gtk::Box sliderBox_{Gtk::Orientation::VERTICAL, 2};
    std::vector<std::unique_ptr<Slider>> sliders_;
    std::vector<std::unique_ptr<Knob>> knobs_;
};

}  // namespace ampie
