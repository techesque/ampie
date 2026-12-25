// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// A drop-down list that follows a changing set of choices.
#pragma once

#include "ui/display_text.hpp"

#include <gtkmm.h>

namespace ampie {

class ChoiceBox : public Gtk::DropDown {
public:
    /// `emptyText` is shown, greyed out, when there is nothing to choose, and
    /// `noneText` when there is, but nothing has been chosen.
    ChoiceBox(const Glib::ustring& emptyText, const Glib::ustring& noneText);

    /// Does nothing if nothing has changed, so an open list stays open.
    void show(const Choices& choices);
    /// Undoes a choice that has come to nothing. Not from signal_chosen().
    void showAgain();
    const Choices& choices() const { return choices_; }

    /// The user has chosen an item, given by its position.
    sigc::signal<void(std::size_t)>& signal_chosen() { return chosen_; }

private:
    Glib::ustring emptyText_;
    Glib::ustring noneText_;
    Choices choices_;
    bool updating_ = false;
    sigc::signal<void(std::size_t)> chosen_;
};

}  // namespace ampie
