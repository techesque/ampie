// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/params.hpp"

#include "dsp/common.hpp"

#include <algorithm>
#include <cmath>

namespace ampie {

namespace {
constexpr std::array<std::string_view, kVoicingCount> kVoicingKeys{"clean", "crunch", "lead"};
}

std::string_view voicingKey(Voicing voicing) { return kVoicingKeys[static_cast<std::size_t>(voicing)]; }

std::optional<Voicing> voicingFromKey(std::string_view key)
{
    for (std::size_t i = 0; i < kVoicingKeys.size(); ++i)
        if (kVoicingKeys[i] == key)
            return static_cast<Voicing>(i);
    return std::nullopt;
}

float allowedValue(const ParamInfo& info, float value) noexcept
{
    const float inRange = std::clamp(value, info.min, info.max);
    return info.kind == ParamKind::number ? inRange : std::round(inRange);
}

AmpSettings::AmpSettings()
{
    for (std::size_t i = 0; i < kParamCount; ++i)
        values[i] = kParams[i].def;
}

void ParamBank::set(ParamId id, float value) noexcept
{
    if (!isFinite(value))
        return;
    values_[static_cast<std::size_t>(id)].store(allowedValue(paramInfo(id), value), std::memory_order_relaxed);
}

void ParamBank::apply(const AmpSettings& settings) noexcept
{
    for (const auto& info : kParams)
        set(info.id, settings[info.id]);
    setVoicing(settings.voicing);
    setCabEnabled(settings.cabEnabled);
}

AmpSettings ParamBank::snapshot() const noexcept
{
    AmpSettings settings;
    for (const auto& info : kParams)
        settings[info.id] = get(info.id);
    settings.voicing = voicing();
    settings.cabEnabled = cabEnabled();
    return settings;
}

}  // namespace ampie
