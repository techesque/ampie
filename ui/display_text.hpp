// Turns control values and the engine's status into what the window shows.
#pragma once

#include "audio/audio_engine.hpp"
#include "dsp/params.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ampie {

/// "5.0", "+3.0 dB", or "Off" where the minimum switches something off.
std::string valueText(const ParamInfo& info, float value);

/// The contents of a drop-down list.
struct Choices {
    std::vector<std::string> labels;
    std::optional<std::size_t> selected;

    bool operator==(const Choices&) const = default;
};

/// In the order of the status. A chosen device that is missing is added at the
/// end, so that the list always shows what was chosen.
Choices inputChoices(const EngineStatus& status);
Choices outputChoices(const EngineStatus& status);
/// In the order of kBufferSizes. Selects the size that was asked for, or
/// otherwise the one in use.
Choices bufferChoices(const EngineStatus& status);

struct StatusTexts {
    std::string sampleRate;
    std::string buffer;
    std::string latency;
    std::string load;
    std::string xruns;
};
StatusTexts statusTexts(const EngineStatus& status);

/// The most important problem with the audio, or an empty string.
std::string audioProblem(const EngineStatus& status);

std::string cabinetText(const EngineStatus& status);

}  // namespace ampie
