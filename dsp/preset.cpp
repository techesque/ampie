#include "dsp/preset.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <system_error>

namespace ampie {

namespace {

using nlohmann::json;

constexpr std::string_view kFormat = "ampie-preset";
constexpr int kVersion = 1;
constexpr std::uintmax_t kMaxFileSize = 1 << 20;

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

void readParams(const json& params, AmpSettings& settings)
{
    if (!params.is_object())
        fail("\"params\" must be an object");
    for (const auto& item : params.items()) {
        const auto info = std::find_if(kParams.begin(), kParams.end(),
                                       [&](const ParamInfo& p) { return p.key == item.key(); });
        if (info == kParams.end())
            fail("unknown parameter " + inQuotes(item.key()));
        if (!item.value().is_number())
            fail(inQuotes(item.key()) + " must be a number");
        const double value = item.value().get<double>();
        if (!(value >= info->min && value <= info->max))
            fail(inQuotes(item.key()) + " is out of range");
        settings[info->id] = static_cast<float>(value);
    }
}

}  // namespace

std::string presetToJson(const Preset& preset)
{
    json params = json::object();
    for (const auto& info : kParams)
        params[std::string(info.key)] = preset.settings[info.id];

    const json root = {
        {"format", kFormat},
        {"version", kVersion},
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
    if (*version != kVersion)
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
        readParams(*params, preset.settings);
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
    std::filesystem::path temporary = path;
    temporary += ".tmp";

    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();

    std::error_code error;
    if (out)
        std::filesystem::rename(temporary, path, error);
    if (!out || error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw PresetError("cannot write \"" + path.string() + "\"");
    }
}

Preset loadPreset(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error))
        throw PresetError("cannot read \"" + path.string() + "\"");
    if (const auto size = std::filesystem::file_size(path, error); error || size > kMaxFileSize)
        throw PresetError("\"" + path.string() + "\" is too large to be a preset");

    std::ifstream in(path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in)
        throw PresetError("cannot read \"" + path.string() + "\"");
    return presetFromJson(text);
}

}  // namespace ampie
