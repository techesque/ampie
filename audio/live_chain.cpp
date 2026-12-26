// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/live_chain.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace ampie {

namespace {
/// Assumed until a server says otherwise, so that IRs can be checked at once.
constexpr unsigned kInitialRate = 48000;
constexpr std::size_t kChunk = 256;

/// NaN is skipped, because no comparison with it is true.
float peakOf(const float* samples, std::size_t n) noexcept
{
    float peak = 0.0f;
    for (std::size_t i = 0; i < n; ++i)
        peak = std::max(peak, std::fabs(samples[i]));
    return peak;
}
}  // namespace

LiveChain::LiveChain() : sessionRate_(kInitialRate)
{
    params().setMuted(true);
    prepare(kInitialRate);
}

void LiveChain::process(const float* in, float* left, float* right, std::size_t n) noexcept
{
    inProcess_.store(true);
    const unsigned prepared = preparedRate_.load();
    const bool ready = prepared != 0 && prepared == sessionRate_.load();

    if (in)
        inputPeak_.add(peakOf(in, n));

    // Working in local buffers allows for missing outputs and for a server that
    // hands out the same buffer twice.
    float chunk[kChunk];
    float chunkRight[kChunk];
    for (std::size_t done = 0; done < n;) {
        const std::size_t count = std::min(n - done, kChunk);
        if (in && ready)
            std::copy_n(in + done, count, chunk);
        else
            std::fill_n(chunk, count, 0.0f);
        if (ready)
            chain_.process(chunk, chunk, chunkRight, count);
        else
            std::fill_n(chunkRight, count, 0.0f);
        outputPeak_.add(std::max(peakOf(chunk, count), peakOf(chunkRight, count)));
        if (left)
            std::copy_n(chunk, count, left + done);
        if (right)
            std::copy_n(chunkRight, count, right + done);
        done += count;
    }
    inProcess_.store(false);
}

void LiveChain::update()
{
    chain_.collectRetiredIrs();
    if (const unsigned rate = sessionRate_.load(); rate != attemptedRate_)
        prepare(rate);
}

void LiveChain::restart() { prepare(sessionRate_.load()); }

void LiveChain::prepare(unsigned rate)
{
    attemptedRate_ = rate;
    preparedRate_.store(0);
    while (inProcess_.load())
        std::this_thread::sleep_for(std::chrono::microseconds(100));

    try {
        chain_.prepare(rate);
    } catch (const std::invalid_argument&) {
        rateError_ = "The sample rate of " + std::to_string(rate) + " Hz is not supported.";
        return;  // stays silent
    }
    rateError_.clear();

    // The chain keeps its IR if the rate is the same, but not otherwise.
    const bool rateChanged = rate != chainRate_;
    chainRate_ = rate;
    if (rateChanged && !irPath_.empty()) {
        const auto path = irPath_;
        clearIr();  // it was prepared for another rate
        restoreIr(path);
    }
    preparedRate_.store(rate);
}

void LiveChain::loadIr(const std::filesystem::path& path)
{
    try {
        chain_.publishIr(ampie::loadIr(path, chainRate_));
        irPath_ = path;
        missingIr_.clear();
        irError_.clear();
    } catch (const IrError& e) {
        irError_ = e.what();
        ++irFailures_;
    }
}

void LiveChain::restoreIr(const std::filesystem::path& path)
{
    const unsigned failuresBefore = irFailures_;
    loadIr(path);
    if (irFailures_ == failuresBefore)
        return;
    const std::string error = irError_;
    clearIr();
    irError_ = error;
    missingIr_ = path;
}

void LiveChain::clearIr()
{
    chain_.publishIr(nullptr);
    irPath_.clear();
    missingIr_.clear();
    irError_.clear();
}

}  // namespace ampie
