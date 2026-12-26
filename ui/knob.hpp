// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A rotary control for one parameter, with its name above and its value below.
#pragma once

#include "ui/knob_model.hpp"

#include <glibmm/extraclassinit.h>
#include <gtkmm.h>

namespace ampie {

/// Implements GtkAccessibleRange, which gtkmm does not wrap. Without it, screen
/// readers could neither read nor change the value.
class AccessibleRange : public Glib::Interface {
public:
    virtual void setFromAccessibility(double value) = 0;

protected:
    AccessibleRange();
};

/// Sets what GTK fixes per widget class: the CSS node name and accessible role.
class KnobClassInit : public Glib::ExtraClassInit {
protected:
    KnobClassInit();
};

/// Drag up or down, scroll, or use the keyboard: arrows, Page Up/Down, Home, End,
/// and Backspace or Delete to reset. Shift is for fine adjustment, and a double
/// click resets.
///
/// Not a Gtk::Box, because that passes the focus on to its children instead of
/// taking it, so the Tab key would skip the knobs.
class Knob : public AccessibleRange, public KnobClassInit, public Gtk::Widget {
public:
    /// `accessibleName` is what screen readers say, for a label that is not clear
    /// without its surroundings.
    explicit Knob(const ParamInfo& info, const Glib::ustring& accessibleName = {}, int dialSize = 72);
    ~Knob() override;

    const ParamInfo& info() const { return model_.info(); }
    float value() const { return model_.value(); }
    /// Shows a value without emitting signal_changed().
    void setValue(float value);

    /// The user has moved the knob.
    sigc::signal<void(float)>& signal_changed() { return changed_; }

    void setFromAccessibility(double value) override;

private:
    template <typename Change>
    void edit(Change change);
    void showValue();
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) const;
    void addPointerControls();
    void addKeyboardControls();
    bool onKey(guint key, Gdk::ModifierType state);
    bool onScroll(double dx, double dy);

    KnobModel model_;
    sigc::signal<void(float)> changed_;

    Gtk::Label name_;
    Gtk::DrawingArea dial_;
    Gtk::Label valueLabel_;

    Glib::RefPtr<Gtk::GestureDrag> drag_;
    Glib::RefPtr<Gtk::EventControllerScroll> scroll_;
    double dragY_ = 0.0;
    // The second press of a double click also begins a drag, which must not move
    // the knob away from the value it was just reset to.
    bool ignoreDrag_ = false;
};

}  // namespace ampie
