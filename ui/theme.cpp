// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/theme.hpp"

#include <gtkmm.h>

namespace ampie {

void loadTheme()
{
    const auto display = Gdk::Display::get_default();
    Gtk::Settings::get_for_display(display)->property_gtk_application_prefer_dark_theme() = true;
    const auto css = Gtk::CssProvider::create();
    css->load_from_resource("/org/ampie/style.css");
    Gtk::StyleProvider::add_provider_for_display(display, css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

}  // namespace ampie
