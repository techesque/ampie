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

std::string presetToJson(const Preset& preset);

/// Settings missing from the file keep their defaults. Anything malformed,
/// out of range or unrecognised throws PresetError with a readable message.
Preset presetFromJson(std::string_view text);

/// Writes to a temporary file and renames it, so a failure cannot leave a
/// half-written preset behind.
void savePreset(const Preset& preset, const std::filesystem::path& path);
Preset loadPreset(const std::filesystem::path& path);

}  // namespace ampie
