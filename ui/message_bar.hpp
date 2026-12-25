// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A strip that slides open to show a problem, with one button.
#pragma once

#include <gtkmm.h>

namespace ampie {

class MessageBar : public Gtk::Revealer {
public:
    explicit MessageBar(const Glib::ustring& buttonText);

    /// An empty message closes the strip.
    void show(const Glib::ustring& message);
    Gtk::Button& button() { return button_; }

private:
    Glib::ustring message_;
    Gtk::Box box_;
    Gtk::Image icon_;
    Gtk::Label label_;
    Gtk::Button button_;
};

}  // namespace ampie
