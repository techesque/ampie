// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/session.hpp"

#include "dsp/text_file.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>
#include <system_error>

namespace ampie {

namespace {

using nlohmann::json;

constexpr std::string_view kFormat = "ampie-session";
constexpr int kVersion = 1;

template <typename Value>
void read(const json& root, const char* key, Value& value)
{
    if (const auto it = root.find(key); it != root.end())
        value = it->get<Value>();
}

}  // namespace

std::string sessionToJson(const Session& session)
{
    try {
        const json root = {
            {"format", kFormat},
            {"version", kVersion},
            {"sound", json::parse(presetToJson(session.sound))},
            {"input", session.input},
            {"outputLeft", session.outputLeft},
            {"outputRight", session.outputRight},
            {"bufferSize", session.bufferSize},
            {"bypass", session.bypass},
        };
        return root.dump(2) + "\n";
    } catch (const std::exception&) {
        throw SessionError("a file or device name is not valid UTF-8");
    }
}

Session sessionFromJson(std::string_view text)
{
    Session session;
    try {
        const json root = json::parse(text);
        if (!root.is_object() || root.value("format", "") != kFormat)
            throw SessionError("this is not an ampie session");
        if (root.value("version", 0) != kVersion)
            throw SessionError("it comes from another version of ampie");
        if (const auto sound = root.find("sound"); sound != root.end())
            session.sound = presetFromJson(sound->dump());
        read(root, "input", session.input);
        read(root, "outputLeft", session.outputLeft);
        read(root, "outputRight", session.outputRight);
        read(root, "bypass", session.bypass);
        int bufferSize = 0;
        read(root, "bufferSize", bufferSize);
        if (bufferSize != 0) {
            const auto size = std::find(kBufferSizes.begin(), kBufferSizes.end(), static_cast<unsigned>(bufferSize));
            if (size == kBufferSizes.end())
                throw SessionError("the buffer size is not one of those on offer");
            session.bufferSize = *size;
        }
    } catch (const json::exception&) {
        throw SessionError("the file is damaged");
    } catch (const PresetError& e) {
        throw SessionError(e.what());
    }
    if (session.outputLeft.empty() != session.outputRight.empty())
        throw SessionError("one side of the output is missing");
    return session;
}

void saveSession(const Session& session, const std::filesystem::path& path)
{
    const std::string text = sessionToJson(session);
    std::error_code ignored;  // writing the file fails as well, with a better message
    std::filesystem::create_directories(path.parent_path(), ignored);
    try {
        writeTextFile(path, text);
    } catch (const std::runtime_error& e) {
        throw SessionError(e.what());
    }
}

Session loadSession(const std::filesystem::path& path, std::string& problem)
{
    problem.clear();
    std::error_code error;
    if (std::filesystem::symlink_status(path, error).type() == std::filesystem::file_type::not_found)
        return {};
    try {
        return sessionFromJson(readTextFile(path));
    } catch (const std::runtime_error& e) {
        problem = "The last settings could not be restored: " + std::string(e.what()) + ".";
    }
    std::filesystem::path aside = path;
    aside.replace_filename(path.stem().string() + "-damaged" + path.extension().string());
    std::filesystem::rename(path, aside, error);
    if (!error)
        problem += " The file was kept as \"" + aside.filename().string() + "\".";
    return {};
}

Session captureSession(AudioEngine& engine, const EngineStatus& status, const std::string& presetName)
{
    Session session;
    session.sound = {presetName, engine.params().snapshot(), status.chosenIr().string()};
    session.input = status.input;
    session.outputLeft = status.outputLeft;
    session.outputRight = status.outputRight;
    session.bufferSize = status.requestedBufferSize;
    session.bypass = engine.params().bypass();
    return session;
}

void restoreSession(const Session& session, AudioEngine& engine)
{
    engine.params().apply(session.sound.settings);
    engine.params().setBypass(session.bypass);
    if (!session.sound.irPath.empty())
        engine.restoreIr(session.sound.irPath);
    if (session.bufferSize != 0)
        engine.requestBufferSize(session.bufferSize);
    if (!session.input.empty())
        engine.selectInput(session.input);
    if (!session.outputLeft.empty())
        engine.selectOutput(session.outputLeft, session.outputRight);
}

}  // namespace ampie
