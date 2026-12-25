// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/choice_box.hpp"

#include <vector>

namespace ampie {

namespace {

Glib::RefPtr<Gtk::ListItemFactory> labelFactory(bool shorten)
{
    const auto factory = Gtk::SignalListItemFactory::create();
    factory->signal_setup().connect([shorten](const Glib::RefPtr<Gtk::ListItem>& item) {
        auto* label = Gtk::make_managed<Gtk::Label>();
        label->set_xalign(0.0f);
        if (shorten)
            label->set_ellipsize(Pango::EllipsizeMode::END);
        item->set_child(*label);
    });
    factory->signal_bind().connect([](const Glib::RefPtr<Gtk::ListItem>& item) {
        const auto text = std::dynamic_pointer_cast<Gtk::StringObject>(item->get_item());
        auto* label = dynamic_cast<Gtk::Label*>(item->get_child());
        if (text && label)
            label->set_text(text->get_string());
    });
    return factory;
}

}  // namespace

ChoiceBox::ChoiceBox(const Glib::ustring& emptyText, const Glib::ustring& noneText)
    : emptyText_(emptyText), noneText_(noneText)
{
    // Long device names are cut off in the button, but not in the list.
    set_factory(labelFactory(true));
    set_list_factory(labelFactory(false));
    set_model(Gtk::StringList::create({emptyText_}));
    set_sensitive(false);
    property_selected().signal_changed().connect([this] {
        const auto position = get_selected();
        if (updating_ || position >= choices_.labels.size())
            return;
        // The next show() confirms the choice, or corrects it.
        chosen_.emit(position);
    });
}

void ChoiceBox::show(const Choices& choices)
{
    if (choices == choices_)
        return;
    updating_ = true;
    // GTK shows the first item if none is selected, and then does not let the
    // user choose it. So "nothing" is an item too, at the end.
    if (choices.labels != choices_.labels || choices.selected.has_value() != choices_.selected.has_value() ||
        choices.unselected != choices_.unselected) {
        std::vector<Glib::ustring> items(choices.labels.begin(), choices.labels.end());
        if (!choices.selected && !choices.unselected.empty())
            items.push_back(choices.unselected);
        else if (!choices.selected)
            items.push_back(items.empty() ? emptyText_ : noneText_);
        set_model(Gtk::StringList::create(items));
        set_sensitive(!choices.labels.empty());
    }
    choices_ = choices;
    updating_ = false;
    showAgain();
}

void ChoiceBox::showAgain()
{
    updating_ = true;
    set_selected(static_cast<guint>(choices_.selected.value_or(choices_.labels.size())));
    updating_ = false;
}

}  // namespace ampie
