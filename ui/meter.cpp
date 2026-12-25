// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/meter.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace ampie {

namespace {
constexpr double kSegmentHeight = 5.0;
constexpr double kScaleWidth = 22.0;
constexpr double kMargin = 6.0;  // room for half a line of scale text
}  // namespace

Meter::Meter(const Glib::ustring& name, const Glib::ustring& warning, float warnAt, const Glib::ustring& tooltip)
    : Gtk::Box(Gtk::Orientation::VERTICAL, 6), ballistics_(warnAt)
{
    add_css_class("meter");
    set_tooltip_text(tooltip);
    light_.set_text(warning);
    light_.add_css_class("light");
    bar_.set_content_width(44);
    bar_.set_content_height(120);
    bar_.set_vexpand(true);
    bar_.set_draw_func(sigc::mem_fun(*this, &Meter::draw));
    name_.set_text(name);
    name_.add_css_class("meter-name");
    append(light_);
    append(bar_);
    append(name_);
}

void Meter::update(float peak, double seconds)
{
    ballistics_.update(peak, seconds);
    if (ballistics_.warning() != light_.has_css_class("lit")) {
        if (ballistics_.warning())
            light_.add_css_class("lit");
        else
            light_.remove_css_class("lit");
    }
    const int level = static_cast<int>(std::lround(ballistics_.levelDb() * 10.0));
    const int maximum = static_cast<int>(std::lround(ballistics_.maximumDb() * 10.0));
    if (level != drawnLevel_ || maximum != drawnMaximum_) {
        drawnLevel_ = level;
        drawnMaximum_ = maximum;
        bar_.queue_draw();
    }
}

/// The CSS `color` of the meter is used for the scale.
void Meter::draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) const
{
    const double span = height - 2.0 * kMargin;
    const auto yOf = [&](double db) { return kMargin + span * db / MeterBallistics::kFloorDb; };
    const double barWidth = width - kScaleWidth;

    cr->set_source_rgb(0.04, 0.04, 0.04);
    cr->rectangle(0.0, kMargin - 2.0, barWidth, span + 4.0);
    cr->fill();

    const double levelY = yOf(ballistics_.levelDb());
    const double maximumY = yOf(ballistics_.maximumDb());
    for (double y = height - kMargin - kSegmentHeight; y >= kMargin; y -= kSegmentHeight) {
        const double middle = y + kSegmentHeight / 2.0;
        const double db = (middle - kMargin) / span * MeterBallistics::kFloorDb;
        const bool isMaximum = ballistics_.maximumDb() > MeterBallistics::kFloorDb &&
                               std::fabs(middle - maximumY) <= kSegmentHeight / 2.0;
        const double alpha = middle >= levelY || isMaximum ? 1.0 : 0.14;
        if (db > -3.0)
            cr->set_source_rgba(0.95, 0.27, 0.20, alpha);
        else if (db > -12.0)
            cr->set_source_rgba(0.96, 0.75, 0.22, alpha);
        else
            cr->set_source_rgba(0.38, 0.78, 0.36, alpha);
        cr->rectangle(2.0, y + 0.5, barWidth - 4.0, kSegmentHeight - 1.0);
        cr->fill();
    }

    const Gdk::RGBA color = bar_.get_color();
    cr->set_source_rgba(color.get_red(), color.get_green(), color.get_blue(), color.get_alpha());
    const auto layout = const_cast<Gtk::DrawingArea&>(bar_).create_pango_layout("");
    for (const int db : {0, -12, -24, -36, -48, -60}) {
        layout->set_text(std::to_string(-db));
        int textWidth = 0;
        int textHeight = 0;
        layout->get_pixel_size(textWidth, textHeight);
        cr->move_to(width - textWidth, yOf(db) - textHeight / 2.0);
        layout->show_in_cairo_context(cr);
    }
}

}  // namespace ampie
