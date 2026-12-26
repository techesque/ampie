// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The complete amplifier: input gain, gate, compressor, preamp, tone, power amp,
// cabinet, the other effects, master and limiter. Mono in, stereo out.
#pragma once

#include "dsp/cabinet.hpp"
#include "dsp/chorus.hpp"
#include "dsp/common.hpp"
#include "dsp/compressor.hpp"
#include "dsp/filters.hpp"
#include "dsp/limiter.hpp"
#include "dsp/noise_gate.hpp"
#include "dsp/params.hpp"
#include "dsp/power_amp.hpp"
#include "dsp/preamp.hpp"
#include "dsp/ramp.hpp"
#include "dsp/room_reverb.hpp"
#include "dsp/spring_reverb.hpp"
#include "dsp/tone_stack.hpp"
#include "dsp/tremolo_vibrato.hpp"

#include <cstddef>

namespace ampie {

class AmpChain {
public:
    /// Set up for a sample rate. Allocates, and must not run at the same time as
    /// process(). Throws std::invalid_argument for an unsupported rate. After a
    /// rate change the IR has to be prepared again and republished.
    void prepare(double sampleRate);

    /// Real-time safe: no allocation, locks, I/O or exceptions. Accepts any
    /// block size; `in` may be the same buffer as one of the outputs, but those
    /// must be two. Both get exactly the same signal unless an effect with a
    /// stereo output is on. Outputs silence until prepare() has been called.
    void process(const float* in, float* left, float* right, std::size_t n) noexcept;

    /// Controls, writable from any thread.
    ParamBank& params() noexcept { return params_; }

    /// Hand over a prepared IR from a single worker thread. Null, or an IR
    /// without taps, returns to the built-in cabinet.
    void publishIr(std::unique_ptr<CabIr> ir);
    /// Free IRs that are no longer in use. Same thread as publishIr().
    void collectRetiredIrs() { cabinet_.mailbox().collect(); }

private:
    void tick() noexcept;
    void setEffectControls(bool atOnce) noexcept;
    void applyVoicing(Voicing voicing) noexcept;
    void updateVoicingFade() noexcept;
    void processChunk(const float* in, float* left, float* right, std::size_t n) noexcept;
    void silenceFaults(float* left, float* right, std::size_t n) noexcept;
    void recoverFromFault() noexcept;

    ParamBank params_;
    double sampleRate_ = 0.0;
    std::size_t tickPos_ = 0;
    bool firstTick_ = true;

    LinearRamp inputGain_;
    OnePole dcBlocker_;
    NoiseGate gate_;
    Compressor compressor_;
    Preamp preamp_;
    ToneStack tone_;
    PowerAmp power_;
    Cabinet cabinet_;
    TremoloVibrato tremolo_;
    Chorus chorus_;
    SpringReverb spring_;
    RoomReverb room_;
    LinearRamp master_;
    LinearRamp bypassMix_;  // 0 = amp, 1 = dry
    LinearRamp monoMix_;    // 0 = stereo, 1 = the same on both sides
    SafetyLimiter limiter_;
    LinearRamp muteGain_;

    // A voicing change fades the amp out, switches, lets filters settle, and
    // fades back in.
    Voicing voicing_ = Voicing::crunch;
    LinearRamp voicingFade_;
    int settleTicks_ = 0;
};

}  // namespace ampie
