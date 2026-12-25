// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The amplifier as used live: owns the AmpChain and coordinates the audio thread
// with the worker thread that prepares it and loads impulse responses. No JACK
// calls, so it can be tested without a server.
#pragma once

#include "dsp/amp_chain.hpp"

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <string>

namespace ampie {

/// Highest absolute sample value since it was last read. One thread adds, one
/// other thread takes; both are lock-free.
class PeakLevel {
public:
    void add(float peak) noexcept
    {
        // A take() between these two only loses a peak lower than the one it returned.
        if (peak > peak_.load(std::memory_order_relaxed))
            peak_.store(peak, std::memory_order_relaxed);
    }
    float take() noexcept { return peak_.exchange(0.0f, std::memory_order_relaxed); }

private:
    std::atomic<float> peak_{0.0f};
    static_assert(std::atomic<float>::is_always_lock_free);
};

class LiveChain {
public:
    /// Starts muted.
    LiveChain();

    /// Controls, writable from any thread.
    ParamBank& params() noexcept { return chain_.params(); }

    /// Tell the chain the server's sample rate. Any thread, real-time safe. The
    /// output is silent from here until the worker has called update().
    void setSessionRate(unsigned rate) noexcept { sessionRate_.store(rate); }

    /// Highest levels since the previous call, for one reader (the meters). The
    /// input is measured as it arrives from the device, before the input gain;
    /// the output is what is sent to the device, so it shows nothing when muted.
    float takeInputPeak() noexcept { return inputPeak_.take(); }
    float takeOutputPeak() noexcept { return outputPeak_.take(); }

    // --- Audio thread ---

    /// Real-time safe. Writes the mono result to both outputs. Any pointer may
    /// be null: a missing input counts as silence, a missing output is skipped.
    void process(const float* in, float* left, float* right, std::size_t n) noexcept;

    // --- Worker thread: always the same one ---

    /// Call regularly. Frees retired IRs and, after a sample-rate change,
    /// prepares the chain and the current IR for the new rate.
    void update();
    /// Clear all audio state, so that nothing from an earlier session is heard
    /// and the controls, mute above all, apply from the first sample.
    void restart();

    /// Replaces the IR, or keeps the current one and sets irError().
    void loadIr(const std::filesystem::path& path);
    /// For settings that include their cabinet: if the file cannot be used, the
    /// built-in cabinet takes its place and missingIr() is set as well.
    void restoreIr(const std::filesystem::path& path);
    /// Back to the built-in cabinet.
    void clearIr();

    const std::filesystem::path& irPath() const { return irPath_; }  // empty means the built-in cabinet
    /// The IR that should be in use, but could not be loaded.
    const std::filesystem::path& missingIr() const { return missingIr_; }
    const std::string& irError() const { return irError_; }
    /// Counts the IRs that could not be loaded, so that the same error twice in a
    /// row can be told apart from one old error.
    unsigned irFailures() const { return irFailures_; }
    const std::string& rateError() const { return rateError_; }

private:
    void prepare(unsigned rate);

    AmpChain chain_;
    PeakLevel inputPeak_;
    PeakLevel outputPeak_;

    // Together these keep process() and prepare() apart without a lock. The
    // audio thread raises inProcess_ and then looks at preparedRate_; the worker
    // clears preparedRate_ and then waits for inProcess_ to drop. Sequential
    // consistency guarantees that at least one of them sees the other.
    std::atomic<bool> inProcess_{false};
    std::atomic<unsigned> preparedRate_{0};  // 0 while the chain is off limits
    std::atomic<unsigned> sessionRate_;
    static_assert(std::atomic<unsigned>::is_always_lock_free);

    // Worker only.
    unsigned attemptedRate_ = 0;
    unsigned chainRate_ = 0;  // last rate the chain was successfully prepared for
    std::filesystem::path irPath_;
    std::filesystem::path missingIr_;
    std::string irError_;
    unsigned irFailures_ = 0;
    std::string rateError_;
};

}  // namespace ampie
