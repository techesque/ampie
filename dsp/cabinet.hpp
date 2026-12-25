// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Cabinet section: off, filter-based fallback, or convolution with a loaded IR,
// with crossfades between them.
#pragma once

#include "dsp/cab_ir.hpp"
#include "dsp/filters.hpp"
#include "dsp/ir_mailbox.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace ampie {

class FallbackCab {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    float process(float x) noexcept;

private:
    std::array<Svf, 6> filters_;
    float level_ = 1.0f;
};

class Cabinet {
public:
    Cabinet() = default;
    ~Cabinet();
    Cabinet(const Cabinet&) = delete;
    Cabinet& operator=(const Cabinet&) = delete;

    /// Must not run at the same time as process(). A loaded IR survives only if
    /// the sample rate is unchanged, since it was prepared for one rate.
    void prepare(double sampleRate);
    /// Clears audio history. Safe on the audio thread.
    void reset() noexcept;

    /// Worker side: see IrMailbox.
    IrMailbox& mailbox() noexcept { return mailbox_; }

    /// Once per tick: pick up a new IR and start any crossfade that is needed.
    /// With `immediate` the switch happens without a fade.
    void tick(bool enabled, bool immediate) noexcept;
    void process(float* buffer, std::size_t n) noexcept;

private:
    enum class Kind { direct, fallback, ir };
    struct Source {
        Kind kind = Kind::fallback;
        CabIr* ir = nullptr;
        bool operator==(const Source&) const = default;
    };

    void acceptPendingIr() noexcept;
    void finishFade() noexcept;
    float render(const Source& source, float x) noexcept;

    double sampleRate_ = 0.0;
    IrMailbox mailbox_;
    CabIr* loaded_ = nullptr;
    Source current_;
    Source previous_;
    int fadeLength_ = 1;
    int fadeRemaining_ = 0;

    // Input history, written twice so the newest historySize_ samples are always
    // contiguous. Shared by all IRs, so a new one starts with full history.
    std::vector<float> history_;
    std::size_t historySize_ = 0;
    std::size_t historyPos_ = 0;

    FallbackCab fallback_;
};

}  // namespace ampie
