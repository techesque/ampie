// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/cab_ir.hpp"

#include "dsp/common.hpp"

#include <sndfile.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace ampie {

namespace {

using std::numbers::pi;

constexpr double kFadeSeconds = 0.005;
constexpr int kSincZeroCrossings = 32;
constexpr double kKaiserBeta = 9.0;

double besselI0(double x)
{
    double sum = 1.0;
    double term = 1.0;
    for (int k = 1; k < 50; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < sum * 1e-15)
            break;
    }
    return sum;
}

/// Offline Kaiser-windowed sinc resampler. Output sample 0 lines up with input
/// sample 0, so no delay is added. Scaled to preserve frequency response rather
/// than sample values, which is what an impulse response needs.
std::vector<float> resampleIr(const std::vector<float>& in, double from, double to)
{
    const double cutoff = std::min(1.0, to / from);  // relative to the input Nyquist
    const double halfWidth = kSincZeroCrossings / cutoff;
    const double windowScale = 1.0 / besselI0(kKaiserBeta);
    const double ratio = from / to;
    const auto outSize = static_cast<std::size_t>(std::ceil(static_cast<double>(in.size()) / ratio));

    std::vector<float> out(outSize);
    for (std::size_t n = 0; n < outSize; ++n) {
        const double centre = static_cast<double>(n) * ratio;
        const auto first = static_cast<long>(std::max(0.0, std::ceil(centre - halfWidth)));
        const auto last = std::min(static_cast<long>(in.size()) - 1, static_cast<long>(std::floor(centre + halfWidth)));
        double sum = 0.0;
        for (long k = first; k <= last; ++k) {
            const double t = centre - static_cast<double>(k);
            const double u = t / halfWidth;
            const double window = besselI0(kKaiserBeta * std::sqrt(std::max(0.0, 1.0 - u * u))) * windowScale;
            const double arg = pi * cutoff * t;
            const double sinc = std::fabs(arg) < 1e-9 ? 1.0 : std::sin(arg) / arg;
            sum += in[static_cast<std::size_t>(k)] * sinc * cutoff * window;
        }
        out[n] = static_cast<float>(sum * ratio);
    }
    return out;
}

}  // namespace

std::size_t maxIrTaps(double sampleRate) { return static_cast<std::size_t>(std::lround(kIrSeconds * sampleRate)); }

double guitarBandGain(const std::vector<float>& taps, double sampleRate)
{
    constexpr int kPoints = 96;
    constexpr double kLow = 80.0;
    const double high = std::min(5000.0, 0.45 * sampleRate);
    double power = 0.0;
    for (int p = 0; p < kPoints; ++p) {
        const double hz = kLow * std::pow(high / kLow, p / (kPoints - 1.0));
        const std::complex<double> step = std::polar(1.0, -2.0 * pi * hz / sampleRate);
        std::complex<double> phase = 1.0;
        std::complex<double> sum = 0.0;
        for (const float tap : taps) {
            sum += static_cast<double>(tap) * phase;
            phase *= step;
        }
        power += std::norm(sum);
    }
    return std::sqrt(power / kPoints);
}

std::unique_ptr<CabIr> prepareIr(std::vector<float> samples, double sourceRate, double sessionRate)
{
    const auto validRate = [](double r) { return r >= kMinSampleRate && r <= kMaxSampleRate; };
    if (!validRate(sourceRate) || !validRate(sessionRate))
        throw IrError("unsupported sample rate");
    if (samples.empty())
        throw IrError("the impulse response contains no audio");
    if (!std::all_of(samples.begin(), samples.end(), isFinite))
        throw IrError("the impulse response contains invalid samples (NaN or infinity)");

    // Scale to unit peak first, so that extreme but finite input cannot
    // overflow in the arithmetic below.
    float peak = 0.0f;
    for (const float s : samples)
        peak = std::max(peak, std::fabs(s));
    if (peak < 1e-6f)
        throw IrError("the impulse response is silent");
    for (float& s : samples)
        s /= peak;

    if (sourceRate != sessionRate)
        samples = resampleIr(samples, sourceRate, sessionRate);

    const std::size_t limit = maxIrTaps(sessionRate);
    if (samples.size() > limit) {
        samples.resize(limit);
        const auto fade = static_cast<std::size_t>(kFadeSeconds * sessionRate);
        for (std::size_t i = 0; i < fade; ++i) {
            const double phase = static_cast<double>(i + 1) / static_cast<double>(fade);
            samples[limit - fade + i] *= static_cast<float>(0.5 * (1.0 + std::cos(pi * phase)));
        }
    }

    const double gain = guitarBandGain(samples, sessionRate);
    if (!(gain > 1e-4))
        throw IrError("the first 43 ms of the impulse response are silent in the guitar range");
    for (float& s : samples)
        s = static_cast<float>(s / gain);

    auto ir = std::make_unique<CabIr>();
    ir->sampleRate = sessionRate;
    const std::size_t padded = (samples.size() + kIrTapAlignment - 1) / kIrTapAlignment * kIrTapAlignment;
    ir->reversedTaps.assign(padded, 0.0f);
    std::reverse_copy(samples.begin(), samples.end(), ir->reversedTaps.end() - static_cast<std::ptrdiff_t>(samples.size()));
    return ir;
}

std::unique_ptr<CabIr> loadIr(const std::filesystem::path& path, double sessionRate)
{
    SF_INFO info{};
    const std::unique_ptr<SNDFILE, int (*)(SNDFILE*)> file(sf_open(path.c_str(), SFM_READ, &info), sf_close);
    const std::string name = path.filename().string();
    if (!file)
        throw IrError("cannot read \"" + name + "\": " + sf_strerror(nullptr));
    if (info.channels < 1 || info.samplerate < kMinSampleRate || info.samplerate > kMaxSampleRate)
        throw IrError("cannot use \"" + name + "\": unsupported channel count or sample rate");

    // Only the start is needed, plus a margin for the resampler, however long
    // the file claims to be.
    const auto channels = static_cast<std::size_t>(info.channels);
    const auto wanted = static_cast<std::size_t>((kIrSeconds + 0.05) * info.samplerate);
    std::vector<float> frames(wanted * channels);
    const sf_count_t got = sf_readf_float(file.get(), frames.data(), static_cast<sf_count_t>(wanted));
    if (sf_error(file.get()) != SF_ERR_NO_ERROR)
        throw IrError("cannot read \"" + name + "\": " + sf_strerror(file.get()));

    std::vector<float> samples(static_cast<std::size_t>(std::max<sf_count_t>(got, 0)));
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = frames[i * channels];

    try {
        return prepareIr(std::move(samples), info.samplerate, sessionRate);
    } catch (const IrError& e) {
        throw IrError("cannot use \"" + name + "\": " + e.what());
    }
}

}  // namespace ampie
