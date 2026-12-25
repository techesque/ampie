// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/message_bar.hpp"

namespace ampie {

MessageBar::MessageBar(const Glib::ustring& buttonText) : box_(Gtk::Orientation::HORIZONTAL, 10), button_(buttonText)
{
    box_.add_css_class("message");
    icon_.set_from_icon_name("dialog-warning-symbolic");
    label_.set_wrap(true);
    label_.set_wrap_mode(Pango::WrapMode::WORD_CHAR);  // file names can be long
    label_.set_xalign(0.0f);
    label_.set_hexpand(true);
    label_.set_selectable(true);
    label_.set_focusable(false);
    button_.set_valign(Gtk::Align::CENTER);
    box_.append(icon_);
    box_.append(label_);
    box_.append(button_);
    set_child(box_);
}

void MessageBar::show(const Glib::ustring& message)
{
    if (message == message_)
        return;
    message_ = message;
    if (!message.empty()) {  // otherwise keep the text while the strip closes
        label_.set_text(message);
        announce(message, Gtk::Accessible::AnnouncementPriority::MEDIUM);
    }
    set_reveal_child(!message.empty());
}

}  // namespace ampie
