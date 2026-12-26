// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/slider.hpp"

#include "ui/control_keys.hpp"
#include "ui/display_text.hpp"

namespace ampie {

namespace {
void setAccessibleText(Gtk::Widget& widget, Gtk::Accessible::Property property, const Glib::ustring& text)
{
    Glib::Value<Glib::ustring> value;
    value.init(Glib::Value<Glib::ustring>::value_type());
    value.set(text);
    widget.update_property(property, value);
}
}  // namespace

Slider::Slider(const ParamInfo& info, const Glib::ustring& accessibleName)
    : Gtk::Box(Gtk::Orientation::HORIZONTAL, 6), model_(info)
{
    name_.set_text(std::string(info.label));
    name_.add_css_class("knob-name");
    name_.set_xalign(0.0f);
    name_.set_width_chars(9);  // so that sliders below each other line up

    scale_.set_name("slider-" + std::string(info.key));
    scale_.set_range(0.0, 1.0);
    scale_.set_increments(1.0 / 40.0, 1.0 / 8.0);  // for the scroll wheel
    scale_.set_draw_value(false);
    scale_.set_hexpand(true);
    scale_.set_size_request(110, -1);
    scale_.set_tooltip_text("Drag or scroll. With the keyboard, use the arrow keys, Shift for fine steps, and Delete "
                            "to reset.");
    setAccessibleText(scale_, Gtk::Accessible::Property::LABEL, accessibleName);
    // Also reports what the scroll wheel and screen readers do.
    scale_.signal_value_changed().connect([this] {
        if (updating_)
            return;
        const float before = model_.value();
        model_.setPosition(scale_.get_value());
        showValue(false);
        if (model_.value() != before)
            changed_.emit(model_.value());
    });
    // Ahead of the slider's own keys, which know no fine steps and no reset.
    const auto keys = Gtk::EventControllerKey::create();
    keys->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    keys->signal_key_pressed().connect(
        [this](guint key, guint, Gdk::ModifierType state) { return onKey(key, state); }, false);
    scale_.add_controller(keys);

    valueLabel_.add_css_class("knob-value");
    valueLabel_.set_xalign(1.0f);
    valueLabel_.set_width_chars(9);

    append(name_);
    append(scale_);
    append(valueLabel_);
    showValue(true);
}

void Slider::setValue(float value)
{
    model_.set(value);
    showValue(true);
}

void Slider::showValue(bool move)
{
    if (move) {
        updating_ = true;
        scale_.set_value(model_.position());
        updating_ = false;
    }
    const Glib::ustring text = valueText(info(), model_.value());
    valueLabel_.set_text(text);
    // The position alone would mean nothing to a screen reader.
    setAccessibleText(scale_, Gtk::Accessible::Property::VALUE_TEXT, text);
}

bool Slider::onKey(guint key, Gdk::ModifierType state)
{
    const float before = model_.value();
    if (!applyKey(model_, key, state))
        return false;
    showValue(true);
    if (model_.value() != before)
        changed_.emit(model_.value());
    return true;
}

}  // namespace ampie
