// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tests/check.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <exception>
#include <numbers>
#include <random>
#include <utility>

namespace test {

namespace {
using std::numbers::pi;

std::vector<std::pair<std::string, std::function<void()>>>& cases()
{
    static std::vector<std::pair<std::string, std::function<void()>>> all;
    return all;
}
int failures = 0;
}  // namespace

Register::Register(const char* name, std::function<void()> body) { cases().emplace_back(name, std::move(body)); }

void report(bool ok, const char* expression, const char* file, int line, const std::string& detail)
{
    if (ok)
        return;
    ++failures;
    std::printf("  FAILED %s:%d: %s%s%s\n", file, line, expression, detail.empty() ? "" : " -- ", detail.c_str());
}

int run(const std::string& name)
{
    int ran = 0;
    for (const auto& [caseName, body] : cases()) {
        if (!name.empty() && name != caseName)
            continue;
        ++ran;
        std::printf("%s\n", caseName.c_str());
        try {
            body();
        } catch (const std::exception& e) {
            ++failures;
            std::printf("  FAILED with exception: %s\n", e.what());
        }
    }
    if (ran == 0) {
        std::printf("no test case called \"%s\"\n", name.c_str());
        return 1;
    }
    std::printf("%d case(s), %d failure(s)\n", ran, failures);
    return failures == 0 ? 0 : 1;
}

std::vector<float> sine(double hz, double amplitude, std::size_t n, double sampleRate)
{
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * pi * std::fmod(hz * static_cast<double>(i) / sampleRate, 1.0)));
    return x;
}

std::vector<float> noise(double amplitude, std::size_t n, unsigned seed)
{
    std::mt19937 random(seed);
    std::uniform_real_distribution<float> uniform(-1.0f, 1.0f);
    std::vector<float> x(n);
    for (float& s : x)
        s = static_cast<float>(amplitude) * uniform(random);
    return x;
}

std::vector<float> guitar(double amplitude, std::size_t n, double sampleRate)
{
    std::vector<float> x(n);
    for (const double f0 : {82.4, 123.5, 164.8}) {
        for (int h = 1; h < 16; ++h) {
            for (std::size_t i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / sampleRate;
                const double sinceStrum = std::fmod(t, 0.5);
                x[i] += static_cast<float>(std::sin(2.0 * pi * f0 * h * t + h * h) * std::min(1.0, sinceStrum * 400.0) *
                                           std::exp(-sinceStrum * (1.5 + 0.6 * h)) / std::pow(h, 1.1));
            }
        }
    }
    const double scale = amplitude / peak(x);
    for (float& s : x)
        s = static_cast<float>(s * scale);
    return x;
}

double peak(const std::vector<float>& x, std::size_t from)
{
    double top = 0.0;
    for (std::size_t i = from; i < x.size(); ++i)
        top = std::max(top, std::fabs(static_cast<double>(x[i])));
    return top;
}

double rms(const std::vector<float>& x, std::size_t from)
{
    double sum = 0.0;
    for (std::size_t i = from; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(x.size() - from));
}

double amplitudeAt(const std::vector<float>& x, double hz, std::size_t from, double sampleRate)
{
    std::complex<double> sum = 0.0;
    double windowSum = 0.0;
    const auto n = static_cast<double>(x.size() - from);
    for (std::size_t i = from; i < x.size(); ++i) {
        const double k = static_cast<double>(i - from);
        const double window = 0.5 - 0.5 * std::cos(2.0 * pi * k / n);
        sum += window * x[i] * std::polar(1.0, -2.0 * pi * hz * k / sampleRate);
        windowSum += window;
    }
    return 2.0 * std::abs(sum) / windowSum;
}

double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1e-30)); }

}  // namespace test
