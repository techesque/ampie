// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/preset.hpp"
#include "tests/check.hpp"
#include "tests/temp_dir.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <string>

using namespace ampie;
using namespace test;

TEST_CASE(preset_round_trip)
{
    const TempDir dir;
    for (const Voicing voicing : {Voicing::clean, Voicing::crunch, Voicing::lead}) {
        for (const float position : {0.0f, 0.1f, 1.0f / 3.0f, 1.0f}) {
            Preset preset;
            preset.name = "Ünïcode \"quoted\" \\ name\n";
            preset.settings.voicing = voicing;
            preset.settings.cabEnabled = position > 0.5f;
            for (const auto& info : kParams)  // the effects too, so this is version 2
                preset.settings[info.id] = allowedValue(info, info.min + (info.max - info.min) * position);
            preset.irPath = "/some where/cab #1.wav";
            savePreset(preset, dir / "p.json");
            CHECK(loadPreset(dir / "p.json") == preset);
        }
    }
    CHECK(!std::filesystem::exists(dir / "p.json.tmp"));

    // Settings left out keep their defaults.
    CHECK(presetFromJson(R"({"format": "ampie-preset", "version": 1})") == Preset{});

    CHECK_THROWS(savePreset(Preset{}, dir / "missing/p.json"), PresetError);
    Preset badText;
    badText.name = "\xff\xfe";
    CHECK_THROWS(savePreset(badText, dir / "q.json"), PresetError);
    CHECK(!std::filesystem::exists(dir / "q.json"));
}

TEST_CASE(preset_versions)
{
    const auto contains = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };

    // A file from before there were effects.
    const std::string old = R"({
      "format": "ampie-preset", "version": 1, "name": "Old", "voicing": "lead",
      "params": {"input": 1, "gate": -60, "gain": 6.5, "bass": 5.5, "mid": 6, "treble": 5, "presence": 3.5, "master": -7},
      "cab": {"enabled": false, "ir": "old.wav"}
    })";
    const Preset preset = presetFromJson(old);
    Preset expected;
    expected.name = "Old";
    expected.irPath = "old.wav";
    expected.settings.voicing = Voicing::lead;
    expected.settings.cabEnabled = false;
    const std::array<float, kAmpParamCount> values{1.0f, -60.0f, 6.5f, 5.5f, 6.0f, 5.0f, 3.5f, -7.0f};
    std::copy(values.begin(), values.end(), expected.settings.values.begin());
    CHECK(preset == expected);  // which has the defaults for the effects
    for (const auto& info : kParams)
        CHECK(!isEffectParam(info.id) || preset.settings[info.id] == info.def);

    // It is written as version 1 again, without any new key, for older programs.
    CHECK(contains(presetToJson(preset), "\"version\": 1"));
    for (const auto& info : kParams)
        CHECK_MSG(contains(presetToJson(preset), ("\"" + std::string(info.key) + "\"").c_str()) != isEffectParam(info.id),
                  std::string(info.key));

    // Changing any control of an effect makes it version 2, even with the effect off.
    for (const auto& info : kParams) {
        if (!isEffectParam(info.id))
            continue;
        Preset changed = preset;
        changed.settings[info.id] = info.def == info.max ? info.min : info.max;
        const std::string text = presetToJson(changed);
        CHECK_MSG(contains(text, "\"version\": 2") && contains(text, "\"room_damping\""), std::string(info.key));
        CHECK_MSG(presetFromJson(text) == changed, std::string(info.key));
    }

    // Version 2 does not have to contain them all, and switches become whole.
    const auto version2 = [](const std::string& params) {
        return presetFromJson(R"({"format": "ampie-preset", "version": 2, "params": {)" + params + "}}").settings;
    };
    CHECK(version2("") == AmpSettings{});
    CHECK(version2(R"("chorus_on": 1)")[ParamId::chorusOn] == 1.0f);
    CHECK(version2(R"("chorus_on": 0.7, "trem_mode": 0.4)")[ParamId::chorusOn] == 1.0f);
    CHECK(version2(R"("chorus_on": 0.7, "trem_mode": 0.4)")[ParamId::tremMode] == 0.0f);

    // Out of range, for every new control, and of the wrong kind.
    for (const auto& info : kParams) {
        if (!isEffectParam(info.id))
            continue;
        const std::string key = "\"" + std::string(info.key) + "\": ";
        CHECK_MSG(version2(key + std::to_string(info.max))[info.id] == info.max, key);
        CHECK_MSG(version2(key + std::to_string(info.min))[info.id] == info.min, key);
        CHECK_THROWS(version2(key + std::to_string(info.max + 0.1f)), PresetError);
        CHECK_THROWS(version2(key + std::to_string(info.min - 0.1f)), PresetError);
        CHECK_THROWS(version2(key + "true"), PresetError);
        // As an older program would, and with the reason.
        try {
            presetFromJson(R"({"format": "ampie-preset", "version": 1, "params": {)" + key + "1}}");
            CHECK_MSG(false, key + " accepted in version 1");
        } catch (const PresetError& e) {
            CHECK_MSG(contains(e.what(), "needs \"version\": 2"), e.what());
        }
    }
}

TEST_CASE(preset_ir_file)
{
    Preset preset;
    CHECK(irFile(preset, "/presets/p.json").empty());
    preset.irPath = "irs/cab.wav";
    CHECK(irFile(preset, "/presets/p.json") == "/presets/irs/cab.wav");
    CHECK(irFile(preset, "p.json") == "irs/cab.wav");
    preset.irPath = "/elsewhere/cab.wav";
    CHECK(irFile(preset, "/presets/p.json") == "/elsewhere/cab.wav");
}

TEST_CASE(preset_rejects_malformed)
{
    const auto with = [](const std::string& rest) { return R"({"format": "ampie-preset", "version": 1, )" + rest + "}"; };
    CHECK(presetFromJson(with(R"("params": {"gain": 7})")).settings[ParamId::gain] == 7.0f);

    const std::string bad[] = {
        "",
        "not json",
        "[]",
        "null",
        "{",
        "{}",
        R"({"format": "something-else", "version": 1})",
        R"({"format": "ampie-preset"})",
        R"({"format": "ampie-preset", "version": 0})",
        R"({"format": "ampie-preset", "version": 3})",
        R"({"format": "ampie-preset", "version": "1"})",
        R"({"format": 5, "version": 1})",
        with(R"("name": 5)"),
        with(R"("voicing": "fuzz")"),
        with(R"("voicing": 1)"),
        with(R"("params": [])"),
        with(R"("params": {"gain": "7"})"),
        with(R"("params": {"gain": null})"),
        with(R"("params": {"gain": 10.5})"),
        with(R"("params": {"gain": -1})"),
        with(R"("params": {"gain": 1e999})"),
        with(R"("params": {"gian": 5})"),
        with(R"("cab": true)"),
        with(R"("cab": {"enabled": 1})"),
        with(R"("cab": {"ir": 3})"),
        with(R"("surprise": 1)"),
        with(R"("name": "x")") + "trailing",
        std::string(100000, '['),
    };
    for (const auto& text : bad) {
        bool rejected = false;
        try {
            presetFromJson(text);
        } catch (const PresetError&) {
            rejected = true;
        }
        CHECK_MSG(rejected, "accepted " + text.substr(0, 90));
    }

    const TempDir dir;
    CHECK_THROWS(loadPreset(dir / "missing.json"), PresetError);
    CHECK_THROWS(loadPreset(dir / "."), PresetError);
    std::ofstream(dir / "big.json") << std::string(2 << 20, ' ');
    CHECK_THROWS(loadPreset(dir / "big.json"), PresetError);
}

TEST_CASE(param_bank)
{
    ParamBank bank;
    CHECK(bank.snapshot() == AmpSettings{});
    bank.set(ParamId::gain, 99.0f);
    CHECK(bank.get(ParamId::gain) == 10.0f);
    bank.set(ParamId::gain, std::numeric_limits<float>::quiet_NaN());
    bank.set(ParamId::gain, std::numeric_limits<float>::infinity());
    CHECK(bank.get(ParamId::gain) == 10.0f);
    for (const auto& info : kParams)
        CHECK(allowedValue(info, info.def) == info.def && info.min < info.max);

    // Switches and modes are always 0 or 1.
    for (const ParamId id : {ParamId::roomOn, ParamId::tremMode}) {
        for (const float value : {-3.0f, 0.0f, 0.49f, 0.51f, 1.0f, 7.0f}) {
            bank.set(id, value);
            CHECK(bank.get(id) == (value > 0.5f ? 1.0f : 0.0f) && bank.isOn(id) == (value > 0.5f));
        }
    }
    for (std::size_t i = 0; i < kParamCount; ++i)
        CHECK(static_cast<std::size_t>(kParams[i].id) == i);  // table order matches the enum
}
