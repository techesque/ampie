// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/room_reverb.hpp"

#include "dsp/common.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ampie {

namespace {
/// Not multiples of each other, so that their echoes rarely coincide.
constexpr std::array<double, 8> kLengthsMs{29.3, 34.7, 39.1, 43.9, 50.3, 57.1, 63.7, 71.9};
constexpr std::array<double, 3> kDiffusersMs{3.7, 5.3, 8.9};
constexpr float kDiffusion = 0.6f;

constexpr float kSmallestScale = 0.3f;
constexpr float kLargestScale = 1.5f;
/// Moving the lengths bends the pitch of the tail, so this one is slow.
constexpr double kScaleRampSeconds = 0.5;

/// A little movement keeps the tail from ringing like metal.
constexpr double kWobbleSeconds = 0.00015;
constexpr double kWobbleHz = 0.5;

constexpr double kLowCutHz = 80.0;
constexpr double kDampingOpenHz = 16000.0;
constexpr double kDampingClosedHz = 1000.0;

/// Slower than for a plain gain, because the sound that is already in the loop has to
/// follow.
constexpr double kCoefficientRampSeconds = 0.1;

/// Brings the reverb to about the level of the dry signal.
constexpr float kLevel = 1.4f;

constexpr float kLineScale = 0.35355339f;  // 1 / sqrt(8)

float scaleFor(float size) noexcept { return kSmallestScale + (kLargestScale - kSmallestScale) * size; }

/// Hadamard matrix: every output is a sum of all inputs with different signs. Scaled
/// by 1 / sqrt(8) it keeps the energy.
void mixLines(std::array<float, 8>& x) noexcept
{
    for (const std::size_t half : {std::size_t{1}, std::size_t{2}, std::size_t{4}}) {
        for (std::size_t start = 0; start < x.size(); start += 2 * half) {
            for (std::size_t i = start; i < start + half; ++i) {
                const float a = x[i];
                const float b = x[i + half];
                x[i] = a + b;
                x[i + half] = a - b;
            }
        }
    }
    for (float& value : x)
        value *= kLineScale;
}
}  // namespace

/// Schroeder's all-pass filter.
float RoomReverb::Diffuser::process(float x) noexcept
{
    const float old = line.read(delay - 1);
    const float now = x - kDiffusion * old;
    line.write(now);
    return kDiffusion * now + old;
}

void RoomReverb::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    switch_.prepare(sampleRate);
    mix_.prepare(sampleRate);
    scale_.setLength(kScaleRampSeconds * sampleRate);
    for (auto* ramp : {&decayRate_, &damping_})
        ramp->setLength(kCoefficientRampSeconds * sampleRate / kTickSamples);

    lowCut_.setFrequency(kLowCutHz, sampleRate);
    for (std::size_t i = 0; i < diffusers_.size(); ++i) {
        diffusers_[i].delay = static_cast<std::size_t>(std::lround(kDiffusersMs[i] * 0.001 * sampleRate));
        diffusers_[i].line.prepare(static_cast<double>(diffusers_[i].delay));
    }
    wobbleDepth_ = kWobbleSeconds * sampleRate;
    wobble_.prepare(sampleRate);
    wobble_.setRate(kWobbleHz, true);
    for (std::size_t i = 0; i < kLines; ++i) {
        lines_[i].length = kLengthsMs[i] * 0.001 * sampleRate;
        lines_[i].delay.prepare(lines_[i].length * static_cast<double>(kLargestScale) + wobbleDepth_);
    }
    updateCoefficients();
    reset();
}

void RoomReverb::reset() noexcept
{
    lowCut_.reset();
    for (Diffuser& diffuser : diffusers_)
        diffuser.line.reset();
    for (Line& line : lines_) {
        line.delay.reset();
        line.damping.reset();
    }
    wobble_.reset();
}

void RoomReverb::setControls(const Controls& controls, bool atOnce) noexcept
{
    const bool jump = atOnce || switch_.idle();  // nothing to hear, so nothing to smooth
    mix_.set(controls.mix, jump);
    scale_.setTarget(scaleFor(controls.size));
    decayRate_.setTarget(1.0f / controls.decaySeconds);
    damping_.setTarget(controls.damping);
    if (jump)
        scale_.snap(scale_.target());  // otherwise it moves in process()
    if (scale_.value() != usedScale_ || decayRate_.moving() || damping_.moving()) {
        for (auto* ramp : {&decayRate_, &damping_}) {
            if (jump)
                ramp->snap(ramp->target());
            else
                ramp->next();
        }
        updateCoefficients();
    }
    switch_.set(controls.on, atOnce);
}

void RoomReverb::updateCoefficients() noexcept
{
    const auto decayRate = static_cast<double>(decayRate_.value());
    const double dampingHz =
        kDampingOpenHz * std::pow(kDampingClosedHz / kDampingOpenHz, static_cast<double>(damping_.value()));
    usedScale_ = scale_.value();
    float squares = 0.0f;
    for (Line& line : lines_) {
        // Below 1 for any decay, and nothing else in the loop can add energy.
        const double seconds = line.length * static_cast<double>(usedScale_) / sampleRate_;
        line.feedback = static_cast<float>(std::pow(10.0, -3.0 * seconds * decayRate));
        line.damping.setFrequency(dampingHz, sampleRate_);
        squares += line.feedback * line.feedback;
    }
    // Long decays pile up more sound, so they are sent less.
    sendGain_ = kLevel * std::sqrt(1.0f - squares / static_cast<float>(kLines));
}

void RoomReverb::process(float* left, float* right, std::size_t n) noexcept
{
    if (switch_.idle())
        return;
    for (std::size_t i = 0; i < n; ++i) {
        const float dryLeft = limitEffectInput(left[i]);
        const float dryRight = limitEffectInput(right[i]);
        const float fade = switch_.next();
        const auto scale = static_cast<double>(scale_.next());
        const double angle = 2.0 * std::numbers::pi * wobble_.next();
        const double sine = wobbleDepth_ * std::sin(angle);
        const double cosine = wobbleDepth_ * std::cos(angle);
        const std::array<double, 4> wobbles{sine, cosine, -sine, -cosine};

        // Fades in, so that the reverb does not begin with a step.
        float send = static_cast<float>(lowCut_.highpass(0.5f * (dryLeft + dryRight) * fade)) * sendGain_;
        for (Diffuser& diffuser : diffusers_)
            send = diffuser.process(send);

        std::array<float, kLines> echoes;
        float wetLeft = 0.0f;
        float wetRight = 0.0f;
        for (std::size_t k = 0; k < kLines; ++k) {
            Line& line = lines_[k];
            const float echo = line.delay.readLinear(line.length * scale + wobbles[k % 4] - 1.0);
            echoes[k] = static_cast<float>(line.damping.lowpass(echo)) * line.feedback;
            wetLeft += k % 2 == 0 ? echo : -echo;    // + - + - + - + -
            wetRight += k % 4 < 2 ? echo : -echo;    // + + - - + + - -
        }
        mixLines(echoes);
        for (std::size_t k = 0; k < kLines; ++k)
            lines_[k].delay.write(send + echoes[k]);

        mix_.advance();
        left[i] = dryLeft * (1.0f - fade) + mix_.mix(dryLeft, wetLeft * kLineScale) * fade;
        right[i] = dryRight * (1.0f - fade) + mix_.mix(dryRight, wetRight * kLineScale) * fade;
    }
    if (switch_.idle())
        reset();
}

}  // namespace ampie
