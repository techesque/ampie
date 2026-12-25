// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The state of the program from one start to the next: the sound, whether or not
// it was saved as a preset, the devices, the buffer size and bypass. Mute is left
// out on purpose, because the program always starts muted.
#pragma once

#include "audio/audio_engine.hpp"
#include "dsp/preset.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ampie {

struct Session {
    Preset sound;  // named after the preset chosen last, if any
    std::string input;  // JACK port names, empty if none was chosen
    std::string outputLeft;
    std::string outputRight;
    unsigned bufferSize = 0;  // as requested; 0 if no request was made
    bool bypass = false;

    bool operator==(const Session&) const = default;
};

struct SessionError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// These throw SessionError with a readable message.
std::string sessionToJson(const Session& session);
Session sessionFromJson(std::string_view text);

/// Creates the folder if necessary.
void saveSession(const Session& session, const std::filesystem::path& path);

/// Never fails: the defaults take the place of a missing or damaged file. A
/// damaged one is set aside under another name, and explained in `problem`.
Session loadSession(const std::filesystem::path& path, std::string& problem);

Session captureSession(AudioEngine& engine, const EngineStatus& status, const std::string& presetName);
/// Works with or without a server, but best before AudioEngine::start(), which
/// then connects the devices as soon as they appear.
void restoreSession(const Session& session, AudioEngine& engine);

}  // namespace ampie
