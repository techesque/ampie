// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/spring_reverb.hpp"

#include "dsp/common.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampie {

namespace {
constexpr double kTransitionHz = 4200.0;  // rounded to what a whole stretch gives
constexpr double kLowCutHz = 120.0;       // a small tank passes little below this
constexpr double kDampingHz = 7000.0;

struct SpringSpec {
    std::size_t stages;
    float coefficient;
    double delaySeconds;
    double wobbleHz;
};
/// The lengths are not multiples of each other, so that the echoes interleave.
constexpr std::array<SpringSpec, 2> kSprings{{
    {80, 0.62f, 0.0337, 0.61},
    {68, 0.58f, 0.0419, 0.83},
}};
constexpr double kWobbleSeconds = 0.00005;

/// Transients are driven this much harder than steady notes.
constexpr float kDrip = 1.5f;
/// How far the level has to rise above its recent average to count as one. High enough
/// to ignore the ripple of a steady low note.
constexpr float kRiseMargin = 1.4f;
constexpr double kFastSeconds = 0.015;
constexpr double kSlowSeconds = 0.040;
constexpr float kQuiet = 1e-3f;  // -60 dB: below this, a rise is not a pluck

/// Slower than for a plain gain, because the sound that is already in the loop has to
/// follow.
constexpr double kCoefficientRampSeconds = 0.1;

/// Brings the springs to about the level of the dry signal.
constexpr float kLevel = 0.5f;
/// How strong each spring is on its own side and on the other. The squares add up to 2,
/// so that the width does not change the loudness. Some of each spring on both sides
/// sounds more natural than one in each ear.
constexpr float kNearSide = 1.36f;
constexpr float kFarSide = 0.388f;
constexpr double kDecayFrequency = 1000.0;  // where the decay time is meant to hold
}  // namespace

// --- Dispersion -------------------------------------------------------------

void SpringReverb::DispersiveChain::prepare(std::size_t stages, std::size_t stretch, float coefficient)
{
    stages_ = stages;
    stretch_ = stretch;
    coefficient_ = coefficient;
    state_.assign(stages * stretch, 0.0f);
    position_ = 0;
}

/// Short enough to be cleared at once, unlike the delay lines.
void SpringReverb::DispersiveChain::reset() noexcept
{
    std::fill(state_.begin(), state_.end(), 0.0f);
    position_ = 0;
}

void SpringReverb::DispersiveChain::process(float* buffer, std::size_t n) noexcept
{
    const float a = coefficient_;
    std::size_t end = position_;
    for (std::size_t stage = 0; stage < stages_; ++stage) {
        float* const state = state_.data() + stage * stretch_;
        std::size_t p = position_;
        for (std::size_t i = 0; i < n; ++i) {
            const float old = state[p];
            const float now = buffer[i] - a * old;
            state[p] = now;
            buffer[i] = a * now + old;
            if (++p == stretch_)
                p = 0;
        }
        end = p;
    }
    position_ = end;
}

double SpringReverb::DispersiveChain::groupDelay(double frequency) const noexcept
{
    const double a = coefficient_;
    const double k = static_cast<double>(stretch_);
    const double angle = 2.0 * std::numbers::pi * frequency * k;
    return static_cast<double>(stages_) * k * (1.0 - a * a) / (1.0 + a * a + 2.0 * a * std::cos(angle));
}

// --- Reverb -----------------------------------------------------------------

void SpringReverb::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    switch_.prepare(sampleRate);
    mix_.prepare(sampleRate);
    for (auto* ramp : {&decayRate_, &tone_})
        ramp->setLength(kCoefficientRampSeconds * sampleRate / kTickSamples);

    // The chain repeats its response above sampleRate / (2 * stretch), which is
    // therefore the transition frequency, and has to be filtered out.
    const auto stretch = static_cast<std::size_t>(std::max(1.0, std::round(sampleRate / (2.0 * kTransitionHz))));
    const double transition = sampleRate / (2.0 * static_cast<double>(stretch));

    lowCut_.setFrequency(kLowCutHz, sampleRate);
    // Together a Butterworth filter of the fourth order.
    beforeDrive_.setLowpass(0.9 * transition, 0.541, sampleRate);
    afterDrive_.setLowpass(0.9 * transition, 1.307, sampleRate);
    fastDecay_ = static_cast<float>(std::exp(-1.0 / (kFastSeconds * sampleRate)));
    slowRate_ = static_cast<float>(1.0 - std::exp(-1.0 / (kSlowSeconds * sampleRate)));

    wobbleDepth_ = kWobbleSeconds * sampleRate;
    for (std::size_t i = 0; i < springs_.size(); ++i) {
        const SpringSpec& spec = kSprings[i];
        Spring& spring = springs_[i];
        spring.chain.prepare(spec.stages, stretch, spec.coefficient);
        spring.delay = spec.delaySeconds * sampleRate;
        spring.line.prepare(spring.delay + wobbleDepth_);
        spring.damping.setFrequency(kDampingHz, sampleRate);
        spring.wobble.prepare(sampleRate);
        spring.wobble.setRate(spec.wobbleHz, true);
        spring.roundTripSeconds =
            spec.delaySeconds + spring.chain.groupDelay(kDecayFrequency / sampleRate) / sampleRate;
    }
    updateCoefficients();
    reset();
}

void SpringReverb::reset() noexcept
{
    lowCut_.reset();
    beforeDrive_.reset();
    afterDrive_.reset();
    fast_ = slow_ = 0.0f;
    for (Spring& spring : springs_) {
        spring.chain.reset();
        spring.line.reset();
        spring.damping.reset();
        spring.wobble.reset();
    }
    for (Svf& filter : toneFilters_)
        filter.reset();
}

void SpringReverb::setControls(const Controls& controls, bool atOnce) noexcept
{
    const bool jump = atOnce || switch_.idle();  // nothing to hear, so nothing to smooth
    mix_.set(controls.mix, jump);
    decayRate_.setTarget(1.0f / controls.decaySeconds);
    tone_.setTarget(controls.tone);
    if (decayRate_.moving() || tone_.moving()) {
        for (auto* ramp : {&decayRate_, &tone_}) {
            if (jump)
                ramp->snap(ramp->target());
            else
                ramp->next();
        }
        updateCoefficients();
    }
    switch_.set(controls.on, atOnce);
}

void SpringReverb::updateCoefficients() noexcept
{
    const auto decayRate = static_cast<double>(decayRate_.value());
    for (Spring& spring : springs_) {
        // At most 0.95 with the longest decay on offer. The all-pass filters keep the
        // level and the rest of the loop can only lower it, so the loop is stable.
        spring.feedback = static_cast<float>(std::pow(10.0, -3.0 * spring.roundTripSeconds * decayRate));
        // Long decays pile up more sound, so they are sent less. So does the shorter
        // spring, which would otherwise pull the sound to its side.
        spring.sendGain = kLevel * std::sqrt(1.0f - spring.feedback * spring.feedback);
    }
    for (Svf& filter : toneFilters_)
        filter.setLowpass(800.0 * std::pow(10.0, 0.9 * static_cast<double>(tone_.value())), 0.707, sampleRate_);
}

/// The coil that drives the springs saturates, softly and most of all when a note is
/// struck. Because of the low-pass filters around it, this does not need oversampling:
/// what it adds above half the sample rate is too weak to matter (see the test
/// "spring_reverb_aliasing").
float SpringReverb::drive(float x) noexcept
{
    const float level = std::fabs(x);
    fast_ = std::max(level, fast_ * fastDecay_);
    slow_ += slowRate_ * (fast_ - slow_);
    const float rise = std::max(0.0f, fast_ - kRiseMargin * slow_) / (fast_ + kQuiet);
    const float driven = x * (1.0f + kDrip * rise);
    return driven / std::sqrt(1.0f + driven * driven);
}

void SpringReverb::process(float* left, float* right, std::size_t n) noexcept
{
    if (switch_.idle())
        return;

    float fade[kTickSamples];
    float send[kTickSamples];
    std::array<std::array<float, kTickSamples>, 2> echoes;  // one row per spring
    for (std::size_t i = 0; i < n; ++i) {
        left[i] = limitEffectInput(left[i]);
        right[i] = limitEffectInput(right[i]);
        fade[i] = switch_.next();
        // Fades in, so that the reverb does not begin with a step.
        const double x = beforeDrive_.process(lowCut_.highpass(0.5f * (left[i] + right[i]) * fade[i]));
        send[i] = static_cast<float>(afterDrive_.process(drive(static_cast<float>(x))));
    }

    for (std::size_t k = 0; k < springs_.size(); ++k) {
        Spring& spring = springs_[k];
        // The line is much longer than a chunk, so that a whole chunk can be read
        // before it is written.
        float loop[kTickSamples];
        for (std::size_t i = 0; i < n; ++i) {
            const double wobble = std::sin(2.0 * std::numbers::pi * spring.wobble.next());
            // Counted from the sample that will be written last.
            const double delay = spring.delay + wobbleDepth_ * wobble - static_cast<double>(i) - 1.0;
            const float echo = static_cast<float>(spring.damping.lowpass(spring.line.readLinear(delay)));
            echoes[k][i] = echo;
            loop[i] = send[i] * spring.sendGain - spring.feedback * echo;  // turned over at the end of the spring
        }
        spring.chain.process(loop, n);
        for (std::size_t i = 0; i < n; ++i)
            spring.line.write(loop[i]);
    }

    for (std::size_t i = 0; i < n; ++i) {
        const float wetLeft = kNearSide * echoes[0][i] + kFarSide * echoes[1][i];
        const float wetRight = kFarSide * echoes[0][i] + kNearSide * echoes[1][i];
        mix_.advance();
        const float mixedLeft = mix_.mix(left[i], static_cast<float>(toneFilters_[0].process(wetLeft)));
        const float mixedRight = mix_.mix(right[i], static_cast<float>(toneFilters_[1].process(wetRight)));
        left[i] = left[i] * (1.0f - fade[i]) + mixedLeft * fade[i];
        right[i] = right[i] * (1.0f - fade[i]) + mixedRight * fade[i];
    }
    if (switch_.idle())
        reset();
}

}  // namespace ampie
