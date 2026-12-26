// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/amp_chain.hpp"

#include "dsp/denormals.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace ampie {

namespace {
/// Far above full scale, but low enough to keep later arithmetic in range.
constexpr float kInputLimit = 16.0f;
constexpr double kGainRampSeconds = 0.02;
constexpr double kFadeSeconds = 0.01;
constexpr double kSettleSeconds = 0.01;

float masterGain(float db) noexcept { return db <= paramInfo(ParamId::master).min ? 0.0f : dbToGain(db); }
}  // namespace

void AmpChain::prepare(double sampleRate)
{
    if (!(sampleRate >= kMinSampleRate && sampleRate <= kMaxSampleRate))
        throw std::invalid_argument("unsupported sample rate");

    sampleRate_ = sampleRate;
    tickPos_ = 0;
    firstTick_ = true;
    settleTicks_ = 0;

    for (auto* ramp : {&inputGain_, &master_, &bypassMix_, &monoMix_})
        ramp->setLength(kGainRampSeconds * sampleRate);
    for (auto* ramp : {&muteGain_, &voicingFade_})
        ramp->setLength(kFadeSeconds * sampleRate);
    voicingFade_.snap(1.0f);

    dcBlocker_.setFrequency(10.0, sampleRate);
    dcBlocker_.reset();
    gate_.prepare(sampleRate);
    compressor_.prepare(sampleRate);
    preamp_.prepare(sampleRate);
    tone_.prepare(sampleRate);
    power_.prepare(sampleRate);
    cabinet_.prepare(sampleRate);
    tremolo_.prepare(sampleRate);
    chorus_.prepare(sampleRate);
    spring_.prepare(sampleRate);
    room_.prepare(sampleRate);
    limiter_.prepare(sampleRate);
}

void AmpChain::publishIr(std::unique_ptr<CabIr> ir)
{
    cabinet_.mailbox().publish(ir ? std::move(ir) : std::make_unique<CabIr>());
}

void AmpChain::process(const float* in, float* left, float* right, std::size_t n) noexcept
{
    if (sampleRate_ == 0.0) {
        std::fill_n(left, n, 0.0f);
        std::fill_n(right, n, 0.0f);
        return;
    }
    const ScopedFlushDenormals flushDenormals;
    while (n > 0) {
        if (tickPos_ == 0)
            tick();
        const std::size_t count = std::min(n, kTickSamples - tickPos_);
        processChunk(in, left, right, count);
        tickPos_ = (tickPos_ + count) % kTickSamples;
        in += count;
        left += count;
        right += count;
        n -= count;
    }
}

void AmpChain::tick() noexcept
{
    inputGain_.setTarget(dbToGain(params_.get(ParamId::input)));
    gate_.setThreshold(params_.get(ParamId::gate));
    tone_.setTargets(params_.get(ParamId::bass), params_.get(ParamId::mid), params_.get(ParamId::treble));
    power_.setPresence(params_.get(ParamId::presence));
    master_.setTarget(masterGain(params_.get(ParamId::master)));
    bypassMix_.setTarget(params_.bypass() ? 1.0f : 0.0f);
    monoMix_.setTarget(params_.monoOutput() ? 1.0f : 0.0f);
    muteGain_.setTarget(params_.muted() ? 0.0f : 1.0f);
    cabinet_.tick(params_.cabEnabled(), firstTick_);
    setEffectControls(firstTick_);

    if (firstTick_) {
        // Start at the requested settings instead of gliding to them.
        firstTick_ = false;
        for (auto* ramp : {&inputGain_, &master_, &bypassMix_, &monoMix_, &muteGain_})
            ramp->snap(ramp->target());
        applyVoicing(params_.voicing());
    } else {
        updateVoicingFade();
        preamp_.setGain(params_.get(ParamId::gain));
        tone_.tick();
        power_.tick();
    }
}

/// Knobs without a unit go from 0 to 10, and the effects take them from 0 to 1.
void AmpChain::setEffectControls(bool atOnce) noexcept
{
    const auto value = [this](ParamId id) { return params_.get(id); };
    const auto share = [this](ParamId id) { return params_.get(id) * 0.1f; };

    compressor_.setControls({.on = params_.isOn(ParamId::compOn),
                             .thresholdDb = value(ParamId::compThreshold),
                             .ratio = value(ParamId::compRatio),
                             .attackMs = value(ParamId::compAttack),
                             .releaseMs = value(ParamId::compRelease),
                             .makeupDb = value(ParamId::compMakeup)},
                            atOnce);
    tremolo_.setControls({.on = params_.isOn(ParamId::tremOn),
                          .vibrato = params_.isOn(ParamId::tremMode),
                          .rateHz = value(ParamId::tremRate),
                          .depth = share(ParamId::tremDepth)},
                         atOnce);
    chorus_.setControls({.on = params_.isOn(ParamId::chorusOn),
                         .rateHz = value(ParamId::chorusRate),
                         .depth = share(ParamId::chorusDepth),
                         .mix = share(ParamId::chorusMix)},
                        atOnce);
    spring_.setControls({.on = params_.isOn(ParamId::springOn),
                         .mix = share(ParamId::springMix),
                         .decaySeconds = value(ParamId::springDecay),
                         .tone = share(ParamId::springTone)},
                        atOnce);
    room_.setControls({.on = params_.isOn(ParamId::roomOn),
                       .mix = share(ParamId::roomMix),
                       .size = share(ParamId::roomSize),
                       .decaySeconds = value(ParamId::roomDecay),
                       .damping = share(ParamId::roomDamping)},
                      atOnce);
}

void AmpChain::applyVoicing(Voicing voicing) noexcept
{
    voicing_ = voicing;
    const VoicingSpec& spec = voicingSpec(voicing);
    preamp_.setVoicing(spec, params_.get(ParamId::gain));
    tone_.setVoicing(spec);
    power_.setVoicing(spec);
}

void AmpChain::updateVoicingFade() noexcept
{
    const Voicing wanted = params_.voicing();
    if (wanted != voicing_) {
        voicingFade_.setTarget(0.0f);
        if (!voicingFade_.moving()) {
            applyVoicing(wanted);
            settleTicks_ = static_cast<int>(kSettleSeconds * sampleRate_ / kTickSamples);
        }
    } else if (settleTicks_ > 0) {
        --settleTicks_;
    } else {
        voicingFade_.setTarget(1.0f);
    }
}

void AmpChain::processChunk(const float* in, float* left, float* right, std::size_t n) noexcept
{
    float dry[kTickSamples];
    float wet[kTickSamples];  // both sides, as long as they are the same
    float wetRight[kTickSamples];

    for (std::size_t i = 0; i < n; ++i) {
        dry[i] = isFinite(in[i]) ? std::clamp(in[i], -kInputLimit, kInputLimit) : 0.0f;
        wet[i] = static_cast<float>(dcBlocker_.highpass(dry[i] * inputGain_.next()));
    }

    // Each effect leaves the signal alone while it is switched off.
    gate_.process(wet, n);
    compressor_.process(wet, n);  // after the gate, so that it cannot lift hum over the threshold
    preamp_.process(wet, n);
    tone_.process(wet, n);
    power_.process(wet, n);
    for (std::size_t i = 0; i < n; ++i)
        wet[i] *= voicingFade_.next();
    cabinet_.process(wet, n);
    silenceFaults(wet, wet, n);

    tremolo_.process(wet, n);
    std::copy_n(wet, n, wetRight);
    chorus_.process(wet, wetRight, n);
    spring_.process(wet, wetRight, n);
    room_.process(wet, wetRight, n);
    silenceFaults(wet, wetRight, n);

    for (std::size_t i = 0; i < n; ++i) {
        const float master = master_.next();
        const float mix = bypassMix_.next();
        const float mono = monoMix_.next();
        const float l = wet[i] * master * (1.0f - mix) + dry[i] * mix;  // exactly dry at 1
        const float r = wetRight[i] * master * (1.0f - mix) + dry[i] * mix;
        const float middle = 0.5f * (l + r) * mono;
        left[i] = l * (1.0f - mono) + middle;
        right[i] = r * (1.0f - mono) + middle;
    }
    limiter_.process(left, right, n);
    for (std::size_t i = 0; i < n; ++i) {
        const float mute = muteGain_.next();
        left[i] *= mute;
        right[i] *= mute;
    }
}

/// Checked before the effects with long delay lines, so that a fault cannot get into them
/// and come out later, and again after them.
void AmpChain::silenceFaults(float* left, float* right, std::size_t n) noexcept
{
    if (std::all_of(left, left + n, isFinite) && std::all_of(right, right + n, isFinite))
        return;
    std::fill_n(left, n, 0.0f);
    std::fill_n(right, n, 0.0f);
    recoverFromFault();
}

/// Something upstream produced NaN or infinity. Clear every filter so it cannot
/// persist, and come back with a fade.
void AmpChain::recoverFromFault() noexcept
{
    dcBlocker_.reset();
    gate_.reset();
    compressor_.reset();
    preamp_.reset();
    tone_.reset();
    power_.reset();
    cabinet_.reset();
    tremolo_.reset();
    chorus_.reset();
    spring_.reset();
    room_.reset();
    voicingFade_.snap(0.0f);
    settleTicks_ = static_cast<int>(kSettleSeconds * sampleRate_ / kTickSamples);
}

}  // namespace ampie
