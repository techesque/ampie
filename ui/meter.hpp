// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A vertical peak meter with a warning light above and its name below.
#pragma once

#include "ui/meter_ballistics.hpp"

#include <gtkmm.h>

namespace ampie {

class Meter : public Gtk::Box {
public:
    Meter(const Glib::ustring& name, const Glib::ustring& warning, float warnAt, const Glib::ustring& tooltip);

    /// `peak` is the highest linear level of the last `seconds`.
    void update(float peak, double seconds);

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) const;

    MeterBallistics ballistics_;
    int drawnLevel_ = 0;  // in tenths of a dB, to redraw only on a visible change
    int drawnMaximum_ = 0;

    Gtk::Label light_;
    Gtk::DrawingArea bar_;
    Gtk::Label name_;
};

}  // namespace ampie
