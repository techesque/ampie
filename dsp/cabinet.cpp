// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/cabinet.hpp"

#include <algorithm>
#include <cmath>

// Build an AVX2 copy of the convolution kernel, picked at load time. The
// resolver runs too early for the sanitizers, so they get the plain version.
#if defined(__x86_64__) && defined(__gnu_linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__) && \
    defined(__GNUC__) && !defined(__clang__)
#define AMPIE_SIMD_CLONES __attribute__((target_clones("default", "arch=x86-64-v3")))
#else
#define AMPIE_SIMD_CLONES
#endif

namespace ampie {

namespace {

/// Direct-form convolution, one output sample. At guitar-cabinet lengths this
/// is cheap, has no latency, and costs the same for every block, with none of
/// the periodic load spikes of a partitioned FFT.
AMPIE_SIMD_CLONES
float dotProduct(const float* a, const float* b, std::size_t n) noexcept
{
    constexpr std::size_t kLanes = kIrTapAlignment;
    float sums[kLanes] = {};
    for (std::size_t i = 0; i < n; i += kLanes)
        for (std::size_t lane = 0; lane < kLanes; ++lane)
            sums[lane] += a[i + lane] * b[i + lane];
    float total = 0.0f;
    for (const float s : sums)
        total += s;
    return total;
}

}  // namespace

// --- Fallback cabinet -------------------------------------------------------

void FallbackCab::prepare(double sampleRate)
{
    // Roughly a closed-back 12": box resonance, a scoop above it, the cone's
    // upper-mid peak, then a steep roll-off.
    filters_[0].setHighpass(75.0, 0.8, sampleRate);
    filters_[1].setBell(115.0, 1.1, 3.0, sampleRate);
    filters_[2].setBell(420.0, 0.8, -3.5, sampleRate);
    filters_[3].setBell(2600.0, 1.0, 5.0, sampleRate);
    filters_[4].setLowpass(4700.0, 0.6, sampleRate);
    filters_[5].setLowpass(5200.0, 1.1, sampleRate);

    // Match the level of normalised IRs, using the same measure.
    level_ = 1.0f;
    reset();
    std::vector<float> response(static_cast<std::size_t>(0.1 * sampleRate));
    for (std::size_t i = 0; i < response.size(); ++i)
        response[i] = process(i == 0 ? 1.0f : 0.0f);
    level_ = static_cast<float>(1.0 / guitarBandGain(response, sampleRate));
    reset();
}

void FallbackCab::reset() noexcept
{
    for (auto& f : filters_)
        f.reset();
}

float FallbackCab::process(float x) noexcept
{
    double v = x;
    for (auto& f : filters_)
        v = f.process(v);
    return static_cast<float>(v) * level_;
}

// --- Cabinet ----------------------------------------------------------------

Cabinet::~Cabinet()
{
    if (previous_.ir != loaded_)
        delete previous_.ir;
    delete loaded_;
}

void Cabinet::prepare(double sampleRate)
{
    finishFade();
    if (loaded_ && loaded_->sampleRate != sampleRate) {
        delete loaded_;
        loaded_ = nullptr;
        current_ = {};
    }
    mailbox_.collect();

    sampleRate_ = sampleRate;
    fadeLength_ = std::max(1, static_cast<int>(0.02 * sampleRate));
    historySize_ = (maxIrTaps(sampleRate) + kIrTapAlignment - 1) / kIrTapAlignment * kIrTapAlignment;
    history_.assign(2 * historySize_, 0.0f);
    historyPos_ = 0;
    fallback_.prepare(sampleRate);
}

void Cabinet::reset() noexcept
{
    std::fill(history_.begin(), history_.end(), 0.0f);
    fallback_.reset();
}

void Cabinet::acceptPendingIr() noexcept
{
    CabIr* incoming = mailbox_.take();
    if (!incoming)
        return;
    // An IR prepared before a sample-rate change would be out of tune.
    if (!incoming->empty() && (incoming->sampleRate != sampleRate_ || incoming->reversedTaps.size() > historySize_)) {
        mailbox_.retire(incoming);
        return;
    }
    // The old IR may still be audible; then finishFade() retires it.
    if (loaded_ && current_.ir != loaded_)
        mailbox_.retire(loaded_);
    loaded_ = incoming;
}

void Cabinet::finishFade() noexcept
{
    if (previous_.ir && previous_.ir != loaded_)
        mailbox_.retire(previous_.ir);
    previous_ = {};
    fadeRemaining_ = 0;
}

void Cabinet::tick(bool enabled, bool immediate) noexcept
{
    if (fadeRemaining_ > 0)
        return;  // one crossfade at a time; the next change waits its turn
    acceptPendingIr();

    Source wanted;
    if (!enabled)
        wanted = {Kind::direct, nullptr};
    else if (loaded_ && !loaded_->empty())
        wanted = {Kind::ir, loaded_};
    if (wanted == current_)
        return;

    if (wanted.kind == Kind::fallback)
        fallback_.reset();
    previous_ = current_;
    current_ = wanted;
    fadeRemaining_ = fadeLength_;
    if (immediate)
        finishFade();
}

float Cabinet::render(const Source& source, float x) noexcept
{
    switch (source.kind) {
    case Kind::fallback:
        return fallback_.process(x);
    case Kind::ir: {
        const auto& taps = source.ir->reversedTaps;
        const float* newest = history_.data() + historyPos_ + historySize_;
        return dotProduct(newest + 1 - taps.size(), taps.data(), taps.size());
    }
    case Kind::direct:
        break;
    }
    return x;
}

void Cabinet::process(float* buffer, std::size_t n) noexcept
{
    for (std::size_t i = 0; i < n; ++i) {
        const float x = buffer[i];
        history_[historyPos_] = x;
        history_[historyPos_ + historySize_] = x;

        float y = render(current_, x);
        if (fadeRemaining_ > 0) {
            const float old = render(previous_, x);
            y += (old - y) * (static_cast<float>(fadeRemaining_) / static_cast<float>(fadeLength_));
            if (--fadeRemaining_ == 0)
                finishFade();
        }
        buffer[i] = y;
        if (++historyPos_ == historySize_)
            historyPos_ = 0;
    }
}

}  // namespace ampie
