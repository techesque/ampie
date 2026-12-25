// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/check.hpp"
#include "tests/temp_dir.hpp"
#include "ui/session.hpp"

#include <filesystem>
#include <fstream>
#include <string>

using namespace ampie;
using namespace test;

namespace {

Session example()
{
    Session session;
    session.sound.name = "Clean";
    session.sound.settings.voicing = Voicing::lead;
    session.sound.settings.cabEnabled = false;
    session.sound.settings[ParamId::gain] = 7.3f;
    session.sound.settings[ParamId::gate] = -90.0f;
    session.sound.irPath = "/media/stick/cab.wav";
    session.input = "USB Audio:capture_FL";
    session.outputLeft = "Speakers:playback_FL";
    session.outputRight = "Speakers:playback_FR";
    session.bufferSize = 64;
    session.bypass = true;
    return session;
}

}  // namespace

TEST_CASE(session_round_trip)
{
    const TempDir dir;
    const auto file = dir / "new/folder/session.json";
    std::string problem = "old";
    CHECK(loadSession(file, problem) == Session{} && problem.empty());  // the first start

    saveSession(example(), file);
    CHECK(loadSession(file, problem) == example() && problem.empty());
    saveSession(Session{}, file);
    CHECK(loadSession(file, problem) == Session{} && problem.empty());
    CHECK(sessionToJson(example()).find("mute") == std::string::npos);

    Session badText = example();
    badText.sound.irPath = "/\xff.wav";
    CHECK_THROWS(saveSession(badText, file), SessionError);
    badText = example();
    badText.input = "\xff";
    CHECK_THROWS(saveSession(badText, file), SessionError);
    CHECK(loadSession(file, problem) == Session{} && problem.empty());  // the old file is intact

    std::ofstream(dir / "blocked") << "x";
    CHECK_THROWS(saveSession(example(), dir / "blocked/session.json"), SessionError);
}

TEST_CASE(session_damaged)
{
    const auto with = [](const std::string& rest) { return R"({"format": "ampie-session", "version": 1)" + rest + "}"; };
    CHECK(sessionFromJson(with("")) == Session{});

    const TempDir dir;
    const auto file = dir / "session.json";
    const auto aside = dir / "session-damaged.json";
    const std::string good = sessionToJson(example());
    const std::string bad[] = {
        "",
        "[]",
        "null",
        good.substr(0, good.size() / 2),
        R"({"format": "ampie-preset", "version": 1})",
        R"({"format": 1, "version": 1})",
        R"({"format": "ampie-session"})",
        R"({"format": "ampie-session", "version": 2})",
        with(R"(, "sound": 5)"),
        with(R"(, "sound": {"format": "ampie-preset", "version": 1, "params": {"gain": 99}})"),
        with(R"(, "input": 5)"),
        with(R"(, "bypass": "yes")"),
        with(R"(, "bufferSize": 100)"),
        with(R"(, "bufferSize": -64)"),
        with(R"(, "bufferSize": "64")"),
        with(R"(, "outputLeft": "Speakers:playback_FL")"),
        std::string(100000, '['),
        std::string(2 << 20, ' '),
    };
    for (const auto& text : bad) {
        std::ofstream(file, std::ios::binary) << text;
        std::string problem;
        CHECK_MSG(loadSession(file, problem) == Session{}, text.substr(0, 90));
        CHECK_MSG(problem.find("session-damaged.json") != std::string::npos, text.substr(0, 90));
        CHECK_MSG(!std::filesystem::exists(file) && std::filesystem::file_size(aside) == text.size(),
                  text.substr(0, 90));
    }

    std::filesystem::remove(aside);
    std::filesystem::create_directory(file);
    std::string problem;
    CHECK(loadSession(file, problem) == Session{} && !problem.empty());
}

/// Without a server. test_window.cpp covers the rest.
TEST_CASE(session_engine)
{
    AudioEngine engine;
    CHECK(captureSession(engine, engine.status(), "") == Session{});

    // The IR does not exist here, but must not be forgotten.
    restoreSession(example(), engine);
    engine.waitUntilIdle();
    CHECK(captureSession(engine, engine.status(), "Clean") == example());
    CHECK(engine.status().irPath.empty() && !engine.status().irError.empty());
    CHECK(engine.params().muted());

    engine.clearIr();
    engine.waitUntilIdle();
    CHECK(captureSession(engine, engine.status(), "Clean").sound.irPath.empty());
}
