// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/preamp.hpp"

#include "dsp/common.hpp"

namespace ampie {

namespace {
float interpolateDb(float atZero, float atTen, float knob) noexcept
{
    return dbToGain(atZero + (atTen - atZero) * knob * 0.1f);
}
}  // namespace

void Preamp::prepare(double sampleRate, Oversampling oversampling)
{
    sampleRate_ = sampleRate;
    oversampler_.prepare(oversampling);
    for (auto& stage : stages_)
        stage.drive.setLength(0.02 * sampleRate);
    level_.setLength(0.02 * sampleRate);
    setVoicing(*spec_, gainKnob_ < 0.0f ? paramInfo(ParamId::gain).def : gainKnob_);
}

void Preamp::reset() noexcept
{
    inputHighpass_.reset();
    bright_.reset();
    oversampler_.reset();
    for (auto& stage : stages_) {
        stage.coupling.reset();
        stage.rolloff.reset();
    }
}

void Preamp::setVoicing(const VoicingSpec& spec, float gainKnob) noexcept
{
    spec_ = &spec;
    inputHighpass_.setHighpass(spec.inputHighpassHz, 0.6, sampleRate_);
    bright_.setHighShelf(spec.brightHz, 0.6, spec.brightDb, sampleRate_);

    const double innerRate = sampleRate_ * oversampler_.factor();
    for (std::size_t i = 0; i < kPreampStages; ++i) {
        const auto& s = spec.stages[i];
        stages_[i].shaper = AsymmetricShaper(s.bias, s.negativeLimit);
        stages_[i].coupling.setFrequency(s.couplingHz, innerRate);
        stages_[i].rolloff.setFrequency(s.rolloffHz, innerRate);
    }

    gainKnob_ = -1.0f;
    setGain(gainKnob);
    for (auto& stage : stages_)
        stage.drive.snap(stage.drive.target());
    level_.snap(level_.target());
    reset();
}

void Preamp::setGain(float knob) noexcept
{
    if (knob == gainKnob_)
        return;
    gainKnob_ = knob;
    for (std::size_t i = 0; i < kPreampStages; ++i)
        stages_[i].drive.setTarget(interpolateDb(spec_->stages[i].driveMinDb, spec_->stages[i].driveMaxDb, knob));
    level_.setTarget(interpolateDb(spec_->outputMinDb, spec_->outputMaxDb, knob));
}

void Preamp::process(float* buffer, std::size_t n) noexcept
{
    for (std::size_t i = 0; i < n; ++i) {
        const double x = bright_.process(inputHighpass_.process(buffer[i]));

        for (auto& stage : stages_)
            stage.drive.next();

        const double y = oversampler_.process(x, [this](double v) noexcept {
            for (auto& stage : stages_) {
                v = stage.shaper(v * stage.drive.value());
                v = stage.rolloff.lowpass(stage.coupling.highpass(v));
            }
            return v;
        });
        buffer[i] = static_cast<float>(y * level_.next());
    }
}

}  // namespace ampie
