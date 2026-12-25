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

enum class ParamId : std::size_t { input, gate, gain, bass, mid, treble, presence, master };
inline constexpr std::size_t kParamCount = 8;

enum class Voicing : int { clean, crunch, lead };
inline constexpr std::size_t kVoicingCount = 3;

struct ParamInfo {
    ParamId id;
    std::string_view key;    // used in preset files
    std::string_view label;  // shown to the user
    std::string_view unit;
    float min;
    float max;
    float def;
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
}};

constexpr const ParamInfo& paramInfo(ParamId id) { return kParams[static_cast<std::size_t>(id)]; }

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
/// lock-free. Values are clamped to range; non-finite values are ignored.
class ParamBank {
public:
    ParamBank() { apply(AmpSettings{}); }

    void set(ParamId id, float value) noexcept;
    float get(ParamId id) const noexcept
    {
        return values_[static_cast<std::size_t>(id)].load(std::memory_order_relaxed);
    }

    void setVoicing(Voicing v) noexcept { voicing_.store(static_cast<int>(v), std::memory_order_relaxed); }
    Voicing voicing() const noexcept { return static_cast<Voicing>(voicing_.load(std::memory_order_relaxed)); }

    void setCabEnabled(bool on) noexcept { cabEnabled_.store(on, std::memory_order_relaxed); }
    bool cabEnabled() const noexcept { return cabEnabled_.load(std::memory_order_relaxed); }

    void setBypass(bool on) noexcept { bypass_.store(on, std::memory_order_relaxed); }
    bool bypass() const noexcept { return bypass_.load(std::memory_order_relaxed); }

    void setMuted(bool on) noexcept { muted_.store(on, std::memory_order_relaxed); }
    bool muted() const noexcept { return muted_.load(std::memory_order_relaxed); }

    /// Bypass and mute are session state, not settings, so these leave them alone.
    void apply(const AmpSettings& settings) noexcept;
    AmpSettings snapshot() const noexcept;

private:
    std::array<std::atomic<float>, kParamCount> values_{};
    std::atomic<int> voicing_{0};
    std::atomic<bool> cabEnabled_{true};
    std::atomic<bool> bypass_{false};
    std::atomic<bool> muted_{false};

    static_assert(std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
};

}  // namespace ampie
