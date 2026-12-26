// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/main_window.hpp"

#include "dsp/limiter.hpp"
#include "ui/display_text.hpp"

#include <algorithm>
#include <utility>

namespace ampie {

namespace {

constexpr unsigned kTickMilliseconds = 33;  // about 30 meter updates per second
constexpr int kTicksPerStatus = 3;
constexpr int kTicksPerSessionCheck = 60;  // about 2 seconds

/// Requested when the server uses a size that is not on offer, such as
/// PipeWire's usual 1024, which is too slow to play through.
constexpr unsigned kFallbackBufferSize = 256;

/// Full scale, allowing for converters that stop just short of it.
constexpr float kInputClip = 0.999f;
/// The limiter holds the output exactly at its ceiling, so reaching it means that
/// the limiter is at work.
constexpr float kOutputLimit = SafetyLimiter::kCeiling * 0.999f;

constexpr std::array<ParamId, kAmpParamCount> kKnobOrder{
    ParamId::input, ParamId::gain,     ParamId::bass,   ParamId::mid,
    ParamId::treble, ParamId::presence, ParamId::master, ParamId::gate,
};

constexpr std::array<const char*, kVoicingCount> kVoicingNames{"Clean", "Crunch", "Lead"};

/// In the order of the signal, although the compressor works before the preamp and the
/// others after the cabinet. A threshold and times are shown as sliders, because
/// they cover a wide range in which the exact place matters, and are easier to compare
/// with each other that way. Everything else is a knob, as on the amplifier.
const std::array<std::vector<EffectSpec>, 2>& effectSpecs()
{
    static const std::array<std::vector<EffectSpec>, 2> rows{{
        {
            {.onOff = ParamId::compOn,
             .tooltip = "Evens out the level before the preamp: turns down what is louder than the threshold",
             .mode = {},
             .sliders = {ParamId::compThreshold, ParamId::compAttack, ParamId::compRelease},
             .knobs = {ParamId::compRatio, ParamId::compMakeup}},
            {.onOff = ParamId::tremOn,
             .tooltip = "Moves the level (tremolo) or the pitch (vibrato) up and down",
             .mode = ParamId::tremMode,
             .sliders = {},
             .knobs = {ParamId::tremRate, ParamId::tremDepth}},
        },
        {
            {.onOff = ParamId::chorusOn,
             .tooltip = "Adds a copy that drifts in pitch, as if two guitars were playing",
             .mode = {},
             .sliders = {},
             .knobs = {ParamId::chorusRate, ParamId::chorusDepth, ParamId::chorusMix}},
            {.onOff = ParamId::springOn,
             .tooltip = "The splashy reverb of the springs in a guitar amplifier",
             .mode = {},
             .sliders = {},
             .knobs = {ParamId::springMix, ParamId::springDecay, ParamId::springTone}},
            {.onOff = ParamId::roomOn,
             .tooltip = "The reverb of a room, from small to large",
             .mode = {},
             .sliders = {},
             .knobs = {ParamId::roomMix, ParamId::roomSize, ParamId::roomDecay, ParamId::roomDamping}},
        },
    }};
    return rows;
}

Gtk::Label& captionFor(Gtk::Widget& control, const char* text)
{
    auto* label = Gtk::make_managed<Gtk::Label>(text);
    label->add_css_class("caption");
    label->set_mnemonic_widget(control);  // also names the control for screen readers
    return *label;
}

}  // namespace

MainWindow::MainWindow(AudioEngine& engine, const std::filesystem::path& configFolder)
    : engine_(engine),
      library_(configFolder / "presets", starterPresets()),
      sessionFile_(configFolder / "session.json"),
      lastTick_(std::chrono::steady_clock::now()),
      inputMeter_("IN", "CLIP", kInputClip,
                  "Level from the audio interface, in dB below full scale. If CLIP lights up, turn down the gain on "
                  "the interface itself."),
      outputMeter_("OUT", "LIMIT", kOutputLimit,
                   "Level sent to the output, in dB below full scale. LIMIT lights up when the safety limiter is "
                   "holding the level at -1 dB. Turn down Master if it stays on.")
{
    set_title("ampie");
    set_default_size(960, 760);

    root_.add_css_class("ampie");
    buildTopBar();
    buildPresets();
    buildAmpPanel();
    buildCabinet();
    buildEffects();
    buildStatusBar();
    root_.append(topBar_);
    root_.append(audioMessage_);
    root_.append(irMessage_);
    root_.append(panel_);
    root_.append(statusBar_);
    set_child(root_);

    audioMessage_.set_name("audio-message");
    audioMessage_.button().set_name("reconnect");
    audioMessage_.button().signal_clicked().connect([this] { engine_.start(); });
    irMessage_.set_name("ir-message");
    irMessage_.button().signal_clicked().connect([this] {
        if (!notice_.empty())
            notice_.clear();
        else
            dismissedIrFailures_ = status_.irFailures;
        irMessage_.show("");  // if there is another problem, it follows with the next status
    });

    savedSession_ = loadSession(sessionFile_, notice_);
    restoreSession(savedSession_, engine_);
    if (const auto* entry = library_.find(savedSession_.sound.name)) {
        try {
            preset_ = library_.load(*entry);
        } catch (const PresetError&) {
            // Its settings are in the session. The file is reported if it is chosen again.
        }
    }
    // Shows presets that have been copied into the folder in the meantime.
    property_is_active().signal_changed().connect([this] {
        if (is_active())
            library_.refresh();
    });

    showControls();
    onStatus(engine_.status());
    timer_ = Glib::signal_timeout().connect(sigc::mem_fun(*this, &MainWindow::onTick), kTickMilliseconds);
}

MainWindow::~MainWindow()
{
    timer_.disconnect();
    if (dialogCancel_)
        dialogCancel_->cancel();
    engine_.waitUntilIdle();
    saveSession(engine_.status());
    if (sessionFailed_)
        g_printerr("ampie: %s\n", notice_.c_str());
}

// --- Construction -----------------------------------------------------------

void MainWindow::buildTopBar()
{
    topBar_.add_css_class("top-bar");

    input_.set_name("input");
    input_.set_hexpand(true);
    input_.signal_chosen().connect([this](std::size_t i) {
        if (i < status_.inputs.size())  // not the entry for a missing device
            engine_.selectInput(status_.inputs[i].port);
    });
    output_.set_name("output");
    output_.set_hexpand(true);
    output_.signal_chosen().connect([this](std::size_t i) {
        if (i < status_.outputs.size())
            engine_.selectOutput(status_.outputs[i].left, status_.outputs[i].right);
    });
    buffer_.set_name("buffer");
    buffer_.set_tooltip_text("Smaller buffers respond faster, but are more likely to crackle. The server may use "
                             "another size: the status bar shows the actual one.");
    buffer_.signal_chosen().connect([this](std::size_t i) { engine_.requestBufferSize(kBufferSizes.at(i)); });

    bypass_.set_name("bypass");
    bypass_.add_css_class("bypass");
    bypass_.set_tooltip_text("Pass the guitar through unprocessed");
    bypass_.signal_toggled().connect([this] {
        if (!updating_)
            engine_.params().setBypass(bypass_.get_active());
    });

    muteAction_ = add_action("toggle-mute", [this] {
        engine_.params().setMuted(!engine_.params().muted());
        showMute(status_.running);
    });
    mute_.set_name("mute");
    mute_.add_css_class("mute");
    mute_.set_action_name("win.toggle-mute");
    muteLabel_.set_width_chars(7);  // the same width for both texts
    muteContent_.set_halign(Gtk::Align::CENTER);
    muteContent_.append(muteIcon_);
    muteContent_.append(muteLabel_);
    mute_.set_child(muteContent_);

    topBar_.append(captionFor(input_, "Input"));
    topBar_.append(input_);
    topBar_.append(captionFor(output_, "Output"));
    topBar_.append(output_);
    topBar_.append(captionFor(buffer_, "Buffer"));
    topBar_.append(buffer_);
    topBar_.append(bypass_);
    topBar_.append(mute_);
}

void MainWindow::buildAmpPanel()
{
    voicingBox_.add_css_class("linked");
    voicingBox_.set_margin_end(12);
    for (std::size_t i = 0; i < voicings_.size(); ++i) {
        auto& button = voicings_[i];
        button.set_label(kVoicingNames[i]);
        button.set_name("voicing-" + std::string(voicingKey(static_cast<Voicing>(i))));
        button.add_css_class("voicing");
        if (i > 0)
            button.set_group(voicings_[0]);
        button.signal_toggled().connect([this, i] {
            if (!updating_ && voicings_[i].get_active())
                engine_.params().setVoicing(static_cast<Voicing>(i));
        });
        voicingBox_.append(button);
    }
    soundRow_.append(voicingBox_);
    soundRow_.append(captionFor(presets_, "Preset"));
    soundRow_.append(presets_);
    soundRow_.append(savePreset_);
    soundRow_.append(deletePreset_);

    knobRow_.set_homogeneous(true);
    knobRow_.set_vexpand(true);
    for (const ParamId id : kKnobOrder) {
        auto& knob = *knobs_.emplace_back(std::make_unique<Knob>(paramInfo(id)));
        knob.signal_changed().connect([this, id](float value) { engine_.params().set(id, value); });
        knobRow_.append(knob);
    }

    face_.add_css_class("face");
    face_.set_hexpand(true);
    face_.append(soundRow_);
    face_.append(knobRow_);
    face_.append(cabinet_);

    // The amplifier and its effects scroll together if the window is too small. The
    // meters and the mute button always stay in view.
    column_.append(face_);
    scroller_.set_name("scroller");
    scroller_.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    scroller_.set_hexpand(true);
    scroller_.set_min_content_height(200);
    scroller_.set_child(column_);

    panel_.add_css_class("panel");
    panel_.set_vexpand(true);
    panel_.append(inputMeter_);
    panel_.append(scroller_);
    panel_.append(outputMeter_);
}

void MainWindow::buildPresets()
{
    presets_.set_name("preset");
    presets_.set_hexpand(true);
    presets_.set_size_request(140, -1);  // names are cut off, but not entirely
    presets_.signal_chosen().connect(sigc::mem_fun(*this, &MainWindow::loadPreset));

    saveName_.set_name("preset-name");
    saveName_.set_max_length(60);
    saveName_.set_width_chars(28);
    saveName_.signal_changed().connect(sigc::mem_fun(*this, &MainWindow::showSaveHint));
    saveName_.signal_activate().connect(sigc::mem_fun(*this, &MainWindow::savePreset));
    saveHint_.add_css_class("caption");
    saveHint_.set_xalign(0.0f);
    saveHint_.set_wrap(true);
    saveHint_.set_max_width_chars(34);
    saveConfirm_.set_name("save-preset-confirm");
    saveConfirm_.signal_clicked().connect(sigc::mem_fun(*this, &MainWindow::savePreset));
    auto& nameCaption = captionFor(saveName_, "Preset name");
    nameCaption.set_xalign(0.0f);
    saveBox_.append(nameCaption);
    saveBox_.append(saveName_);
    saveBox_.append(saveHint_);
    saveBox_.append(saveConfirm_);
    savePopover_.set_child(saveBox_);
    savePopover_.signal_show().connect([this] {
        saveName_.set_text(presetName());
        showSaveHint();
        saveName_.grab_focus();  // also selects the text
    });
    savePreset_.set_name("save-preset");
    savePreset_.set_child(*Gtk::make_managed<Gtk::Label>("Save…"));  // set_label() would add an arrow
    savePreset_.set_tooltip_text("Save the controls and the cabinet as a preset");
    savePreset_.set_popover(savePopover_);

    deleteQuestion_.set_xalign(0.0f);
    deleteQuestion_.set_wrap(true);
    deleteQuestion_.set_wrap_mode(Pango::WrapMode::WORD_CHAR);
    deleteQuestion_.set_max_width_chars(34);
    deleteConfirm_.set_name("delete-preset-confirm");
    deleteConfirm_.signal_clicked().connect(sigc::mem_fun(*this, &MainWindow::deletePreset));
    deleteBox_.append(deleteQuestion_);
    deleteBox_.append(deleteConfirm_);
    deletePopover_.set_child(deleteBox_);
    deletePopover_.signal_show().connect([this] {
        const auto* entry = library_.find(presetName());
        deleteQuestion_.set_text("Delete the preset \"" + presetName() + "\"?" +
                                 (entry && entry->hidesStarter ? " The built-in preset of this name will be back." : ""));
    });
    deletePreset_.set_name("delete-preset");
    deletePreset_.set_child(*Gtk::make_managed<Gtk::Label>("Delete…"));
    deletePreset_.set_popover(deletePopover_);
}

void MainWindow::buildCabinet()
{
    cabinet_.add_css_class("cabinet");
    cabinetTitle_.add_css_class("caption");
    cabinetTitle_.set_mnemonic_widget(cabinetSwitch_);
    cabinetSwitch_.set_name("cabinet");
    cabinetSwitch_.set_valign(Gtk::Align::CENTER);
    cabinetSwitch_.set_tooltip_text("Speaker cabinet on or off. Switch it off if you use a real guitar cabinet.");
    cabinetSwitch_.property_active().signal_changed().connect([this] {
        if (!updating_)
            engine_.params().setCabEnabled(cabinetSwitch_.get_active());
    });

    cabinetName_.set_name("cabinet-name");
    cabinetName_.add_css_class("cabinet-name");
    cabinetName_.set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    cabinetName_.set_xalign(0.0f);
    cabinetName_.set_hexpand(true);

    loadIr_.set_tooltip_text("Load a cabinet impulse response from a WAV file");
    loadIr_.signal_clicked().connect(sigc::mem_fun(*this, &MainWindow::openIrDialog));
    clearIr_.set_name("clear-ir");
    clearIr_.set_tooltip_text("Go back to the built-in cabinet");
    clearIr_.signal_clicked().connect([this] { engine_.clearIr(); });

    cabinet_.append(cabinetTitle_);
    cabinet_.append(cabinetSwitch_);
    cabinet_.append(cabinetName_);
    cabinet_.append(loadIr_);
    cabinet_.append(clearIr_);
}

void MainWindow::buildEffects()
{
    for (std::size_t row = 0; row < effectRows_.size(); ++row) {
        effectRows_[row].set_spacing(12);
        for (const EffectSpec& spec : effectSpecs()[row])
            effectRows_[row].append(*effects_.emplace_back(std::make_unique<EffectSection>(spec, engine_.params())));
        column_.append(effectRows_[row]);
    }
}

void MainWindow::buildStatusBar()
{
    statusBar_.add_css_class("status-bar");
    rateText_.set_name("status-rate");
    bufferText_.set_name("status-buffer");
    latencyText_.set_tooltip_text("As reported by the audio server. The delay you hear can be longer, because not all "
                                  "devices report their own.");
    xrunText_.set_tooltip_text("Dropouts since the connection was made. If this keeps rising, choose a larger buffer.");
    xrunText_.set_hexpand(true);
    xrunText_.set_halign(Gtk::Align::END);
    for (auto* text : {&rateText_, &bufferText_, &latencyText_, &loadText_, &xrunText_})
        statusBar_.append(*text);
}

// --- Showing the engine's state ---------------------------------------------

void MainWindow::showControls()
{
    updating_ = true;
    const auto& params = engine_.params();
    for (const auto& knob : knobs_)
        knob->setValue(params.get(knob->info().id));
    voicings_[static_cast<std::size_t>(params.voicing())].set_active(true);
    cabinetSwitch_.set_active(params.cabEnabled());
    for (const auto& effect : effects_)
        effect->showControls();
    bypass_.set_active(params.bypass());
    updating_ = false;
}

bool MainWindow::onTick()
{
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - lastTick_).count();
    lastTick_ = now;
    inputMeter_.update(engine_.takeInputPeak(), seconds);
    outputMeter_.update(engine_.takeOutputPeak(), seconds);

    if (++ticks_ % kTicksPerStatus == 0)
        onStatus(engine_.status());
    // Now and then, so that little is lost if the program is not closed properly.
    // While requests are waiting, the status does not show them yet.
    if (ticks_ % kTicksPerSessionCheck == 0 && status_.settled)
        saveSession(status_);
    return true;
}

void MainWindow::onStatus(const EngineStatus& status)
{
    status_ = status;

    input_.show(inputChoices(status));
    output_.show(outputChoices(status));
    buffer_.show(bufferChoices(status));
    if (status.running && status.requestedBufferSize == 0 &&
        std::find(kBufferSizes.begin(), kBufferSizes.end(), status.bufferSize) == kBufferSizes.end())
        engine_.requestBufferSize(kFallbackBufferSize);
    showMute(status.running);

    // While connecting, the devices are briefly reported as not connected, so
    // wait until a problem has been seen twice.
    std::string problem = audioProblem(status);
    if (problem.empty() || problem == lastProblem_)
        audioMessage_.show(problem);
    lastProblem_ = std::move(problem);

    if (!notice_.empty())
        irMessage_.show(notice_);
    else
        irMessage_.show(status.irFailures != dismissedIrFailures_ ? irProblem(status) : "");
    cabinetName_.set_text(cabinetText(status));
    cabinetName_.set_tooltip_text(status.chosenIr().string());
    clearIr_.set_sensitive(!status.chosenIr().empty());
    showPresets();
    for (const auto& effect : effects_)
        effect->showMode();

    const StatusTexts texts = statusTexts(status);
    rateText_.set_text(texts.sampleRate);
    bufferText_.set_text(texts.buffer);
    latencyText_.set_text(texts.latency);
    loadText_.set_text(texts.load);
    xrunText_.set_text(texts.xruns);
}

/// The engine mutes itself at times, so this always shows its own state.
void MainWindow::showMute(bool running)
{
    const bool muted = engine_.params().muted();
    muteAction_->set_enabled(running);
    const char* text = muted ? "Unmute" : "Mute";
    if (muteLabel_.get_text() == text)
        return;
    muteLabel_.set_text(text);
    muteIcon_.set_from_icon_name(muted ? "audio-volume-muted-symbolic" : "audio-volume-high-symbolic");
    mute_.set_tooltip_text(muted ? "Sound is off. Turn your speakers down first, then click for sound (Ctrl+M)"
                                 : "Sound is on. Click to silence the output (Ctrl+M)");
    if (muted)
        mute_.add_css_class("muted");
    else
        mute_.remove_css_class("muted");
}

// --- Presets and the session ------------------------------------------------

void MainWindow::showPresets()
{
    if (preset_ && status_.settled)
        presetChanged_ = engine_.params().snapshot() != preset_->settings || status_.chosenIr() != preset_->irPath;

    std::vector<std::string> names;
    for (const auto& entry : library_.entries())
        names.push_back(entry.name);
    presets_.show(presetChoices(names, presetName(), presetChanged_));
    presets_.showAgain();  // in case the preset chosen could not be loaded

    const auto* entry = library_.find(presetName());
    const bool deletable = entry && !entry->isStarter();
    deletePreset_.set_sensitive(deletable);
    deletePreset_.set_tooltip_text(entry && !deletable ? "Built-in presets cannot be deleted"
                                                       : "Delete the preset chosen last");
}

/// The list itself follows with the next status, because it must not be changed
/// while it is reporting a choice.
void MainWindow::loadPreset(std::size_t position)
{
    // By name, because the library may have changed since the list was shown.
    const std::string name = presets_.choices().labels.at(position);
    notice_.clear();
    try {
        const auto* entry = library_.find(name);
        if (!entry)
            throw PresetError("it is no longer there");
        preset_ = library_.load(*entry);
    } catch (const PresetError& e) {
        notice_ = "The preset \"" + name + "\" was not loaded: " + e.what() + ".";
        return;
    }
    presetChanged_ = false;
    engine_.params().apply(preset_->settings);
    if (preset_->irPath.empty())
        engine_.clearIr();
    else
        engine_.restoreIr(preset_->irPath);
    showControls();
}

void MainWindow::showSaveHint()
{
    const std::string name = PresetLibrary::cleanName(saveName_.get_text().raw());
    const auto* entry = library_.find(name);
    const char* hint = "Stores the controls and the cabinet, but not the audio devices.";
    if (entry && entry->isStarter())
        hint = "Takes the place of the built-in preset. Delete it later to get the original back.";
    else if (entry)
        hint = "Replaces your preset of this name.";
    saveHint_.set_text(hint);
    saveConfirm_.set_label(entry ? "Replace" : "Save");
    saveConfirm_.set_sensitive(!name.empty());
}

void MainWindow::savePreset()
{
    const std::string name = PresetLibrary::cleanName(saveName_.get_text().raw());
    if (name.empty())
        return;
    savePopover_.popdown();
    notice_.clear();
    engine_.waitUntilIdle();  // an IR chosen a moment ago belongs to the preset
    try {
        library_.save({name, engine_.params().snapshot(), engine_.status().chosenIr().string()});
        if (const auto* entry = library_.find(name)) {
            preset_ = library_.load(*entry);
            presetChanged_ = false;
        }
    } catch (const PresetError& e) {
        notice_ = "The preset was not saved: " + std::string(e.what()) + ".";
    }
    onStatus(engine_.status());
}

void MainWindow::deletePreset()
{
    deletePopover_.popdown();
    notice_.clear();
    try {
        if (const auto* entry = library_.find(presetName()))
            library_.remove(*entry);
        preset_.reset();
    } catch (const PresetError& e) {
        notice_ = "The preset was not deleted: " + std::string(e.what()) + ".";
    }
    onStatus(engine_.status());
}

void MainWindow::saveSession(const EngineStatus& status)
{
    const Session session = captureSession(engine_, status, presetName());
    if (session == savedSession_)
        return;
    try {
        ampie::saveSession(session, sessionFile_);
        savedSession_ = session;
        sessionFailed_ = false;
    } catch (const SessionError& e) {
        // It is tried again, but reported only once.
        if (!sessionFailed_)
            notice_ = "The current settings could not be saved: " + std::string(e.what()) + ".";
        sessionFailed_ = true;
    }
}

// --- Impulse responses ------------------------------------------------------

void MainWindow::openIrDialog()
{
    const auto wav = Gtk::FileFilter::create();
    wav->set_name("WAV files");
    wav->add_suffix("wav");
    const auto all = Gtk::FileFilter::create();
    all->set_name("All files");
    all->add_pattern("*");
    const auto filters = Gio::ListStore<Gtk::FileFilter>::create();
    filters->append(wav);
    filters->append(all);

    const auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Load a cabinet impulse response");
    dialog->set_filters(filters);
    dialog->set_default_filter(wav);
    if (!status_.irPath.empty())
        dialog->set_initial_folder(Gio::File::create_for_path(status_.irPath.parent_path().string()));

    dialogCancel_ = Gio::Cancellable::create();
    // mem_fun, unlike a lambda, is disconnected if the window goes away first.
    dialog->open(*this, sigc::bind(sigc::mem_fun(*this, &MainWindow::onIrChosen), dialog), dialogCancel_);
}

void MainWindow::onIrChosen(const Glib::RefPtr<Gio::AsyncResult>& result, const Glib::RefPtr<Gtk::FileDialog>& dialog)
{
    notice_.clear();
    try {
        const std::string path = dialog->open_finish(result)->get_path();
        if (path.empty())
            notice_ = "Only files on this computer can be loaded. Copy the file to a local folder first.";
        else
            engine_.loadIr(path);
    } catch (const Gtk::DialogError& e) {
        if (e.code() == Gtk::DialogError::FAILED)
            notice_ = "The file dialog could not be opened: " + std::string(e.what());
        // Otherwise the user has closed it.
    } catch (const Glib::Error& e) {
        notice_ = "The file could not be opened: " + std::string(e.what());
    }
}

}  // namespace ampie
