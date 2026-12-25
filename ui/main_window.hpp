// The application's window. It controls the engine directly and polls it for
// levels and status, so no audio code ever calls into GTK.
#pragma once

#include "audio/audio_engine.hpp"
#include "ui/choice_box.hpp"
#include "ui/knob.hpp"
#include "ui/message_bar.hpp"
#include "ui/meter.hpp"

#include <gtkmm.h>

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace ampie {

class MainWindow : public Gtk::ApplicationWindow {
public:
    /// The engine must outlive the window. Starting it is up to the caller.
    explicit MainWindow(AudioEngine& engine);
    ~MainWindow() override;

private:
    void buildTopBar();
    void buildAmpPanel();
    void buildCabinet();
    void buildStatusBar();

    /// Shows the current control values, for when something else has set them.
    void showControls();

    bool onTick();
    void onStatus(const EngineStatus& status);
    void showMute(bool running);

    void openIrDialog();
    void onIrChosen(const Glib::RefPtr<Gio::AsyncResult>& result, const Glib::RefPtr<Gtk::FileDialog>& dialog);

    AudioEngine& engine_;
    EngineStatus status_;  // as last shown
    bool updating_ = false;  // while controls are set by the program
    int ticks_ = 0;
    std::chrono::steady_clock::time_point lastTick_;
    sigc::connection timer_;

    std::string lastProblem_;
    std::string dialogError_;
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
    Gtk::Box face_{Gtk::Orientation::VERTICAL, 12};
    Gtk::Box voicingRow_{Gtk::Orientation::HORIZONTAL};
    std::array<Gtk::ToggleButton, kVoicingCount> voicings_;
    Gtk::Box knobRow_{Gtk::Orientation::HORIZONTAL, 2};
    std::vector<std::unique_ptr<Knob>> knobs_;

    Gtk::Box cabinet_{Gtk::Orientation::HORIZONTAL, 10};
    Gtk::Label cabinetTitle_{"Cabinet"};
    Gtk::Switch cabinetSwitch_;
    Gtk::Label cabinetName_;
    Gtk::Button loadIr_{"Load IR…"};
    Gtk::Button clearIr_{"Use built-in"};

    Gtk::Box statusBar_{Gtk::Orientation::HORIZONTAL, 22};
    Gtk::Label rateText_;
    Gtk::Label bufferText_;
    Gtk::Label latencyText_;
    Gtk::Label loadText_;
    Gtk::Label xrunText_;
};

}  // namespace ampie
