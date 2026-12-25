// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/knob.hpp"

#include "ui/display_text.hpp"

#include <glibmm/private/interface_p.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampie {

// --- Accessibility ----------------------------------------------------------

extern "C" {
static gboolean ampieSetCurrentValue(GtkAccessibleRange* self, double value)
{
    auto* range = dynamic_cast<AccessibleRange*>(Glib::ObjectBase::_get_current_wrapper(G_OBJECT(self)));
    if (!range)
        return FALSE;
    range->setFromAccessibility(value);
    return TRUE;
}

static void ampieRangeInit(void* interface, void*)
{
    static_cast<GtkAccessibleRangeInterface*>(interface)->set_current_value = ampieSetCurrentValue;
}

static void ampieKnobClassInit(void* klass, void*)
{
    gtk_widget_class_set_css_name(GTK_WIDGET_CLASS(klass), "knob");
    gtk_widget_class_set_accessible_role(GTK_WIDGET_CLASS(klass), GTK_ACCESSIBLE_ROLE_SLIDER);
    gtk_widget_class_set_layout_manager_type(GTK_WIDGET_CLASS(klass), GTK_TYPE_BOX_LAYOUT);
}
}

namespace {

class RangeClass : public Glib::Interface_Class {
public:
    const Glib::Interface_Class& init()
    {
        gtype_ = gtk_accessible_range_get_type();
        class_init_func_ = ampieRangeInit;
        return *this;
    }
};
RangeClass rangeClass;

template <typename T>
Glib::Value<T> boxed(const T& content)
{
    Glib::Value<T> value;
    value.init(Glib::Value<T>::value_type());
    value.set(content);
    return value;
}

bool has(Gdk::ModifierType state, Gdk::ModifierType modifier) { return (state & modifier) == modifier; }

}  // namespace

AccessibleRange::AccessibleRange() : Glib::Interface(rangeClass.init()) {}

KnobClassInit::KnobClassInit() : Glib::ExtraClassInit(ampieKnobClassInit) {}

// --- Knob -------------------------------------------------------------------

Knob::Knob(const ParamInfo& info)
    : Glib::ObjectBase("AmpieKnob"), model_(info)
{
    const auto layout = std::dynamic_pointer_cast<Gtk::BoxLayout>(get_layout_manager());
    layout->set_orientation(Gtk::Orientation::VERTICAL);
    layout->set_spacing(4);

    const Glib::ustring label(std::string(info.label));
    set_name("knob-" + std::string(info.key));
    set_focusable(true);
    set_valign(Gtk::Align::CENTER);
    set_tooltip_text("Drag up or down, or scroll. Hold Shift for fine steps. Double-click to reset.");

    name_.set_text(label);
    name_.add_css_class("knob-name");
    dial_.add_css_class("dial");
    dial_.set_content_width(72);
    dial_.set_content_height(72);
    dial_.set_draw_func(sigc::mem_fun(*this, &Knob::draw));
    valueLabel_.add_css_class("knob-value");
    valueLabel_.set_width_chars(8);
    for (Gtk::Widget* part : {static_cast<Gtk::Widget*>(&name_), static_cast<Gtk::Widget*>(&dial_),
                              static_cast<Gtk::Widget*>(&valueLabel_)})
        part->set_parent(*this);

    update_property(Gtk::Accessible::Property::LABEL, boxed(label));
    update_property(Gtk::Accessible::Property::VALUE_MIN, boxed(static_cast<double>(info.min)));
    update_property(Gtk::Accessible::Property::VALUE_MAX, boxed(static_cast<double>(info.max)));

    addPointerControls();
    addKeyboardControls();
    showValue();
}

Knob::~Knob()
{
    for (Gtk::Widget* part : {static_cast<Gtk::Widget*>(&name_), static_cast<Gtk::Widget*>(&dial_),
                              static_cast<Gtk::Widget*>(&valueLabel_)})
        part->unparent();
}

void Knob::setValue(float value)
{
    model_.set(value);
    showValue();
}

void Knob::setFromAccessibility(double value)
{
    edit([value](KnobModel& model) { model.set(value); });
}

template <typename Change>
void Knob::edit(Change change)
{
    const float before = model_.value();
    change(model_);
    if (model_.value() == before)
        return;
    showValue();
    changed_.emit(model_.value());
}

void Knob::showValue()
{
    const Glib::ustring text = valueText(info(), model_.value());
    valueLabel_.set_text(text);
    update_property(Gtk::Accessible::Property::VALUE_NOW, boxed(static_cast<double>(model_.value())));
    update_property(Gtk::Accessible::Property::VALUE_TEXT, boxed(text));
    dial_.queue_draw();
}

// --- Input ------------------------------------------------------------------

void Knob::addPointerControls()
{
    drag_ = Gtk::GestureDrag::create();
    drag_->signal_drag_begin().connect([this](double, double) {
        grab_focus();
        dragY_ = 0.0;
    });
    drag_->signal_drag_update().connect([this](double, double y) {
        // Relative to the last event, so that pressing Shift halfway does not
        // make the knob jump.
        const double up = dragY_ - y;
        dragY_ = y;
        const bool fine = has(drag_->get_current_event_state(), Gdk::ModifierType::SHIFT_MASK);
        if (!ignoreDrag_)
            edit([=](KnobModel& model) { model.drag(up, fine); });
    });
    drag_->signal_drag_end().connect([this](double, double) { ignoreDrag_ = false; });
    add_controller(drag_);

    const auto click = Gtk::GestureClick::create();
    click->signal_pressed().connect([this](int count, double, double) {
        if (count == 2) {
            ignoreDrag_ = true;
            edit([](KnobModel& model) { model.reset(); });
        }
    });
    add_controller(click);

    // Both axes, because some systems turn Shift and the wheel into a horizontal
    // scroll.
    scroll_ = Gtk::EventControllerScroll::create();
    scroll_->set_flags(Gtk::EventControllerScroll::Flags::BOTH_AXES);
    scroll_->signal_scroll().connect(sigc::mem_fun(*this, &Knob::onScroll), false);
    add_controller(scroll_);
}

void Knob::addKeyboardControls()
{
    const auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint key, guint, Gdk::ModifierType state) { return onKey(key, state); }, false);
    add_controller(keys);
}

bool Knob::onScroll(double dx, double dy)
{
    const bool fine = has(scroll_->get_current_event_state(), Gdk::ModifierType::SHIFT_MASK);
    const double down = dy == 0.0 && fine ? dx : dy;
    if (down == 0.0)
        return false;
    // Touchpads report pixels, wheels report clicks.
    constexpr double kPixelsPerStep = 15.0;
    const double steps = scroll_->get_unit() == Gdk::ScrollUnit::SURFACE ? down / kPixelsPerStep : down;
    edit([=](KnobModel& model) { model.step(-steps, fine); });
    return true;
}

bool Knob::onKey(guint key, Gdk::ModifierType state)
{
    if (has(state, Gdk::ModifierType::CONTROL_MASK) || has(state, Gdk::ModifierType::ALT_MASK))
        return false;
    const bool fine = has(state, Gdk::ModifierType::SHIFT_MASK);
    const auto change = [this](auto action) {
        edit(action);
        return true;
    };
    switch (key) {
    case GDK_KEY_Up:
    case GDK_KEY_KP_Up:
    case GDK_KEY_Right:
    case GDK_KEY_KP_Right:
        return change([=](KnobModel& model) { model.step(1.0, fine); });
    case GDK_KEY_Down:
    case GDK_KEY_KP_Down:
    case GDK_KEY_Left:
    case GDK_KEY_KP_Left:
        return change([=](KnobModel& model) { model.step(-1.0, fine); });
    case GDK_KEY_Page_Up:
    case GDK_KEY_KP_Page_Up:
        return change([](KnobModel& model) { model.page(1.0); });
    case GDK_KEY_Page_Down:
    case GDK_KEY_KP_Page_Down:
        return change([](KnobModel& model) { model.page(-1.0); });
    case GDK_KEY_Home:
    case GDK_KEY_KP_Home:
        return change([](KnobModel& model) { model.set(model.info().min); });
    case GDK_KEY_End:
    case GDK_KEY_KP_End:
        return change([](KnobModel& model) { model.set(model.info().max); });
    case GDK_KEY_BackSpace:
    case GDK_KEY_Delete:
    case GDK_KEY_KP_Delete:
        return change([](KnobModel& model) { model.reset(); });
    default:
        return false;
    }
}

// --- Drawing ----------------------------------------------------------------

/// The accent colour is the CSS `color` of the "dial" class.
void Knob::draw(const Cairo::RefPtr<Cairo::Context>& cr, int width, int height) const
{
    using std::numbers::pi;
    constexpr double kStart = 0.75 * pi;  // lower left, clockwise to the lower right
    constexpr double kSweep = 1.5 * pi;
    const Gdk::RGBA accent = dial_.get_color();
    const double radius = std::min(width, height) / 2.0 - 2.0;
    const double angle = kStart + kSweep * model_.position();
    if (radius <= 0.0)
        return;

    cr->translate(width / 2.0, height / 2.0);

    // Scale marks
    cr->set_line_width(1.5);
    cr->set_source_rgba(1.0, 1.0, 1.0, 0.35);
    for (int i = 0; i <= 10; ++i) {
        const double a = kStart + kSweep * i / 10.0;
        cr->move_to(std::cos(a) * radius * 0.94, std::sin(a) * radius * 0.94);
        cr->line_to(std::cos(a) * radius, std::sin(a) * radius);
    }
    cr->stroke();

    // Value ring
    const double ring = radius * 0.83;
    cr->set_line_width(radius * 0.1);
    cr->set_source_rgba(0.0, 0.0, 0.0, 0.55);
    cr->arc(0.0, 0.0, ring, kStart, kStart + kSweep);
    cr->stroke();
    if (model_.position() > 0.0) {
        cr->set_source_rgba(accent.get_red(), accent.get_green(), accent.get_blue(), accent.get_alpha());
        cr->arc(0.0, 0.0, ring, kStart, angle);
        cr->stroke();
    }

    // Cap, lit from above
    const double cap = radius * 0.69;
    const auto shade = Cairo::LinearGradient::create(0.0, -cap, 0.0, cap);
    shade->add_color_stop_rgb(0.0, 0.36, 0.35, 0.34);
    shade->add_color_stop_rgb(1.0, 0.10, 0.10, 0.10);
    cr->arc(0.0, 0.0, cap, 0.0, 2.0 * pi);
    cr->set_source(shade);
    cr->fill_preserve();
    cr->set_line_width(1.0);
    cr->set_source_rgba(0.0, 0.0, 0.0, 0.8);
    cr->stroke();
    const auto top = Cairo::LinearGradient::create(0.0, -cap, 0.0, cap);
    top->add_color_stop_rgb(0.0, 0.20, 0.195, 0.19);
    top->add_color_stop_rgb(1.0, 0.15, 0.145, 0.14);
    cr->arc(0.0, 0.0, cap * 0.84, 0.0, 2.0 * pi);
    cr->set_source(top);
    cr->fill();

    // Pointer
    cr->set_line_cap(Cairo::Context::LineCap::ROUND);
    cr->set_line_width(std::max(2.0, radius * 0.08));
    cr->set_source_rgb(0.96, 0.93, 0.86);
    cr->move_to(std::cos(angle) * cap * 0.4, std::sin(angle) * cap * 0.4);
    cr->line_to(std::cos(angle) * cap * 0.86, std::sin(angle) * cap * 0.86);
    cr->stroke();
}

}  // namespace ampie
