// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/effect_section.hpp"

#include "ui/display_text.hpp"

namespace ampie {

namespace {
/// Smaller than those of the amplifier, so that all the effects fit into the window.
constexpr int kDialSize = 52;
}  // namespace

EffectSection::EffectSection(const EffectSpec& spec, ParamBank& params)
    : Gtk::Box(Gtk::Orientation::VERTICAL, 8), params_(params), onOff_(spec.onOff), mode_(spec.mode)
{
    const ParamInfo& onOff = paramInfo(spec.onOff);
    const std::string title(onOff.label);
    set_name("effect-" + std::string(onOff.key));
    add_css_class("effect");
    set_hexpand(true);

    switch_.set_name("switch-" + std::string(onOff.key));
    switch_.set_valign(Gtk::Align::CENTER);
    switch_.set_tooltip_text(spec.tooltip);
    switch_.property_active().signal_changed().connect([this] {
        controls_.set_sensitive(switch_.get_active());
        if (!updating_)
            params_.set(onOff_, switch_.get_active() ? 1.0f : 0.0f);
    });
    title_.set_text(title);
    title_.add_css_class("effect-name");
    title_.set_mnemonic_widget(switch_);  // also names the switch for screen readers
    header_.append(switch_);
    header_.append(title_);
    append(header_);

    controls_.add_css_class("effect-controls");
    controls_.set_vexpand(true);
    if (mode_) {
        modeCaption_.set_text(std::string(paramInfo(*mode_).label));
        modeCaption_.add_css_class("knob-name");
        modeCaption_.set_mnemonic_widget(modeChoice_);
        modeChoice_.set_name("mode-" + std::string(paramInfo(*mode_).key));
        modeChoice_.signal_chosen().connect([this](std::size_t i) { params_.set(*mode_, static_cast<float>(i)); });
        modeBox_.set_valign(Gtk::Align::CENTER);
        modeBox_.append(modeCaption_);
        modeBox_.append(modeChoice_);
        controls_.append(modeBox_);
    }
    if (!spec.sliders.empty()) {
        sliderBox_.set_valign(Gtk::Align::CENTER);
        sliderBox_.set_hexpand(true);
        for (const ParamId id : spec.sliders) {
            auto& slider = *sliders_.emplace_back(
                std::make_unique<Slider>(paramInfo(id), title + ": " + std::string(paramInfo(id).label)));
            slider.signal_changed().connect([this, id](float value) { params_.set(id, value); });
            sliderBox_.append(slider);
        }
        controls_.append(sliderBox_);
    }
    for (const ParamId id : spec.knobs) {
        // Several effects have a "Mix" or a "Decay", so the name of the effect is added.
        auto& knob = *knobs_.emplace_back(
            std::make_unique<Knob>(paramInfo(id), title + ": " + std::string(paramInfo(id).label), kDialSize));
        knob.set_hexpand(true);
        knob.signal_changed().connect([this, id](float value) { params_.set(id, value); });
        controls_.append(knob);
    }
    append(controls_);
    showControls();
}

void EffectSection::showControls()
{
    updating_ = true;
    switch_.set_active(params_.isOn(onOff_));
    updating_ = false;
    controls_.set_sensitive(switch_.get_active());
    for (const auto& slider : sliders_)
        slider->setValue(params_.get(slider->info().id));
    for (const auto& knob : knobs_)
        knob->setValue(params_.get(knob->info().id));
    showMode();
}

void EffectSection::showMode()
{
    if (mode_)
        modeChoice_.show(tremoloChoices(params_.isOn(*mode_)));
}

}  // namespace ampie
