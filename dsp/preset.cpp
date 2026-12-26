// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/preset.hpp"

#include "dsp/text_file.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

namespace ampie {

namespace {

using nlohmann::json;

constexpr std::string_view kFormat = "ampie-preset";
/// Version 2 added the controls of the effects. Programs that only know version 1
/// reject files with those, so a preset that does without them is still written as
/// version 1, and stays usable there.
constexpr int kPlainVersion = 1;
constexpr int kEffectsVersion = 2;

bool usesEffectParams(const AmpSettings& settings)
{
    const AmpSettings defaults;
    return std::any_of(kParams.begin(), kParams.end(), [&](const ParamInfo& info) {
        return isEffectParam(info.id) && settings[info.id] != defaults[info.id];
    });
}

[[noreturn]] void fail(const std::string& message) { throw PresetError("invalid preset: " + message); }

std::string inQuotes(std::string_view text) { return "\"" + std::string(text) + "\""; }

void requireObject(const json& value, std::string_view what, std::initializer_list<std::string_view> allowedKeys)
{
    if (!value.is_object())
        fail(std::string(what) + " must be an object");
    for (const auto& item : value.items())
        if (std::find(allowedKeys.begin(), allowedKeys.end(), item.key()) == allowedKeys.end())
            fail("unknown key " + inQuotes(item.key()) + " in " + std::string(what));
}

std::string readString(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end())
        return {};
    if (!it->is_string())
        fail(inQuotes(key) + " must be a string");
    return it->get<std::string>();
}

void readParams(const json& params, int version, AmpSettings& settings)
{
    if (!params.is_object())
        fail("\"params\" must be an object");
    for (const auto& item : params.items()) {
        const auto info = std::find_if(kParams.begin(), kParams.end(),
                                       [&](const ParamInfo& p) { return p.key == item.key(); });
        if (info == kParams.end())
            fail("unknown parameter " + inQuotes(item.key()));
        if (isEffectParam(info->id) && version < kEffectsVersion)
            fail(inQuotes(item.key()) + " needs \"version\": " + std::to_string(kEffectsVersion));
        if (!item.value().is_number())
            fail(inQuotes(item.key()) + " must be a number");
        const double exact = item.value().get<double>();
        // Compared as a float, because 0.1 as a double is below a lowest value of 0.1f.
        const float value = std::fabs(exact) < 1e6 ? static_cast<float>(exact) : std::numeric_limits<float>::infinity();
        if (!(value >= info->min && value <= info->max))
            fail(inQuotes(item.key()) + " is out of range");
        settings[info->id] = allowedValue(*info, value);
    }
}

}  // namespace

std::string presetToJson(const Preset& preset)
{
    const bool effects = usesEffectParams(preset.settings);
    json params = json::object();
    for (const auto& info : kParams)
        if (effects || !isEffectParam(info.id))
            params[std::string(info.key)] = preset.settings[info.id];

    const json root = {
        {"format", kFormat},
        {"version", effects ? kEffectsVersion : kPlainVersion},
        {"name", preset.name},
        {"voicing", voicingKey(preset.settings.voicing)},
        {"params", params},
        {"cab", {{"enabled", preset.settings.cabEnabled}, {"ir", preset.irPath}}},
    };
    try {
        return root.dump(2) + "\n";
    } catch (const json::exception&) {
        throw PresetError("cannot save preset: a name or path is not valid UTF-8");
    }
}

Preset presetFromJson(std::string_view text)
{
    json root;
    try {
        root = json::parse(text);
    } catch (const json::exception&) {
        fail("not valid JSON");
    }

    requireObject(root, "the preset", {"format", "version", "name", "voicing", "params", "cab"});
    if (readString(root, "format") != kFormat)
        fail("this is not an ampie preset");
    const auto version = root.find("version");
    if (version == root.end() || !version->is_number_integer())
        fail("the version is missing");
    if (*version != kPlainVersion && *version != kEffectsVersion)
        fail("unsupported version " + version->dump());

    Preset preset;
    preset.name = readString(root, "name");

    if (root.contains("voicing")) {
        const std::string key = readString(root, "voicing");
        const auto voicing = voicingFromKey(key);
        if (!voicing)
            fail("unknown voicing " + inQuotes(key));
        preset.settings.voicing = *voicing;
    }
    if (const auto params = root.find("params"); params != root.end())
        readParams(*params, version->get<int>(), preset.settings);
    if (const auto cab = root.find("cab"); cab != root.end()) {
        requireObject(*cab, "\"cab\"", {"enabled", "ir"});
        if (const auto enabled = cab->find("enabled"); enabled != cab->end()) {
            if (!enabled->is_boolean())
                fail("\"enabled\" must be true or false");
            preset.settings.cabEnabled = enabled->get<bool>();
        }
        preset.irPath = readString(*cab, "ir");
    }
    return preset;
}

void savePreset(const Preset& preset, const std::filesystem::path& path)
{
    const std::string text = presetToJson(preset);
    try {
        writeTextFile(path, text);
    } catch (const std::runtime_error& e) {
        throw PresetError(e.what());
    }
}

Preset loadPreset(const std::filesystem::path& path)
{
    std::string text;
    try {
        text = readTextFile(path);
    } catch (const std::runtime_error& e) {
        throw PresetError(e.what());
    }
    return presetFromJson(text);
}

std::filesystem::path irFile(const Preset& preset, const std::filesystem::path& presetFile)
{
    if (preset.irPath.empty())
        return {};
    return presetFile.parent_path() / preset.irPath;  // an absolute path stays as it is
}

}  // namespace ampie
