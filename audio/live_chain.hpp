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

class LiveChain {
public:
    /// Starts muted.
    LiveChain();

    /// Controls, writable from any thread.
    ParamBank& params() noexcept { return chain_.params(); }

    /// Tell the chain the server's sample rate. Any thread, real-time safe. The
    /// output is silent from here until the worker has called update().
    void setSessionRate(unsigned rate) noexcept { sessionRate_.store(rate); }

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
    /// Back to the built-in cabinet.
    void clearIr();

    const std::filesystem::path& irPath() const { return irPath_; }  // empty means the built-in cabinet
    const std::string& irError() const { return irError_; }
    const std::string& rateError() const { return rateError_; }

private:
    void prepare(unsigned rate);

    AmpChain chain_;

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
    std::string irError_;
    std::string rateError_;
};

}  // namespace ampie
