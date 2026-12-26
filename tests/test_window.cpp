// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the real window with the real engine, on a display server of its own
// (broadway, which draws nowhere) and against a private PipeWire server with
// simulated devices. Must be started through pw-jack.
// Arguments: gtk4-broadwayd, pipewire, the PipeWire server's config file, ampie.
#include "audio/audio_engine.hpp"
#include "tests/check.hpp"
#include "tests/fake_audio.hpp"
#include "tests/temp_dir.hpp"
#include "ui/main_window.hpp"
#include "ui/theme.hpp"

#include <gtkmm.h>
#include <sndfile.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <tuple>

using namespace ampie;
using namespace test;

namespace {

std::string broadwayPath;
std::string ampiePath;

/// Keeps the interface running until the condition holds.
bool uiEventually(const std::function<bool()>& condition)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    const auto context = Glib::MainContext::get_default();
    while (std::chrono::steady_clock::now() < end) {
        while (context->iteration(false)) {
        }
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

void uiRunFor(std::chrono::milliseconds time)
{
    const auto end = std::chrono::steady_clock::now() + time;
    uiEventually([&] { return std::chrono::steady_clock::now() >= end; });
}

class Broadway {
public:
    explicit Broadway(const std::filesystem::path& runtimeDir)
    {
        pid_ = fork();
        if (pid_ == 0) {
            const std::string web = (runtimeDir / "web.socket").string();  // instead of a TCP port
            execl(broadwayPath.c_str(), "gtk4-broadwayd", "--unixsocket", web.c_str(), ":7", nullptr);
            _exit(127);
        }
        if (!eventually([&] { return std::filesystem::exists(runtimeDir / "broadway8.socket"); }))
            throw std::runtime_error("the display server did not start");
        setenv("GDK_BACKEND", "broadway", 1);
        setenv("BROADWAY_DISPLAY", ":7", 1);
    }
    ~Broadway()
    {
        kill(pid_, SIGTERM);
        waitpid(pid_, nullptr, 0);
    }
    Broadway(const Broadway&) = delete;
    Broadway& operator=(const Broadway&) = delete;

private:
    pid_t pid_;
};

template <typename Kind = Gtk::Widget>
Kind* findIn(Gtk::Widget& parent, const Glib::ustring& name)
{
    if (parent.get_name() == name)
        return dynamic_cast<Kind*>(&parent);
    for (auto* child = parent.get_first_child(); child; child = child->get_next_sibling())
        if (auto* found = findIn<Kind>(*child, name))
            return found;
    return nullptr;
}

template <typename Kind = Gtk::Widget>
Kind& find(Gtk::Widget& parent, const char* name)
{
    if (auto* found = findIn<Kind>(parent, name))
        return *found;
    throw std::runtime_error("there is no widget \"" + std::string(name) + "\" of the expected kind");
}

template <typename Controller>
Glib::RefPtr<Controller> controllerOf(Gtk::Widget& widget)
{
    const auto all = widget.observe_controllers();
    for (guint i = 0; i < all->get_n_items(); ++i)
        if (auto found = std::dynamic_pointer_cast<Controller>(all->get_object(i)))
            return found;
    throw std::runtime_error("the widget has no such controller");
}

/// As if the key had been pressed while the widget has the focus.
bool press(Gtk::Widget& widget, guint key, GdkModifierType state = GDK_NO_MODIFIER_MASK)
{
    gboolean handled = FALSE;
    g_signal_emit_by_name(controllerOf<Gtk::EventControllerKey>(widget)->gobj(), "key-pressed", key, 0u, state,
                          &handled);
    return handled;
}

bool scroll(Gtk::Widget& widget, double dy)
{
    gboolean handled = FALSE;
    g_signal_emit_by_name(controllerOf<Gtk::EventControllerScroll>(widget)->gobj(), "scroll", 0.0, dy, &handled);
    return handled;
}

void click(Gtk::Button& button) { g_signal_emit_by_name(button.gobj(), "clicked"); }

void writeIr(const std::filesystem::path& path)
{
    SF_INFO info{};
    info.samplerate = 48000;
    info.channels = 1;
    info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
    const auto samples = noise(0.5, 2000);
    SNDFILE* file = sf_open(path.c_str(), SFM_WRITE, &info);
    sf_write_float(file, samples.data(), static_cast<sf_count_t>(samples.size()));
    sf_close(file);
}

/// What a screen reader says. Works because GTK_A11Y is "test".
bool isCalled(Gtk::Widget& widget, const char* name)
{
    char* problem =
        gtk_test_accessible_check_property(GTK_ACCESSIBLE(widget.gobj()), GTK_ACCESSIBLE_PROPERTY_LABEL, name);
    const bool ok = !problem;
    g_free(problem);
    return ok;
}

/// Those in the window, of the amplifier or of the effects. The effects have to be on.
void testKnobs(MainWindow& window, ParamBank& params, bool effects)
{
    for (const ParamInfo& info : kParams) {
        const std::string key(info.key);
        if (isEffectParam(info.id) != effects || info.kind != ParamKind::number ||
            (effects && !findIn<Knob>(window, "knob-" + key)))
            continue;  // testEffects() makes sure that nothing is missing
        auto& knob = find<Knob>(window, ("knob-" + key).c_str());
        CHECK_MSG(knob.get_focusable(), key);
        CHECK_MSG(knob.get_accessible_role() == Gtk::Accessible::Role::SLIDER,
                  key + " has role " + std::to_string(static_cast<int>(knob.get_accessible_role())));
        CHECK_MSG(knob.value() == info.def, key);

        CHECK_MSG(press(knob, GDK_KEY_End) && params.get(info.id) == info.max, key);
        CHECK_MSG(press(knob, GDK_KEY_Home) && params.get(info.id) == info.min, key);
        CHECK_MSG(press(knob, GDK_KEY_BackSpace) && params.get(info.id) == info.def, key);
        CHECK_MSG(press(knob, GDK_KEY_Up) && params.get(info.id) > info.def, key);
        CHECK_MSG(press(knob, GDK_KEY_Down) && std::fabs(params.get(info.id) - info.def) < 1e-4f, key);
        CHECK_MSG(press(knob, GDK_KEY_Up, GDK_SHIFT_MASK) && std::fabs(params.get(info.id) - info.def - 0.1f) < 1e-4f,
                  key);
        CHECK_MSG(scroll(knob, 1.0) && params.get(info.id) < info.def, key);
        CHECK_MSG(!press(knob, GDK_KEY_Tab) && !press(knob, GDK_KEY_Up, GDK_CONTROL_MASK), key);

        // Screen readers go through this interface.
        CHECK_MSG(GTK_IS_ACCESSIBLE_RANGE(knob.Gtk::Widget::gobj()), key);
        auto* range = GTK_ACCESSIBLE_RANGE(knob.Gtk::Widget::gobj());
        CHECK_MSG(GTK_ACCESSIBLE_RANGE_GET_IFACE(range)->set_current_value(range, info.max), key);
        CHECK_MSG(params.get(info.id) == info.max, key);

        // A drag upwards, then a double click, whose second press also drags.
        auto* drag = controllerOf<Gtk::GestureDrag>(knob)->gobj();
        auto* clicks = controllerOf<Gtk::GestureClick>(knob)->gobj();
        press(knob, GDK_KEY_Home);
        g_signal_emit_by_name(drag, "drag-begin", 0.0, 0.0);
        g_signal_emit_by_name(drag, "drag-update", 0.0, -60.0);
        g_signal_emit_by_name(drag, "drag-update", 0.0, -100.0);
        g_signal_emit_by_name(drag, "drag-end", 0.0, -100.0);
        CHECK_MSG(std::fabs(params.get(info.id) - (info.min + info.max) / 2.0f) < 0.06f, key);
        g_signal_emit_by_name(drag, "drag-begin", 0.0, 0.0);
        g_signal_emit_by_name(clicks, "pressed", 2, 0.0, 0.0);
        g_signal_emit_by_name(drag, "drag-update", 0.0, -5.0);
        g_signal_emit_by_name(drag, "drag-end", 0.0, -5.0);
        CHECK_MSG(params.get(info.id) == info.def, key);
        g_signal_emit_by_name(drag, "drag-begin", 0.0, 0.0);
        g_signal_emit_by_name(drag, "drag-update", 0.0, 10.0);
        g_signal_emit_by_name(drag, "drag-end", 0.0, 10.0);
        CHECK_MSG(params.get(info.id) < info.def, key);  // the next drag works again
        press(knob, GDK_KEY_Delete);
    }
}

void testSliders(MainWindow& window, ParamBank& params)
{
    for (const ParamId id : {ParamId::compThreshold, ParamId::compAttack, ParamId::compRelease}) {
        const ParamInfo& info = paramInfo(id);
        const std::string key(info.key);
        auto& scale = find<Gtk::Scale>(window, ("slider-" + key).c_str());
        auto& slider = dynamic_cast<Slider&>(*scale.get_parent());
        auto& shown = dynamic_cast<Gtk::Label&>(*slider.get_last_child());
        CHECK_MSG(scale.get_focusable() && slider.value() == info.def, key);
        CHECK_MSG(isCalled(scale, ("Compressor: " + std::string(info.label)).c_str()), key);

        CHECK_MSG(press(scale, GDK_KEY_End) && params.get(id) == info.max && scale.get_value() == 1.0, key);
        CHECK_MSG(press(scale, GDK_KEY_Home) && params.get(id) == info.min && scale.get_value() == 0.0, key);
        CHECK_MSG(press(scale, GDK_KEY_Delete) && params.get(id) == info.def, key);
        CHECK_MSG(shown.get_text() == valueText(info, info.def), std::string(shown.get_text()));
        CHECK_MSG(press(scale, GDK_KEY_Right) && params.get(id) > info.def, key);
        const float coarse = params.get(id) - info.def;
        CHECK_MSG(press(scale, GDK_KEY_Left) && std::fabs(params.get(id) - info.def) < 1e-3f, key);
        CHECK_MSG(press(scale, GDK_KEY_Up, GDK_SHIFT_MASK) && params.get(id) > info.def, key);
        CHECK_MSG(params.get(id) - info.def < 0.5f * coarse, key);
        CHECK_MSG(!press(scale, GDK_KEY_Tab), key);

        // With the pointer, and through a screen reader.
        scale.set_value(0.5);
        CHECK_MSG(params.get(id) > info.min && params.get(id) < info.max && slider.value() == params.get(id), key);
        CHECK_MSG(shown.get_text() == valueText(info, params.get(id)), std::string(shown.get_text()));
        auto* range = GTK_ACCESSIBLE_RANGE(scale.gobj());
        CHECK_MSG(GTK_ACCESSIBLE_RANGE_GET_IFACE(range)->set_current_value(range, 1.0), key);
        CHECK_MSG(params.get(id) == info.max, key);
        press(scale, GDK_KEY_BackSpace);
    }
}

void testEffects(MainWindow& window, ParamBank& params)
{
    // Every control of every effect is there.
    for (const auto& info : kParams) {
        const std::string key(info.key);
        if (isEffectParam(info.id))
            CHECK_MSG(findIn(window, "switch-" + key) || findIn(window, "mode-" + key) || findIn(window, "knob-" + key) ||
                          findIn(window, "slider-" + key),
                      key);
    }

    // The switches, and what they grey out.
    for (const auto& [id, control, title] :
         {std::tuple{ParamId::compOn, "slider-comp_attack", "Compressor"},
          std::tuple{ParamId::tremOn, "mode-trem_mode", "Tremolo / vibrato"},
          std::tuple{ParamId::chorusOn, "knob-chorus_mix", "Chorus"},
          std::tuple{ParamId::springOn, "knob-spring_tone", "Spring reverb"},
          std::tuple{ParamId::roomOn, "knob-room_damping", "Room reverb"}}) {
        auto& toggle = find<Gtk::Switch>(window, ("switch-" + std::string(paramInfo(id).key)).c_str());
        auto& part = find(window, control);
        CHECK_MSG(!toggle.get_active() && toggle.is_sensitive() && !part.is_sensitive() && part.get_mapped(), title);
        // Named by the visible label next to it.
        auto* label = dynamic_cast<Gtk::Label*>(toggle.get_next_sibling());
        CHECK_MSG(label && label->get_text() == title && label->get_mnemonic_widget() == &toggle, title);
        CHECK_MSG(gtk_test_accessible_has_relation(GTK_ACCESSIBLE(toggle.gobj()), GTK_ACCESSIBLE_RELATION_LABELLED_BY),
                  title);
        CHECK_MSG(toggle.activate(), title);  // what Space and Return do
        CHECK_MSG(uiEventually([&] { return params.isOn(id); }) && part.is_sensitive(), title);
    }

    testKnobs(window, params, true);
    testSliders(window, params);
    CHECK(isCalled(find(window, "knob-chorus_mix"), "Chorus: Mix"));
    CHECK(!isCalled(find(window, "knob-chorus_mix"), "Mix"));  // so the check itself works
    CHECK(isCalled(find(window, "knob-room_mix"), "Room reverb: Mix"));

    auto& mode = find<ChoiceBox>(window, "mode-trem_mode");
    CHECK(mode.get_selected() == 0 && mode.choices().labels.size() == 2);
    mode.set_selected(1);
    CHECK(params.isOn(ParamId::tremMode));
    uiRunFor(std::chrono::milliseconds(250));
    CHECK(mode.get_selected() == 1 && mode.choices().selected == 1);
    mode.set_selected(0);
    CHECK(!params.isOn(ParamId::tremMode));

    // The Tab key goes through a section, and past the controls of one that is off.
    find<Gtk::Switch>(window, "switch-spring_on").set_active(false);
    CHECK(find(window, "switch-comp_on").grab_focus());
    for (const char* next :
         {"slider-comp_threshold", "slider-comp_attack", "slider-comp_release", "knob-comp_ratio", "knob-comp_makeup",
          "switch-trem_on", "mode-trem_mode", "knob-trem_rate", "knob-trem_depth", "switch-chorus_on",
          "knob-chorus_rate", "knob-chorus_depth", "knob-chorus_mix", "switch-spring_on", "switch-room_on",
          "knob-room_mix"}) {
        window.child_focus(Gtk::DirectionType::TAB_FORWARD);
        auto* focus = window.get_focus();
        auto& expected = find(window, next);
        // The drop-down list passes the focus on to its button.
        CHECK_MSG(focus && (focus == &expected || focus->is_ancestor(expected)),
                  std::string(next) + ", not " + (focus ? std::string(focus->get_name()) : "nothing"));
    }

    for (const char* name : {"switch-comp_on", "switch-trem_on", "switch-chorus_on", "switch-room_on"})
        find<Gtk::Switch>(window, name).set_active(false);
}

/// At its usual size, the window shows everything without scrolling. In a smaller one,
/// everything can still be reached.
void testFit(MainWindow& window)
{
    const auto height = find<Gtk::ScrolledWindow>(window, "scroller").get_vadjustment();
    const auto describe = [&] {
        return std::to_string(window.get_width()) + "x" + std::to_string(window.get_height()) + ", " +
               std::to_string(height->get_page_size()) + " of " + std::to_string(height->get_upper()) + " shown";
    };
    CHECK_MSG(uiEventually([&] { return window.get_height() == 760; }), describe());
    CHECK_MSG(window.get_width() == 960 && height->get_upper() <= height->get_page_size(), describe());

    window.set_default_size(900, 500);
    CHECK_MSG(uiEventually([&] { return height->get_upper() > height->get_page_size(); }), describe());
    find(window, "knob-input").grab_focus();
    CHECK(uiEventually([&] { return height->get_value() < 100.0; }));
    find(window, "switch-room_on").grab_focus();  // the focus is scrolled into view
    CHECK_MSG(uiEventually([&] { return height->get_value() > 100.0; }), std::to_string(height->get_value()));
    window.set_default_size(960, 760);
    CHECK_MSG(uiEventually([&] { return height->get_upper() <= height->get_page_size(); }), describe());
}

/// Every knob can be reached with the Tab key, from left to right.
void testTabOrder(MainWindow& window)
{
    auto* knob = &find(window, "knob-input");
    CHECK(knob->grab_focus() && knob->is_focus());
    for (const char* next : {"knob-gain", "knob-bass", "knob-mid", "knob-treble", "knob-presence", "knob-master",
                             "knob-gate"}) {
        window.child_focus(Gtk::DirectionType::TAB_FORWARD);
        CHECK_MSG(find(window, next).is_focus(), next);
    }
    window.child_focus(Gtk::DirectionType::TAB_FORWARD);
    CHECK(find(window, "cabinet").is_focus());
}

/// The smallest size the window can be given.
void checkMinimumSize(Gtk::Widget& window, const char* when)
{
    int width = 0;
    int height = 0;
    int ignored = 0;
    window.measure(Gtk::Orientation::HORIZONTAL, -1, width, ignored, ignored, ignored);
    window.measure(Gtk::Orientation::VERTICAL, 900, height, ignored, ignored, ignored);
    const std::string size = std::string(when) + ": " + std::to_string(width) + "x" + std::to_string(height);
    std::printf("minimum size %s\n", size.c_str());
    CHECK_MSG(width <= 900 && height <= 500, size);
}

void testWindow(const std::filesystem::path& runtimeDir, const std::filesystem::path& dir)
{
    AudioEngine engine;
    auto& params = engine.params();
    engine.start();
    engine.waitUntilIdle();
    MainWindow window(engine, dir / "config");
    window.present();
    auto& audioMessage = find<MessageBar>(window, "audio-message");
    auto& irMessage = find<MessageBar>(window, "ir-message");
    auto& mute = find<Gtk::Button>(window, "mute");
    auto& input = find<ChoiceBox>(window, "input");
    auto& output = find<ChoiceBox>(window, "output");
    auto& buffer = find<ChoiceBox>(window, "buffer");

    std::printf("no server\n");
    CHECK(uiEventually([&] { return audioMessage.get_reveal_child(); }));
    CHECK(find<Gtk::Label>(window, "status-rate").get_text() == "Not connected");
    CHECK(!mute.get_sensitive() && mute.has_css_class("muted"));
    CHECK(!input.get_sensitive() && !output.get_sensitive());

    std::printf("controls\n");
    testKnobs(window, params, false);
    testTabOrder(window);
    testEffects(window, params);
    CHECK(params.snapshot() == AmpSettings{});
    CHECK(find<Gtk::ToggleButton>(window, "voicing-crunch").get_active());
    for (const auto voicing : {Voicing::clean, Voicing::lead, Voicing::crunch}) {
        click(find<Gtk::ToggleButton>(window, ("voicing-" + std::string(voicingKey(voicing))).c_str()));
        CHECK(params.voicing() == voicing);
    }
    auto& cabinet = find<Gtk::Switch>(window, "cabinet");
    CHECK(cabinet.get_active());
    cabinet.set_active(false);
    CHECK(!params.cabEnabled());
    cabinet.set_active(true);
    CHECK(params.cabEnabled());

    std::printf("devices that appear later, and are chosen by hand\n");
    const Server server(runtimeDir);
    click(find<Gtk::Button>(window, "reconnect"));
    CHECK(uiEventually([&] { return engine.status().running; }));
    auto guitarIn = std::make_unique<Device>("Test Guitar", true);
    const Device speakers("Test Speakers", false);
    const Device others("Other Speakers", false);
    CHECK(uiEventually([&] { return input.choices().labels.size() == 1 && output.choices().labels.size() == 2; }));
    CHECK(input.get_selected() == 1 && output.get_selected() == 2);  // "Choose ..."
    input.set_selected(0);
    CHECK(uiEventually([&] { return engine.status().inputConnected && input.choices().selected == 0; }));
    CHECK(input.get_selected() == 0 && !output.choices().selected);

    std::printf("reconnecting\n");
    click(find<Gtk::Button>(window, "reconnect"));
    CHECK(uiEventually([&] { return input.choices().selected && output.choices().labels.size() == 2; }));
    CHECK(uiEventually([&] { return !audioMessage.get_reveal_child() && mute.get_sensitive(); }));
    CHECK(input.choices().labels.at(0) == "Test Guitar, input 1 (FL)");
    CHECK(params.muted());

    std::printf("buffer size\n");
    // The test server starts out with 1024, which is not on offer.
    const auto& bufferText = find<Gtk::Label>(window, "status-buffer");
    CHECK(uiEventually([&] { return engine.status().bufferSize == 256 && buffer.get_selected() == 2; }));
    buffer.set_selected(1);
    CHECK(uiEventually([&] { return bufferText.get_text() == "Buffer 128"; }));
    CHECK(buffer.get_selected() == 1);

    std::printf("mute, bypass and output\n");
    const auto isSelected = [&](const char* label) {
        const auto& choices = output.choices();
        return choices.selected && choices.labels[*choices.selected].starts_with(label);
    };
    for (guint i = 0; i < output.choices().labels.size(); ++i)
        if (output.choices().labels[i].starts_with("Test Speakers"))
            output.set_selected(i);
    CHECK(uiEventually([&] { return engine.status().outputConnected && isSelected("Test Speakers"); }));
    uiRunFor(std::chrono::milliseconds(200));
    CHECK(speakers.level() == 0.0f);
    click(mute);
    CHECK(!params.muted() && !mute.has_css_class("muted"));
    CHECK(uiEventually([&] { return speakers.level() > 0.01f; }));
    CHECK(others.level() == 0.0f);
    find<Gtk::ToggleButton>(window, "bypass").set_active(true);
    CHECK(params.bypass() && uiEventually([&] { return speakers.sequenceRun() > 50; }));
    find<Gtk::ToggleButton>(window, "bypass").set_active(false);
    CHECK(!params.bypass());
    window.activate_action("win.toggle-mute");  // what Ctrl+M does
    CHECK(params.muted() && mute.has_css_class("muted"));

    std::printf("impulse responses\n");
    const auto& cabinetName = find<Gtk::Label>(window, "cabinet-name");
    auto& clearIr = find<Gtk::Button>(window, "clear-ir");
    CHECK(cabinetName.get_text() == "Built-in cabinet" && !clearIr.get_sensitive());
    engine.loadIr(dir / "cab.wav");
    CHECK(uiEventually([&] { return cabinetName.get_text() == "cab.wav" && clearIr.get_sensitive(); }));
    for (int i = 0; i < 2; ++i) {  // the same error again is shown again
        engine.loadIr(dir / "bad.wav");
        CHECK(uiEventually([&] { return irMessage.get_reveal_child(); }));
        CHECK(cabinetName.get_text() == "cab.wav");
        click(irMessage.button());
        uiRunFor(std::chrono::milliseconds(300));
        CHECK(!irMessage.get_reveal_child());
    }
    click(clearIr);
    CHECK(uiEventually([&] { return cabinetName.get_text() == "Built-in cabinet"; }));

    std::printf("unplugged input\n");
    checkMinimumSize(window, "normally");
    testFit(window);
    guitarIn.reset();
    CHECK(uiEventually([&] { return audioMessage.get_reveal_child(); }));
    CHECK(uiEventually([&] { return input.choices().labels.back() == "Test Guitar:capture_FL (not available)"; }));
    engine.loadIr(dir / "bad.wav");
    CHECK(uiEventually([&] { return irMessage.get_reveal_child(); }));
    checkMinimumSize(window, "with two messages");
}

std::string text(Gtk::Widget& window, const char* name) { return find<Gtk::Label>(window, name).get_text(); }

/// What the list of presets shows as the current one.
std::string shownPreset(Gtk::Widget& window)
{
    const auto item = find<ChoiceBox>(window, "preset").get_selected_item();
    const auto string = std::dynamic_pointer_cast<Gtk::StringObject>(item);
    return string ? std::string(string->get_string()) : "";
}

void choosePreset(Gtk::Widget& window, const std::string& name)
{
    auto& box = find<ChoiceBox>(window, "preset");
    const auto& labels = box.choices().labels;
    const auto found = std::find(labels.begin(), labels.end(), name);
    if (found == labels.end())
        throw std::runtime_error("the preset \"" + name + "\" is not in the list");
    box.set_selected(static_cast<guint>(found - labels.begin()));
}

void savePresetAs(Gtk::Widget& window, const char* name, const char* buttonLabel)
{
    find<Gtk::MenuButton>(window, "save-preset").popup();
    find<Gtk::Entry>(window, "preset-name").set_text(name);
    auto& confirm = find<Gtk::Button>(window, "save-preset-confirm");
    CHECK_MSG(confirm.get_label() == buttonLabel && confirm.get_sensitive(), std::string(confirm.get_label()));
    click(confirm);
}

void testPresets(const std::filesystem::path& dir)
{
    const auto config = dir / "preset config";
    const auto presetFolder = config / "presets";
    AudioEngine engine;
    auto& params = engine.params();
    auto window = std::make_unique<MainWindow>(engine, config);
    window->present();
    auto& irMessage = find<MessageBar>(*window, "ir-message");
    auto& remove = find<Gtk::MenuButton>(*window, "delete-preset");
    const auto shows = [&](const std::string& name) {
        return uiEventually([&] { return shownPreset(*window) == name; });
    };

    std::printf("starter presets\n");
    CHECK(shows("Choose a preset"));
    CHECK(find<ChoiceBox>(*window, "preset").choices().labels.size() == 3 && !remove.get_sensitive());
    choosePreset(*window, "Lead");
    CHECK(shows("Lead"));
    CHECK(params.voicing() == Voicing::lead && params.get(ParamId::gain) == 6.5f);
    CHECK(find<Knob>(*window, "knob-gain").value() == 6.5f);
    CHECK(find<Gtk::ToggleButton>(*window, "voicing-lead").get_active());
    CHECK(!remove.get_sensitive());

    std::printf("changed presets can be chosen again\n");
    press(find<Knob>(*window, "knob-gain"), GDK_KEY_Up);
    CHECK(shows("Lead (changed)") && params.get(ParamId::gain) == 7.0f);
    choosePreset(*window, "Lead");
    CHECK(shows("Lead") && params.get(ParamId::gain) == 6.5f);

    std::printf("saving, with effects and an impulse response\n");
    press(find<Knob>(*window, "knob-gain"), GDK_KEY_Down);
    auto& chorusSwitch = find<Gtk::Switch>(*window, "switch-chorus_on");
    chorusSwitch.set_active(true);
    find<Gtk::Switch>(*window, "switch-comp_on").set_active(true);
    press(find<Gtk::Scale>(*window, "slider-comp_attack"), GDK_KEY_Right);
    const float attack = params.get(ParamId::compAttack);
    find<Gtk::Switch>(*window, "switch-comp_on").set_active(false);  // its settings are kept
    params.set(ParamId::tremMode, 1.0f);
    engine.loadIr(dir / "cab.wav");
    savePresetAs(*window, " My sound ", "Save");
    CHECK(shows("My sound") && remove.get_sensitive());
    CHECK(loadPreset(presetFolder / "My sound.json").irPath == dir / "cab.wav");
    choosePreset(*window, "Clean");
    CHECK(shows("Clean") && uiEventually([&] { return text(*window, "cabinet-name") == "Built-in cabinet"; }));
    CHECK(!chorusSwitch.get_active() && !find(*window, "knob-chorus_mix").is_sensitive());
    CHECK(find<ChoiceBox>(*window, "mode-trem_mode").get_selected() == 0);
    chorusSwitch.set_active(true);
    CHECK(shows("Clean (changed)"));  // an effect counts as a change
    chorusSwitch.set_active(false);
    CHECK(shows("Clean"));
    choosePreset(*window, "My sound");
    CHECK(shows("My sound") && uiEventually([&] { return text(*window, "cabinet-name") == "cab.wav"; }));
    CHECK(params.get(ParamId::gain) == 6.0f);
    CHECK(chorusSwitch.get_active() && params.isOn(ParamId::chorusOn));
    CHECK(find(*window, "knob-chorus_mix").is_sensitive());
    CHECK(!find<Gtk::Switch>(*window, "switch-comp_on").get_active() && !params.isOn(ParamId::compOn));
    CHECK(params.get(ParamId::compAttack) == attack && attack > paramInfo(ParamId::compAttack).def);
    CHECK(find<ChoiceBox>(*window, "mode-trem_mode").get_selected() == 1);
    uiRunFor(std::chrono::milliseconds(250));
    CHECK(shownPreset(*window) == "My sound");  // loading the IR does not count as a change

    find<Gtk::MenuButton>(*window, "save-preset").popup();
    CHECK(find<Gtk::Entry>(*window, "preset-name").get_text() == "My sound");
    find<Gtk::Entry>(*window, "preset-name").set_text("  ");
    CHECK(!find<Gtk::Button>(*window, "save-preset-confirm").get_sensitive());
    find<Gtk::MenuButton>(*window, "save-preset").popdown();
    press(find<Knob>(*window, "knob-bass"), GDK_KEY_End);
    savePresetAs(*window, "My sound", "Replace");
    CHECK(shows("My sound") && loadPreset(presetFolder / "My sound.json").settings[ParamId::bass] == 10.0f);

    std::printf("deleting\n");
    savePresetAs(*window, "Crunch", "Replace");
    CHECK(shows("Crunch") && remove.get_sensitive());
    remove.popup();
    click(find<Gtk::Button>(*window, "delete-preset-confirm"));
    CHECK(shows("Choose a preset") && !std::filesystem::exists(presetFolder / "Crunch.json"));
    CHECK(params.get(ParamId::bass) == 10.0f);  // the sound stays
    choosePreset(*window, "Crunch");
    CHECK(shows("Crunch") && params.get(ParamId::bass) == 5.0f && !remove.get_sensitive());

    std::printf("damaged and unusable presets\n");
    std::ofstream(presetFolder / "damaged.json") << "{";
    Preset lost;
    lost.name = "Lost cabinet";
    lost.irPath = "irs/lost.wav";
    ampie::savePreset(lost, presetFolder / "lost.json");
    choosePreset(*window, "My sound");
    CHECK(shows("My sound"));
    // The user comes back from the file manager.
    CHECK(uiEventually([&] { return window->is_active(); }));
    g_object_notify(G_OBJECT(window->gobj()), "is-active");
    CHECK(uiEventually([&] { return find<ChoiceBox>(*window, "preset").choices().labels.size() == 6; }));
    choosePreset(*window, "damaged");
    CHECK(uiEventually([&] { return irMessage.get_reveal_child(); }));
    CHECK(shows("My sound") && params.get(ParamId::bass) == 10.0f);
    click(irMessage.button());
    CHECK(!irMessage.get_reveal_child());
    choosePreset(*window, "Lost cabinet");
    CHECK(uiEventually([&] { return text(*window, "cabinet-name") == "lost.wav (not loaded)"; }));
    CHECK(irMessage.get_reveal_child() && shownPreset(*window) == "Lost cabinet");
    CHECK(engine.status().irPath.empty());  // not the cabinet of the previous preset
    CHECK(find<Gtk::Button>(*window, "clear-ir").get_sensitive());

    std::printf("a folder that cannot be written\n");
    std::filesystem::rename(presetFolder, dir / "moved");
    std::ofstream(presetFolder) << "in the way";
    savePresetAs(*window, "New", "Save");
    CHECK(uiEventually([&] { return irMessage.get_reveal_child(); }) && shownPreset(*window) != "New");
    std::filesystem::remove(presetFolder);
    std::filesystem::rename(dir / "moved", presetFolder);
    window.reset();
}

/// Closes the window and opens it again, as if the program had been restarted.
void testSession(const std::filesystem::path& runtimeDir, const std::filesystem::path& dir)
{
    const auto config = dir / "session config";
    const auto sessionFile = config / "session.json";
    std::string problem;
    const Server server(runtimeDir);
    const Device guitar("Test Guitar", true);
    const Device firstSpeakers("First Speakers", false);
    const Device lastSpeakers("Last Speakers", false);
    std::filesystem::copy_file(dir / "cab.wav", dir / "stick.wav");

    std::printf("saving the session\n");
    {
        AudioEngine engine;
        MainWindow window(engine, config);
        engine.start();
        window.present();
        auto& output = find<ChoiceBox>(window, "output");
        CHECK(uiEventually([&] { return output.choices().labels.size() == 2 && engine.status().outputConnected; }));
        output.set_selected(output.get_selected() == 0 ? 1 : 0);
        find<ChoiceBox>(window, "buffer").set_selected(0);
        choosePreset(window, "Clean");
        CHECK(uiEventually([&] { return shownPreset(window) == "Clean"; }));
        press(find<Knob>(window, "knob-treble"), GDK_KEY_Home);
        find<Gtk::Switch>(window, "switch-room_on").set_active(true);
        press(find<Knob>(window, "knob-room_size"), GDK_KEY_End);
        find<Gtk::ToggleButton>(window, "bypass").set_active(true);
        click(find<Gtk::Button>(window, "mute"));
        // Saved while running as well, in case of a crash.
        CHECK(uiEventually([&] { return loadSession(sessionFile, problem).bypass; }));
        engine.loadIr(dir / "stick.wav");  // the end comes before this is done
    }
    const Session saved = loadSession(sessionFile, problem);
    CHECK(problem.empty() && saved.sound.name == "Clean" && saved.sound.irPath == dir / "stick.wav");
    CHECK(saved.sound.settings[ParamId::treble] == 0.0f && saved.bufferSize == 64 && saved.bypass);
    CHECK(saved.sound.settings[ParamId::roomOn] == 1.0f && saved.sound.settings[ParamId::roomSize] == 10.0f);
    CHECK(saved.input == "Test Guitar:capture_FL" && !saved.outputLeft.empty());

    std::printf("restoring it, with the impulse response missing\n");
    std::filesystem::remove(dir / "stick.wav");
    for (int i = 0; i < 2; ++i) {  // nothing is lost the second time either
        AudioEngine engine;
        MainWindow window(engine, config);
        engine.start();
        window.present();
        CHECK(uiEventually([&] {
            const auto status = engine.status();
            return status.inputConnected && status.outputConnected && status.bufferSize == 64;
        }));
        CHECK(engine.status().outputLeft == saved.outputLeft && engine.status().outputRight == saved.outputRight);
        CHECK(engine.params().muted() && engine.params().bypass());
        CHECK(find<Gtk::ToggleButton>(window, "bypass").get_active());
        CHECK(find<Knob>(window, "knob-treble").value() == 0.0f);
        CHECK(find<Gtk::Switch>(window, "switch-room_on").get_active());
        CHECK(find<Knob>(window, "knob-room_size").value() == 10.0f && find(window, "knob-room_size").is_sensitive());
        CHECK(!find<Gtk::Switch>(window, "switch-spring_on").get_active());
        CHECK(find<Gtk::ToggleButton>(window, "voicing-clean").get_active());
        CHECK(uiEventually([&] { return shownPreset(window) == "Clean (changed)"; }));
        CHECK(uiEventually([&] { return text(window, "cabinet-name") == "stick.wav (not loaded)"; }));
        CHECK(find<MessageBar>(window, "ir-message").get_reveal_child());
    }
    CHECK(loadSession(sessionFile, problem) == saved);

    std::printf("a damaged session\n");
    std::ofstream(sessionFile) << "{";
    {
        AudioEngine engine;
        MainWindow window(engine, config);
        engine.start();
        window.present();
        CHECK(find<MessageBar>(window, "ir-message").get_reveal_child());
        CHECK(engine.params().snapshot() == AmpSettings{});
        CHECK(uiEventually([&] { return engine.status().inputConnected; }));
        checkMinimumSize(window, "with a damaged session");
    }
    CHECK(std::filesystem::exists(config / "session-damaged.json"));
    CHECK(loadSession(sessionFile, problem).input == saved.input && problem.empty());

    std::printf("the program itself\n");
    const std::filesystem::path home = std::getenv("XDG_CONFIG_HOME");
    CHECK(home.string().starts_with(dir.string()));
    ampie::saveSession(saved, home / "ampie/session.json");
    const pid_t program = fork();
    if (program == 0) {
        // Must not find an ampie that the user is running.
        setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent", 1);
        execl(ampiePath.c_str(), "ampie", nullptr);
        _exit(127);
    }
    // It connects to the devices of the session, and so carries on.
    const auto connected = [&] {
        const std::unique_ptr<jack_client_t, int (*)(jack_client_t*)> observer(
            jack_client_open("observer", JackNoStartServer, nullptr), jack_client_close);
        const char** ports = jack_get_ports(observer.get(), "ampie:output_left", nullptr, 0);
        const bool found = ports && ports[0] &&
                           jack_port_connected_to(jack_port_by_name(observer.get(), ports[0]), saved.outputLeft.c_str());
        jack_free(ports);
        return found;
    };
    CHECK(uiEventually(connected));
    CHECK(kill(program, 0) == 0);
    kill(program, SIGTERM);
    int result = 0;
    waitpid(program, &result, 0);
    CHECK_MSG(WIFSIGNALED(result) && WTERMSIG(result) == SIGTERM, std::to_string(result));
    CHECK(loadSession(home / "ampie/session.json", problem).outputLeft == saved.outputLeft && problem.empty());
}

}  // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IOLBF, 0);  // keeps the log useful after a crash
    if (argc != 5) {
        std::fprintf(stderr, "usage: pw-jack test-window gtk4-broadwayd pipewire server.conf ampie\n");
        return 2;
    }
    broadwayPath = argv[1];
    pipewirePath = argv[2];
    pipewireConfig = argv[3];
    ampiePath = argv[4];

    const TempDir dir;
    const std::filesystem::path runtimeDir = dir / "run";
    usePrivateServer(runtimeDir);
    // Nothing of the user's session is needed. "test" keeps the names for screen readers
    // inside the program, where they can be checked.
    setenv("GTK_A11Y", "test", 1);
    setenv("GSETTINGS_BACKEND", "memory", 1);
    unsetenv("GTK_THEME");
    writeIr(dir / "cab.wav");
    std::ofstream(dir / "bad.wav") << "this is not audio";

    const Broadway display(runtimeDir);
    // A warning from GTK is a mistake in the program.
    static int warnings = 0;
    g_log_set_writer_func(
        [](GLogLevelFlags level, const GLogField* fields, gsize count, gpointer) {
            if (level & (G_LOG_LEVEL_WARNING | G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_ERROR))
                ++warnings;
            return g_log_writer_standard_streams(level, fields, count, nullptr);
        },
        nullptr, nullptr);
    const auto app = Gtk::Application::create("org.ampie.Test", Gio::Application::Flags::NON_UNIQUE);
    if (!gtk_init_check()) {
        std::printf("GTK cannot use the test display\n");
        return 77;  // skipped
    }
    loadTheme();
    // They only advance while something is looking at the display.
    Gtk::Settings::get_default()->property_gtk_enable_animations() = false;

    static const Register windowTest("window", [&] {
        testWindow(runtimeDir, dir / "");
        testPresets(dir / "");
        testSession(runtimeDir, dir / "");
        CHECK_MSG(warnings == 0, std::to_string(warnings) + " warnings from GTK");
    });
    return run("window");
}
