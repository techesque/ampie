// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/preset_library.hpp"

#include <glibmm.h>
#include <gio/gio.h>

#include <algorithm>
#include <memory>
#include <system_error>
#include <utility>

namespace ampie {

namespace {

constexpr const char* kExtension = ".json";
/// In bytes. File systems allow 255, which has to include the extensions.
constexpr std::size_t kLongestFileName = 120;

bool isControl(char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7f; }

}  // namespace

PresetLibrary::PresetLibrary(std::filesystem::path folder, std::vector<Preset> starters)
    : folder_(std::move(folder)), starters_(std::move(starters))
{
    refresh();
}

std::string PresetLibrary::cleanName(std::string_view name)
{
    std::string clean(name);
    std::replace_if(clean.begin(), clean.end(), isControl, ' ');
    clean.erase(0, clean.find_first_not_of(' '));
    clean.erase(clean.find_last_not_of(' ') + 1);
    return clean;
}

void PresetLibrary::refresh()
{
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (std::filesystem::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == kExtension && !it->path().filename().string().starts_with('.'))
            files.push_back(it->path());
    std::sort(files.begin(), files.end());  // so that duplicate names are always resolved in the same way

    entries_.clear();
    for (const auto& file : files) {
        const std::string fileName = Glib::filename_display_name(file.stem().string());
        std::string name;
        try {
            name = cleanName(loadPreset(file).name);
        } catch (const PresetError&) {
            // load() reports it, if the user chooses this preset.
        }
        if (name.empty())
            name = cleanName(fileName);
        if (find(name))
            name += " (" + cleanName(fileName) + ")";
        for (const std::string base = name; find(name);)
            name += "*";
        entries_.push_back({name, file});
    }
    for (const auto& starter : starters_) {
        const auto same = std::find_if(entries_.begin(), entries_.end(),
                                       [&](const Entry& entry) { return entry.name == starter.name; });
        if (same != entries_.end())
            same->hidesStarter = true;
        else
            entries_.push_back({starter.name, {}});
    }
    std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
        const auto key = [](const Entry& entry) {
            return std::pair(Glib::ustring(entry.name).casefold_collate_key(), entry.name);
        };
        return key(a) < key(b);
    });
}

const PresetLibrary::Entry* PresetLibrary::find(std::string_view name) const
{
    const auto found =
        std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.name == name; });
    return found == entries_.end() ? nullptr : &*found;
}

Preset PresetLibrary::load(const Entry& entry) const
{
    if (entry.isStarter()) {
        const auto starter = std::find_if(starters_.begin(), starters_.end(),
                                          [&](const Preset& preset) { return preset.name == entry.name; });
        if (starter == starters_.end())
            throw PresetError("there is no built-in preset of this name");
        return *starter;
    }
    Preset preset = loadPreset(entry.file);
    preset.name = entry.name;
    preset.irPath = irFile(preset, entry.file).string();
    return preset;
}

void PresetLibrary::save(const Preset& preset)
{
    Preset named = preset;
    named.name = cleanName(preset.name);
    if (named.name.empty())
        throw PresetError("the preset needs a name");

    refresh();  // the folder may have changed since
    const Entry* existing = find(named.name);
    const auto file = existing && !existing->isStarter() ? existing->file : unusedFile(named.name);
    std::error_code ignored;  // writing the file fails as well, with a better message
    std::filesystem::create_directories(folder_, ignored);
    savePreset(named, file);
    refresh();
}

void PresetLibrary::remove(const Entry& entry)
{
    if (entry.isStarter())
        throw PresetError("built-in presets cannot be deleted");
    const auto file = entry.file;  // refresh() replaces the entries
    std::error_code error;
    std::filesystem::remove(file, error);
    if (error)
        throw PresetError("cannot delete \"" + file.string() + "\": " + error.message());
    refresh();
}

std::filesystem::path PresetLibrary::unusedFile(const std::string& name) const
{
    std::string stem = name;
    std::replace(stem.begin(), stem.end(), '/', '-');
    if (stem.starts_with('.'))  // it would be hidden, or even mean a folder
        stem[0] = '_';
    if (stem.size() > kLongestFileName) {
        std::size_t end = kLongestFileName;
        while ((static_cast<unsigned char>(stem[end]) & 0xc0) == 0x80)  // not in the middle of a character
            --end;
        stem.resize(end);
    }
    auto file = folder_ / (stem + kExtension);
    std::error_code ignored;
    for (int i = 2; std::filesystem::exists(std::filesystem::symlink_status(file, ignored)); ++i)
        file = folder_ / (stem + " " + std::to_string(i) + kExtension);
    return file;
}

std::vector<Preset> starterPresets()
{
    std::vector<Preset> presets;
    for (const char* name : {"clean", "crunch", "lead"}) {
        const std::string path = std::string("/org/ampie/presets/") + name + kExtension;
        const std::unique_ptr<GBytes, decltype(&g_bytes_unref)> bytes(
            g_resources_lookup_data(path.c_str(), G_RESOURCE_LOOKUP_FLAGS_NONE, nullptr), g_bytes_unref);
        if (!bytes)
            continue;
        gsize size = 0;
        const auto* text = static_cast<const char*>(g_bytes_get_data(bytes.get(), &size));
        presets.push_back(presetFromJson({text, size}));
    }
    return presets;
}

}  // namespace ampie
