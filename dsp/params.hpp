// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Control values: metadata, a plain snapshot, and the atomic bank through which
// the interface thread talks to the audio thread.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>
#include <string_view>

namespace ampie {

enum class ParamId : std::size_t {
    // The amplifier
    input, gate, gain, bass, mid, treble, presence, master,
    // The effects. The compressor comes before the preamp, the others after the cabinet
    compOn, compThreshold, compRatio, compAttack, compRelease, compMakeup,
    tremOn, tremMode, tremRate, tremDepth,
    chorusOn, chorusRate, chorusDepth, chorusMix,
    springOn, springMix, springDecay, springTone,
    roomOn, roomMix, roomSize, roomDecay, roomDamping,
};
inline constexpr std::size_t kParamCount = 31;
/// The controls of the amplifier come first; all others belong to effects.
inline constexpr std::size_t kAmpParamCount = 8;
constexpr bool isEffectParam(ParamId id) { return static_cast<std::size_t>(id) >= kAmpParamCount; }

enum class Voicing : int { clean, crunch, lead };
inline constexpr std::size_t kVoicingCount = 3;

/// Switches and modes are kept as whole numbers.
enum class ParamKind {
    number,
    onOff,  // 0 or 1
    mode,   // 0 or 1, each with a meaning of its own
};

struct ParamInfo {
    ParamId id;
    std::string_view key;    // used in preset files
    std::string_view label;  // shown to the user
    std::string_view unit;
    float min;
    float max;
    float def;
    ParamKind kind = ParamKind::number;
};

/// Indexed by ParamId.
inline constexpr std::array<ParamInfo, kParamCount> kParams{{
    {ParamId::input, "input", "Input", "dB", -20.0f, 20.0f, 0.0f},
    {ParamId::gate, "gate", "Gate", "dB", -90.0f, -20.0f, -70.0f},  // minimum means off
    {ParamId::gain, "gain", "Gain", "", 0.0f, 10.0f, 5.0f},
    {ParamId::bass, "bass", "Bass", "", 0.0f, 10.0f, 5.0f},
    {ParamId::mid, "mid", "Mid", "", 0.0f, 10.0f, 5.0f},
    {ParamId::treble, "treble", "Treble", "", 0.0f, 10.0f, 5.0f},
    {ParamId::presence, "presence", "Presence", "", 0.0f, 10.0f, 3.0f},
    {ParamId::master, "master", "Master", "dB", -60.0f, 6.0f, -6.0f},  // minimum means silent

    {ParamId::compOn, "comp_on", "Compressor", "", 0.0f, 1.0f, 0.0f, ParamKind::onOff},
    {ParamId::compThreshold, "comp_threshold", "Threshold", "dB", -60.0f, 0.0f, -25.0f},
    {ParamId::compRatio, "comp_ratio", "Ratio", ":1", 1.0f, 20.0f, 4.0f},
    {ParamId::compAttack, "comp_attack", "Attack", "ms", 0.5f, 100.0f, 10.0f},
    {ParamId::compRelease, "comp_release", "Release", "ms", 10.0f, 1000.0f, 150.0f},
    {ParamId::compMakeup, "comp_makeup", "Make-up", "dB", 0.0f, 24.0f, 6.0f},

    {ParamId::tremOn, "trem_on", "Tremolo / vibrato", "", 0.0f, 1.0f, 0.0f, ParamKind::onOff},
    {ParamId::tremMode, "trem_mode", "Mode", "", 0.0f, 1.0f, 0.0f, ParamKind::mode},  // 0 = tremolo, 1 = vibrato
    {ParamId::tremRate, "trem_rate", "Rate", "Hz", 0.5f, 12.0f, 5.0f},
    {ParamId::tremDepth, "trem_depth", "Depth", "", 0.0f, 10.0f, 5.0f},

    {ParamId::chorusOn, "chorus_on", "Chorus", "", 0.0f, 1.0f, 0.0f, ParamKind::onOff},
    {ParamId::chorusRate, "chorus_rate", "Rate", "Hz", 0.1f, 5.0f, 0.8f},
    {ParamId::chorusDepth, "chorus_depth", "Depth", "", 0.0f, 10.0f, 5.0f},
    {ParamId::chorusMix, "chorus_mix", "Mix", "", 0.0f, 10.0f, 5.0f},

    {ParamId::springOn, "spring_on", "Spring reverb", "", 0.0f, 1.0f, 0.0f, ParamKind::onOff},
    {ParamId::springMix, "spring_mix", "Mix", "", 0.0f, 10.0f, 3.0f},
    {ParamId::springDecay, "spring_decay", "Decay", "s", 0.5f, 5.0f, 2.0f},
    {ParamId::springTone, "spring_tone", "Tone", "", 0.0f, 10.0f, 5.0f},

    {ParamId::roomOn, "room_on", "Room reverb", "", 0.0f, 1.0f, 0.0f, ParamKind::onOff},
    {ParamId::roomMix, "room_mix", "Mix", "", 0.0f, 10.0f, 3.0f},
    {ParamId::roomSize, "room_size", "Size", "", 0.0f, 10.0f, 5.0f},
    {ParamId::roomDecay, "room_decay", "Decay", "s", 0.2f, 8.0f, 1.5f},
    {ParamId::roomDamping, "room_damping", "Damping", "", 0.0f, 10.0f, 5.0f},
}};

constexpr const ParamInfo& paramInfo(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

/// The nearest value that the control can have: within its range, and whole for
/// switches and modes. `value` must be finite.
float allowedValue(const ParamInfo& info, float value) noexcept;

/// Whether the effect with this switch makes left and right differ.
constexpr bool isStereoEffect(ParamId onOff)
{
    return onOff == ParamId::chorusOn || onOff == ParamId::springOn || onOff == ParamId::roomOn;
}

std::string_view voicingKey(Voicing voicing);
std::optional<Voicing> voicingFromKey(std::string_view key);

/// Everything a preset stores about the sound, apart from the IR file.
struct AmpSettings {
    std::array<float, kParamCount> values;
    Voicing voicing = Voicing::crunch;
    bool cabEnabled = true;

    AmpSettings();
    float& operator[](ParamId id) { return values[static_cast<std::size_t>(id)]; }
    float operator[](ParamId id) const { return values[static_cast<std::size_t>(id)]; }
    bool operator==(const AmpSettings&) const = default;
};

/// Written by control threads, read by the audio thread. All operations are
/// lock-free. Values become allowedValue(); non-finite values are ignored.
class ParamBank {
public:
    ParamBank() { apply(AmpSettings{}); }

    void set(ParamId id, float value) noexcept;
    float get(ParamId id) const noexcept
    {
        return values_[static_cast<std::size_t>(id)].load(std::memory_order_relaxed);
    }

    /// For switches and modes.
    bool isOn(ParamId id) const noexcept { return get(id) >= 0.5f; }

    void setVoicing(Voicing v) noexcept { voicing_.store(static_cast<int>(v), std::memory_order_relaxed); }
    Voicing voicing() const noexcept { return static_cast<Voicing>(voicing_.load(std::memory_order_relaxed)); }

    void setCabEnabled(bool on) noexcept { cabEnabled_.store(on, std::memory_order_relaxed); }
    bool cabEnabled() const noexcept { return cabEnabled_.load(std::memory_order_relaxed); }

    void setBypass(bool on) noexcept { bypass_.store(on, std::memory_order_relaxed); }
    bool bypass() const noexcept { return bypass_.load(std::memory_order_relaxed); }

    void setMuted(bool on) noexcept { muted_.store(on, std::memory_order_relaxed); }
    bool muted() const noexcept { return muted_.load(std::memory_order_relaxed); }

    /// Sends the average of left and right to both sides, for an output with one
    /// channel. Otherwise half of a stereo reverb would be missing there.
    void setMonoOutput(bool on) noexcept { monoOutput_.store(on, std::memory_order_relaxed); }
    bool monoOutput() const noexcept { return monoOutput_.load(std::memory_order_relaxed); }

    /// Bypass, mute and the kind of output are session state, not settings, so these
    /// leave them alone.
    void apply(const AmpSettings& settings) noexcept;
    AmpSettings snapshot() const noexcept;

private:
    std::array<std::atomic<float>, kParamCount> values_{};
    std::atomic<int> voicing_{0};
    std::atomic<bool> cabEnabled_{true};
    std::atomic<bool> bypass_{false};
    std::atomic<bool> muted_{false};
    std::atomic<bool> monoOutput_{false};

    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
};

}  // namespace ampie
