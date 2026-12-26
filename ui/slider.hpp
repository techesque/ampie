// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A horizontal slider for one parameter, with its name before it and its value after.
#pragma once

#include "ui/slider_model.hpp"

#include <gtkmm.h>

namespace ampie {

/// The same keys as for a Knob work here.
class Slider : public Gtk::Box {
public:
    /// `accessibleName` is what screen readers say, for a label that is not clear
    /// without its surroundings.
    Slider(const ParamInfo& info, const Glib::ustring& accessibleName);

    const ParamInfo& info() const { return model_.info(); }
    float value() const { return model_.value(); }
    /// Shows a value without emitting signal_changed().
    void setValue(float value);

    /// The user has moved the slider.
    sigc::signal<void(float)>& signal_changed() { return changed_; }

private:
    /// `move` puts the handle where the value is. Not while the user is holding it.
    void showValue(bool move);
    bool onKey(guint key, Gdk::ModifierType state);

    SliderModel model_;
    sigc::signal<void(float)> changed_;
    bool updating_ = false;

    Gtk::Label name_;
    Gtk::Scale scale_;  // from 0 to 1, whatever the parameter's range
    Gtk::Label valueLabel_;
};

}  // namespace ampie
