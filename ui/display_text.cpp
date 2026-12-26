// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/display_text.hpp"

#include <algorithm>
#include <cstdio>

namespace ampie {

namespace {

template <typename... Args>
std::string format(const char* pattern, Args... args)
{
    char text[64];
    std::snprintf(text, sizeof text, pattern, args...);
    return text;
}

std::string missing(const std::string& port) { return port + " (not available)"; }

}  // namespace

std::string valueText(const ParamInfo& info, float value)
{
    if (value <= info.min && (info.id == ParamId::gate || info.id == ParamId::master))
        return "Off";
    const auto number = static_cast<double>(value);
    if (info.unit == "dB")
        return format(value == 0.0f ? "%.1f dB" : "%+.1f dB", number);
    if (info.unit.empty() || info.unit == ":1")  // a ratio is written without a space
        return format("%.1f", number) + std::string(info.unit);
    return format("%.1f ", number) + std::string(info.unit);
}

Choices inputChoices(const EngineStatus& status)
{
    Choices choices;
    for (const auto& input : status.inputs) {
        if (input.port == status.input)
            choices.selected = choices.labels.size();
        choices.labels.push_back(input.label);
    }
    if (!choices.selected && !status.input.empty()) {
        choices.selected = choices.labels.size();
        choices.labels.push_back(missing(status.input));
    }
    return choices;
}

Choices outputChoices(const EngineStatus& status)
{
    Choices choices;
    for (const auto& output : status.outputs) {
        if (output.left == status.outputLeft && output.right == status.outputRight)
            choices.selected = choices.labels.size();
        choices.labels.push_back(output.label);
    }
    if (!choices.selected && !status.outputLeft.empty()) {
        choices.selected = choices.labels.size();
        choices.labels.push_back(missing(status.outputLeft));
    }
    return choices;
}

Choices bufferChoices(const EngineStatus& status)
{
    Choices choices;
    const unsigned shown = status.requestedBufferSize != 0 ? status.requestedBufferSize : status.bufferSize;
    for (const unsigned size : kBufferSizes) {
        if (size == shown)
            choices.selected = choices.labels.size();
        choices.labels.push_back(std::to_string(size));
    }
    return choices;
}

Choices presetChoices(const std::vector<std::string>& names, const std::string& current, bool changed)
{
    Choices choices;
    choices.labels = names;
    const auto found = std::find(names.begin(), names.end(), current);
    if (current.empty() || found == names.end())
        return choices;
    if (changed)
        choices.unselected = current + " (changed)";
    else
        choices.selected = static_cast<std::size_t>(found - names.begin());
    return choices;
}

Choices tremoloChoices(bool vibrato) { return {{"Tremolo", "Vibrato"}, vibrato ? 1u : 0u}; }

StatusTexts statusTexts(const EngineStatus& status)
{
    if (!status.running)
        return {status.serverError.empty() ? "Connecting…" : "Not connected", "", "", "", ""};

    StatusTexts texts;
    texts.sampleRate = std::to_string(status.sampleRate) + " Hz";
    texts.buffer = "Buffer " + std::to_string(status.bufferSize);
    if (status.requestedBufferSize != 0 && status.requestedBufferSize != status.bufferSize)
        texts.buffer += " (" + std::to_string(status.requestedBufferSize) + " requested)";
    texts.latency = format("Reported latency %.1f ms", status.latencyMs);
    texts.load = format("DSP load %.0f%%", static_cast<double>(status.dspLoad));
    texts.xruns = "Xruns " + std::to_string(status.xruns);
    return texts;
}

std::string audioProblem(const EngineStatus& status)
{
    return status.serverError.empty() ? status.routeError : status.serverError;
}

std::string irProblem(const EngineStatus& status)
{
    if (status.irError.empty())
        return {};
    std::string text = "The impulse response was not loaded: " + status.irError;
    if (!text.ends_with('.'))  // some of libsndfile's messages do
        text += '.';
    if (!status.missingIr.empty())
        text += " The built-in cabinet is used instead.";
    return text;
}

std::string cabinetText(const EngineStatus& status)
{
    if (!status.missingIr.empty())
        return status.missingIr.filename().string() + " (not loaded)";
    return status.irPath.empty() ? "Built-in cabinet" : status.irPath.filename().string();
}

}  // namespace ampie
