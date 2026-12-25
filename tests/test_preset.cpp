// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/preset.hpp"
#include "tests/check.hpp"
#include "tests/temp_dir.hpp"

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
            for (const auto& info : kParams)
                preset.settings[info.id] = info.min + (info.max - info.min) * position;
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
        R"({"format": "ampie-preset", "version": 2})",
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
    for (std::size_t i = 0; i < kParamCount; ++i)
        CHECK(static_cast<std::size_t>(kParams[i].id) == i);  // table order matches the enum
}
