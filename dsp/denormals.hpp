// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Flush-to-zero / denormals-are-zero for the current scope.
#pragma once

#include <cstdint>

#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

namespace ampie {

class ScopedFlushDenormals {
public:
#if defined(__SSE2__)
    ScopedFlushDenormals() noexcept : saved_(_mm_getcsr())
    {
        _mm_setcsr(saved_ | 0x8040u);  // FTZ (bit 15) and DAZ (bit 6)
    }
    ~ScopedFlushDenormals() { _mm_setcsr(saved_); }
#elif defined(__aarch64__)
    ScopedFlushDenormals() noexcept
    {
        asm volatile("mrs %0, fpcr" : "=r"(saved_));
        asm volatile("msr fpcr, %0" : : "r"(saved_ | (std::uint64_t{1} << 24)));
    }
    ~ScopedFlushDenormals() { asm volatile("msr fpcr, %0" : : "r"(saved_)); }
#else
    ScopedFlushDenormals() noexcept {}
    ~ScopedFlushDenormals() {}
#endif

    ScopedFlushDenormals(const ScopedFlushDenormals&) = delete;
    ScopedFlushDenormals& operator=(const ScopedFlushDenormals&) = delete;

private:
#if defined(__SSE2__)
    unsigned saved_;
#elif defined(__aarch64__)
    std::uint64_t saved_ = 0;
#endif
};

}  // namespace ampie
