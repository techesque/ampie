// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The presets on offer: the user's own, one file each in a folder, and the
// starter presets, which are part of the program and cannot be deleted.
#pragma once

#include "dsp/preset.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ampie {

class PresetLibrary {
public:
    struct Entry {
        std::string name;  // as shown; no two entries have the same
        std::filesystem::path file;  // empty for a starter preset
        bool hidesStarter = false;   // takes the place of a starter preset of the same name

        bool isStarter() const { return file.empty(); }
    };

    /// The folder need not exist until something is saved.
    PresetLibrary(std::filesystem::path folder, std::vector<Preset> starters);

    /// Looks at the folder again. Files that are not valid presets are listed as
    /// well, under their file names, so that load() can say what is wrong.
    void refresh();

    /// In alphabetical order.
    const std::vector<Entry>& entries() const { return entries_; }
    /// The entry of this name, or null. Valid until the entries change.
    const Entry* find(std::string_view name) const;

    /// All of these throw PresetError with a readable message.
    /// The result has the entry's name and, if it has an IR, a full path to it.
    Preset load(const Entry& entry) const;
    /// Replaces the user's preset of the same name, if there is one.
    void save(const Preset& preset);
    void remove(const Entry& entry);

    /// One line without surrounding spaces, or empty if nothing is left.
    static std::string cleanName(std::string_view name);

private:
    std::filesystem::path unusedFile(const std::string& name) const;

    std::filesystem::path folder_;
    std::vector<Preset> starters_;
    std::vector<Entry> entries_;
};

/// The presets built into the program.
std::vector<Preset> starterPresets();

}  // namespace ampie
