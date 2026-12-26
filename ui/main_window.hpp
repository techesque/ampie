// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The application's window. It controls the engine directly and polls it for
// levels and status, so no audio code ever calls into GTK.
#pragma once

#include "audio/audio_engine.hpp"
#include "ui/choice_box.hpp"
#include "ui/effect_section.hpp"
#include "ui/knob.hpp"
#include "ui/message_bar.hpp"
#include "ui/meter.hpp"
#include "ui/preset_library.hpp"
#include "ui/session.hpp"

#include <gtkmm.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ampie {

class MainWindow : public Gtk::ApplicationWindow {
public:
    /// Presets and the last session are kept in `configFolder`. The session is
    /// restored here, so start the engine afterwards, and it will use the right
    /// devices at once. The engine must outlive the window.
    MainWindow(AudioEngine& engine, const std::filesystem::path& configFolder);
    /// Saves the session.
    ~MainWindow() override;

private:
    void buildTopBar();
    void buildAmpPanel();
    void buildPresets();
    void buildCabinet();
    void buildEffects();
    void buildStatusBar();

    /// Shows the current control values, for when something else has set them.
    void showControls();

    bool onTick();
    void onStatus(const EngineStatus& status);
    void showMute(bool running);

    std::string presetName() const { return preset_ ? preset_->name : std::string(); }
    void showPresets();
    void loadPreset(std::size_t position);
    void savePreset();
    void deletePreset();
    /// Explains what saving under the name entered would do.
    void showSaveHint();

    void saveSession(const EngineStatus& status);

    void openIrDialog();
    void onIrChosen(const Glib::RefPtr<Gio::AsyncResult>& result, const Glib::RefPtr<Gtk::FileDialog>& dialog);

    AudioEngine& engine_;
    EngineStatus status_;  // as last shown

    PresetLibrary library_;
    std::optional<Preset> preset_;  // chosen last, as it is in the library
    bool presetChanged_ = false;    // the settings are no longer those of preset_

    std::filesystem::path sessionFile_;
    Session savedSession_;
    bool sessionFailed_ = false;  // the last attempt to save it

    bool updating_ = false;  // while controls are set by the program
    int ticks_ = 0;
    std::chrono::steady_clock::time_point lastTick_;
    sigc::connection timer_;

    std::string lastProblem_;
    std::string notice_;  // a problem with a file, until it is dismissed
    unsigned dismissedIrFailures_ = 0;
    Glib::RefPtr<Gio::Cancellable> dialogCancel_;

    Gtk::Box root_{Gtk::Orientation::VERTICAL};

    Gtk::Box topBar_{Gtk::Orientation::HORIZONTAL, 8};
    ChoiceBox input_{"No inputs found", "Choose an input"};
    ChoiceBox output_{"No outputs found", "Choose an output"};
    ChoiceBox buffer_{"", "–"};
    Gtk::ToggleButton bypass_{"Bypass"};
    Glib::RefPtr<Gio::SimpleAction> muteAction_;
    Gtk::Button mute_;
    Gtk::Box muteContent_{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Image muteIcon_;
    Gtk::Label muteLabel_;

    MessageBar audioMessage_{"Reconnect"};
    MessageBar irMessage_{"Dismiss"};

    Gtk::Box panel_{Gtk::Orientation::HORIZONTAL, 16};
    Meter inputMeter_;
    Meter outputMeter_;
    Gtk::ScrolledWindow scroller_;  // for windows that are too small for everything
    Gtk::Box column_{Gtk::Orientation::VERTICAL, 12};
    Gtk::Box face_{Gtk::Orientation::VERTICAL, 12};
    Gtk::Box soundRow_{Gtk::Orientation::HORIZONTAL, 8};
    Gtk::Box voicingBox_{Gtk::Orientation::HORIZONTAL};
    std::array<Gtk::ToggleButton, kVoicingCount> voicings_;
    ChoiceBox presets_{"No presets", "Choose a preset"};
    Gtk::MenuButton savePreset_;
    Gtk::Popover savePopover_;
    Gtk::Box saveBox_{Gtk::Orientation::VERTICAL, 8};
    Gtk::Entry saveName_;
    Gtk::Label saveHint_;
    Gtk::Button saveConfirm_;
    Gtk::MenuButton deletePreset_;
    Gtk::Popover deletePopover_;
    Gtk::Box deleteBox_{Gtk::Orientation::VERTICAL, 8};
    Gtk::Label deleteQuestion_;
    Gtk::Button deleteConfirm_{"Delete"};
    Gtk::Box knobRow_{Gtk::Orientation::HORIZONTAL, 2};
    std::vector<std::unique_ptr<Knob>> knobs_;

    Gtk::Box cabinet_{Gtk::Orientation::HORIZONTAL, 10};
    Gtk::Label cabinetTitle_{"Cabinet"};
    Gtk::Switch cabinetSwitch_;
    Gtk::Label cabinetName_;
    Gtk::Button loadIr_{"Load IR…"};
    Gtk::Button clearIr_{"Use built-in"};

    std::array<Gtk::Box, 2> effectRows_;
    std::vector<std::unique_ptr<EffectSection>> effects_;

    Gtk::Box statusBar_{Gtk::Orientation::HORIZONTAL, 22};
    Gtk::Label rateText_;
    Gtk::Label bufferText_;
    Gtk::Label latencyText_;
    Gtk::Label loadText_;
    Gtk::Label xrunText_;
};

}  // namespace ampie
