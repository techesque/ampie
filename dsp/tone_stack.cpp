// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/tone_stack.hpp"

#include "dsp/common.hpp"

namespace ampie {

namespace {
constexpr float kRangeDb = 12.0f;
float knobToDb(float knob) noexcept { return (knob - 5.0f) * (kRangeDb / 5.0f); }
}  // namespace

void ToneStack::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    for (auto* ramp : {&bassDb_, &midDb_, &trebleDb_})
        ramp->setLength(0.03 * sampleRate / kTickSamples);
    updateCoefficients();
    reset();
}

void ToneStack::reset() noexcept
{
    bass_.reset();
    mid_.reset();
    treble_.reset();
}

void ToneStack::setVoicing(const VoicingSpec& spec) noexcept
{
    spec_ = &spec;
    snapToTargets();
    reset();
}

void ToneStack::setTargets(float bass, float mid, float treble) noexcept
{
    bassDb_.setTarget(knobToDb(bass));
    midDb_.setTarget(knobToDb(mid));
    trebleDb_.setTarget(knobToDb(treble));
}

void ToneStack::snapToTargets() noexcept
{
    for (auto* ramp : {&bassDb_, &midDb_, &trebleDb_})
        ramp->snap(ramp->target());
    updateCoefficients();
}

void ToneStack::tick() noexcept
{
    if (!bassDb_.moving() && !midDb_.moving() && !trebleDb_.moving())
        return;
    bassDb_.next();
    midDb_.next();
    trebleDb_.next();
    updateCoefficients();
}

void ToneStack::updateCoefficients() noexcept
{
    bass_.setLowShelf(spec_->bassHz, 0.7, bassDb_.value(), sampleRate_);
    mid_.setBell(spec_->midHz, spec_->midQ, midDb_.value(), sampleRate_);
    treble_.setHighShelf(spec_->trebleHz, 0.7, trebleDb_.value(), sampleRate_);
}

void ToneStack::process(float* buffer, std::size_t n) noexcept
{
    for (std::size_t i = 0; i < n; ++i)
        buffer[i] = static_cast<float>(treble_.process(mid_.process(bass_.process(buffer[i]))));
}

}  // namespace ampie
