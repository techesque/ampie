// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// ampie-live: the amplifier in real time, controlled from a terminal.
#include "audio/audio_engine.hpp"
#include "dsp/preset.hpp"

#include <poll.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
using ampie::AudioEngine;
using ampie::EngineStatus;

constexpr const char* kUsage =
    "Usage: ampie-live [options]\n"
    "\n"
    "Runs the amplifier in real time through JACK. On a PipeWire system, start it\n"
    "with: pw-jack ampie-live\n"
    "\n"
    "  --list          list the audio devices and exit\n"
    "  --input N       input channel to use, by its number in the list\n"
    "  --output N      output pair to use, by its number in the list\n"
    "  --buffer N      request a buffer size of 64, 128, 256 or 512\n"
    "  --preset FILE   settings to start with\n"
    "  --ir FILE       cabinet impulse response; overrides the preset's cabinet\n"
    "  --help          show this message\n"
    "\n"
    "It always starts muted. Type \"help\" while it runs to see the commands.\n";

constexpr const char* kCommands =
    "  unmute, mute          sound on or off\n"
    "  bypass on|off         pass the guitar through unprocessed\n"
    "  voicing NAME          clean, crunch or lead\n"
    "  CONTROL VALUE         set a control, for example: gain 6.5\n"
    "  EFFECT_on on|off      switch an effect on or off, for example: chorus_on on\n"
    "  trem_mode NAME        tremolo or vibrato\n"
    "  cab on|off            speaker cabinet\n"
    "  ir FILE|none          load a cabinet impulse response, or go back to the built-in one\n"
    "  list                  list the audio devices\n"
    "  in N, out N           choose a device from that list\n"
    "  buffer N              request a buffer size of 64, 128, 256 or 512\n"
    "  reconnect             reconnect after a device or the server went away (mutes)\n"
    "  status                show the settings and the state of the audio\n"
    "  quit\n";

volatile sig_atomic_t interrupted = 0;

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

template <typename Number>
Number parseNumber(std::string_view text)
{
    Number value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size())
        throw UsageError("\"" + std::string(text) + "\" is not a valid number");
    return value;
}

unsigned parseBufferSize(std::string_view text)
{
    const auto frames = parseNumber<unsigned>(text);
    if (std::find(ampie::kBufferSizes.begin(), ampie::kBufferSizes.end(), frames) == ampie::kBufferSizes.end())
        throw UsageError("the buffer size must be 64, 128, 256 or 512");
    return frames;
}

bool parseSwitch(std::string_view text)
{
    if (text != "on" && text != "off")
        throw UsageError("expected \"on\" or \"off\"");
    return text == "on";
}

/// The value of a control. Switches and the mode have names for 0 and 1, and also
/// take the numbers, as in preset files.
float parseControl(const ampie::ParamInfo& info, std::string_view text)
{
    if (info.kind != ampie::ParamKind::number && (text == "0" || text == "1"))
        return text == "1" ? 1.0f : 0.0f;
    if (info.kind == ampie::ParamKind::onOff)
        return parseSwitch(text) ? 1.0f : 0.0f;
    if (info.id == ampie::ParamId::tremMode) {
        if (text != "tremolo" && text != "vibrato")
            throw UsageError("expected \"tremolo\" or \"vibrato\"");
        return text == "vibrato" ? 1.0f : 0.0f;
    }
    const auto number = parseNumber<float>(text);
    if (!(number >= info.min && number <= info.max))
        throw UsageError(std::string(info.key) + " is out of range");
    return number;
}

/// As parseControl() accepts it.
std::string controlText(const ampie::ParamInfo& info, float value)
{
    if (info.kind == ampie::ParamKind::onOff)
        return value >= 0.5f ? "on" : "off";
    if (info.id == ampie::ParamId::tremMode)
        return value >= 0.5f ? "vibrato" : "tremolo";
    char text[80];
    std::snprintf(text, sizeof text, "%6.1f %-2s  (%g to %g)", static_cast<double>(value), std::string(info.unit).c_str(),
                  static_cast<double>(info.min), static_cast<double>(info.max));
    return text;
}

struct Options {
    bool list = false;
    std::optional<std::size_t> input;
    std::optional<std::size_t> output;
    std::optional<unsigned> buffer;
    std::optional<fs::path> preset;
    std::optional<fs::path> ir;
};

Options parseArguments(const std::vector<std::string_view>& args)
{
    Options options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view option = args[i];
        if (option == "--list") {
            options.list = true;
            continue;
        }
        constexpr std::array<std::string_view, 5> kWithValue{"--input", "--output", "--buffer", "--preset", "--ir"};
        if (std::find(kWithValue.begin(), kWithValue.end(), option) == kWithValue.end())
            throw UsageError("unknown option " + std::string(option));
        if (++i == args.size())
            throw UsageError(std::string(option) + " needs a value");
        if (option == "--input")
            options.input = parseNumber<std::size_t>(args[i]);
        else if (option == "--output")
            options.output = parseNumber<std::size_t>(args[i]);
        else if (option == "--buffer")
            options.buffer = parseBufferSize(args[i]);
        else if (option == "--preset")
            options.preset = fs::path(args[i]);
        else
            options.ir = fs::path(args[i]);
    }
    return options;
}

/// `number` counts from 1, as shown by printDevices().
template <typename Choice>
const Choice& choose(const std::vector<Choice>& choices, std::size_t number, const char* what)
{
    if (number < 1 || number > choices.size())
        throw UsageError(std::string("there is no ") + what + " number " + std::to_string(number));
    return choices[number - 1];
}

void selectInput(AudioEngine& engine, std::size_t number)
{
    engine.selectInput(choose(engine.status().inputs, number, "input").port);
}

void selectOutput(AudioEngine& engine, std::size_t number)
{
    const EngineStatus status = engine.status();
    const auto& pair = choose(status.outputs, number, "output");
    engine.selectOutput(pair.left, pair.right);
}

void printDevices(const EngineStatus& status)
{
    std::printf("Inputs:\n");
    if (status.inputs.empty())
        std::printf("  none found\n");
    for (std::size_t i = 0; i < status.inputs.size(); ++i)
        std::printf("%c %zu. %s\n", status.inputs[i].port == status.input ? '*' : ' ', i + 1,
                    status.inputs[i].label.c_str());

    std::printf("Outputs:\n");
    if (status.outputs.empty())
        std::printf("  none found\n");
    for (std::size_t i = 0; i < status.outputs.size(); ++i) {
        const auto& pair = status.outputs[i];
        const bool chosen = pair.left == status.outputLeft && pair.right == status.outputRight;
        std::printf("%c %zu. %s\n", chosen ? '*' : ' ', i + 1, pair.label.c_str());
    }
}

void printAudioState(const EngineStatus& status)
{
    if (!status.running)
        return;
    std::printf("%u Hz, buffer %u", status.sampleRate, status.bufferSize);
    if (status.requestedBufferSize != 0 && status.requestedBufferSize != status.bufferSize)
        std::printf(" (%u requested)", status.requestedBufferSize);
    std::printf(", reported latency %.1f ms, DSP load %.1f%%, %u xruns\n", status.latencyMs,
                static_cast<double>(status.dspLoad), status.xruns);
}

void printStatus(AudioEngine& engine)
{
    const EngineStatus status = engine.status();
    const auto& params = engine.params();
    std::printf("%s%s, voicing %s, cabinet %s (%s)\n", params.muted() ? "MUTED" : "Sound on",
                params.bypass() ? ", bypassed" : "", std::string(voicingKey(params.voicing())).c_str(),
                params.cabEnabled() ? "on" : "off",
                status.irPath.empty() ? "built-in" : status.irPath.filename().c_str());
    for (const auto& info : ampie::kParams)
        std::printf("  %-14s %s\n", std::string(info.key).c_str(), controlText(info, params.get(info.id)).c_str());
    printAudioState(status);
}

/// Reports problems and changes once each, as they happen.
class Announcer {
public:
    void update(const EngineStatus& status)
    {
        announce(lastServerError_, status.serverError);
        announce(lastRouteError_, status.routeError);
        announce(lastIrError_, status.irError);
        if (status.running && (status.sampleRate != sampleRate_ || status.bufferSize != bufferSize_))
            printAudioState(status);
        sampleRate_ = status.sampleRate;
        bufferSize_ = status.bufferSize;
        std::fflush(stdout);
    }

private:
    static void announce(std::string& last, const std::string& now)
    {
        if (now != last && !now.empty())
            std::printf("! %s\n", now.c_str());
        last = now;
    }

    std::string lastServerError_;
    std::string lastRouteError_;
    std::string lastIrError_;
    unsigned sampleRate_ = 0;
    unsigned bufferSize_ = 0;
};

/// Returns false to quit.
bool execute(AudioEngine& engine, std::string_view line)
{
    const auto trim = [](std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r");
        return first == std::string_view::npos ? std::string_view()
                                               : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
    };
    line = trim(line);
    const auto space = std::min(line.find_first_of(" \t"), line.size());
    const std::string_view command = line.substr(0, space);
    const std::string_view value = trim(line.substr(space));  // may contain spaces, as file names do
    auto& params = engine.params();

    if (command.empty())
        return true;
    if (command == "quit" || command == "exit")
        return false;

    if (command == "help") {
        std::fputs(kCommands, stdout);
        std::printf("Controls:");
        for (const auto& info : ampie::kParams)
            std::printf(" %s", std::string(info.key).c_str());
        std::printf("\n");
    } else if (command == "mute" || command == "unmute") {
        params.setMuted(command == "mute");
        std::printf("%s\n", params.muted() ? "Muted." : "Sound on.");
    } else if (command == "bypass") {
        params.setBypass(parseSwitch(value));
    } else if (command == "voicing") {
        const auto voicing = ampie::voicingFromKey(value);
        if (!voicing)
            throw UsageError("the voicing must be clean, crunch or lead");
        params.setVoicing(*voicing);
    } else if (command == "cab") {
        params.setCabEnabled(parseSwitch(value));
    } else if (command == "ir") {
        if (value.empty())
            throw UsageError("expected a file name or \"none\"");
        if (value == "none")
            engine.clearIr();
        else
            engine.loadIr(fs::path(value));
    } else if (command == "list") {
        printDevices(engine.status());
    } else if (command == "in") {  // "input" is the gain control
        selectInput(engine, parseNumber<std::size_t>(value));
    } else if (command == "out") {
        selectOutput(engine, parseNumber<std::size_t>(value));
    } else if (command == "buffer") {
        engine.requestBufferSize(parseBufferSize(value));
    } else if (command == "reconnect") {
        engine.start();
        std::printf("Reconnecting, muted. Type \"unmute\" for sound.\n");
    } else if (command == "status") {
        printStatus(engine);
    } else {
        const auto info = std::find_if(ampie::kParams.begin(), ampie::kParams.end(),
                                       [&](const ampie::ParamInfo& p) { return p.key == command; });
        if (info == ampie::kParams.end())
            throw UsageError("unknown command \"" + std::string(command) + "\"; type \"help\" for a list");
        params.set(info->id, parseControl(*info, value));
    }
    return true;
}

void commandLoop(AudioEngine& engine)
{
    Announcer announcer;
    std::string pending;
    while (!interrupted) {
        engine.waitUntilIdle();
        announcer.update(engine.status());

        pollfd input{STDIN_FILENO, POLLIN, 0};
        const int ready = poll(&input, 1, 200);
        if (ready < 0 && errno != EINTR)
            return;
        if (ready <= 0)
            continue;

        char bytes[512];
        const ssize_t got = read(STDIN_FILENO, bytes, sizeof bytes);
        if (got <= 0)
            return;  // end of input
        pending.append(bytes, static_cast<std::size_t>(got));

        for (std::size_t end; (end = pending.find('\n')) != std::string::npos;) {
            const std::string line = pending.substr(0, end);
            pending.erase(0, end + 1);
            try {
                if (!execute(engine, line))
                    return;
            } catch (const UsageError& e) {
                std::printf("? %s\n", e.what());
            }
            engine.waitUntilIdle();
            announcer.update(engine.status());
        }
    }
}

int run(const Options& options)
{
    ampie::Preset preset;
    fs::path irPath;
    if (options.preset) {
        preset = ampie::loadPreset(*options.preset);
        irPath = ampie::irFile(preset, *options.preset);
    }
    if (options.ir) {
        irPath = *options.ir;
        preset.settings.cabEnabled = true;
    }

    AudioEngine engine;
    engine.params().apply(preset.settings);
    if (!irPath.empty())
        engine.loadIr(irPath);
    if (options.buffer)
        engine.requestBufferSize(*options.buffer);
    engine.start();
    engine.waitUntilIdle();

    const EngineStatus status = engine.status();
    if (options.list) {
        if (!status.running)
            throw std::runtime_error(status.serverError);
        printDevices(status);
        return 0;
    }
    if (status.running) {
        if (options.input)
            selectInput(engine, *options.input);
        if (options.output)
            selectOutput(engine, *options.output);
        engine.waitUntilIdle();
    }

    printDevices(engine.status());
    std::printf("\nMUTED. Turn the volume down, then type \"unmute\" for sound, or \"help\".\n");
    commandLoop(engine);
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    for (const auto arg : args) {
        if (arg == "--help" || arg == "-h") {
            std::fputs(kUsage, stdout);
            return 0;
        }
    }

    struct sigaction action{};
    action.sa_handler = [](int) { interrupted = 1; };
    sigaction(SIGINT, &action, nullptr);
    sigaction(SIGTERM, &action, nullptr);

    try {
        return run(parseArguments(args));
    } catch (const UsageError& e) {
        std::fprintf(stderr, "ampie-live: %s\n\n%s", e.what(), kUsage);
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ampie-live: %s\n", e.what());
        return 1;
    }
}
