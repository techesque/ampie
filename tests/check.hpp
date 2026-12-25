// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Minimal test support: named test cases, soft checks, and signal helpers.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace test {

struct Register {
    Register(const char* name, std::function<void()> body);
};

void report(bool ok, const char* expression, const char* file, int line, const std::string& detail = {});

/// Run the case called `name`, or all of them if it is empty. Returns the exit code.
int run(const std::string& name);

// --- Signals ---

std::vector<float> sine(double hz, double amplitude, std::size_t n, double sampleRate = 48000.0);
std::vector<float> noise(double amplitude, std::size_t n, unsigned seed = 1);
/// Repeated decaying low-E power chord, peaking at `amplitude`.
std::vector<float> guitar(double amplitude, std::size_t n, double sampleRate = 48000.0);

double peak(const std::vector<float>& x, std::size_t from = 0);
double rms(const std::vector<float>& x, std::size_t from = 0);
/// Amplitude of one frequency component, over the samples from `from` onward.
double amplitudeAt(const std::vector<float>& x, double hz, std::size_t from = 0, double sampleRate = 48000.0);
double toDb(double gain);

}  // namespace test

#define TEST_CASE(name) \
    static void name(); \
    static const ::test::Register register_##name(#name, name); \
    static void name()

#define CHECK(expression) ::test::report(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
#define CHECK_MSG(expression, detail) \
    ::test::report(static_cast<bool>(expression), #expression, __FILE__, __LINE__, detail)
#define CHECK_THROWS(statement, exception) \
    do { \
        bool caught = false; \
        try { \
            statement; \
        } catch (const exception&) { \
            caught = true; \
        } \
        ::test::report(caught, #statement " throws " #exception, __FILE__, __LINE__); \
    } while (false)
