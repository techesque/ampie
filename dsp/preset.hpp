// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Preset files: JSON, strictly validated. Not for the audio thread.
#pragma once

#include "dsp/params.hpp"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ampie {

struct Preset {
    std::string name;
    AmpSettings settings;
    std::string irPath;  // empty means the built-in cabinet

    bool operator==(const Preset&) const = default;
};

struct PresetError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Written as version 1, which older programs can read, unless a control of an effect
/// differs from its default.
std::string presetToJson(const Preset& preset);

/// Settings missing from the file keep their defaults. Anything malformed,
/// out of range or unrecognised throws PresetError with a readable message.
Preset presetFromJson(std::string_view text);

/// A failure cannot leave a half-written preset behind.
void savePreset(const Preset& preset, const std::filesystem::path& path);
Preset loadPreset(const std::filesystem::path& path);

/// Where a preset's IR is. A relative path starts at the preset file's folder.
/// Empty means the built-in cabinet.
std::filesystem::path irFile(const Preset& preset, const std::filesystem::path& presetFile);

}  // namespace ampie
