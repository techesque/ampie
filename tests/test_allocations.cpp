// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Proves that processing never touches the heap. The C allocator itself is
// replaced, so this catches malloc and free as well as new and delete, from any
// library. Own executable, because the replacement affects the whole program.
#include "audio/live_chain.hpp"
#include "dsp/amp_chain.hpp"
#include "tests/check.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <string>

extern "C" {
void* __libc_malloc(std::size_t);
void* __libc_calloc(std::size_t, std::size_t);
void* __libc_realloc(void*, std::size_t);
void* __libc_memalign(std::size_t, std::size_t);
void __libc_free(void*);
}

namespace {
thread_local bool watching = false;
thread_local int calls = 0;
void note() noexcept
{
    if (watching)
        ++calls;
}
}  // namespace

extern "C" {
void* malloc(std::size_t n) noexcept { note(); return __libc_malloc(n); }
void* calloc(std::size_t n, std::size_t size) noexcept { note(); return __libc_calloc(n, size); }
void* realloc(void* p, std::size_t n) noexcept { note(); return __libc_realloc(p, n); }
void* aligned_alloc(std::size_t alignment, std::size_t n) noexcept { note(); return __libc_memalign(alignment, n); }
void free(void* p) noexcept { note(); __libc_free(p); }
}

using namespace ampie;
using namespace test;

TEST_CASE(no_allocations)
{
    // First make sure the counter works.
    watching = true;
    std::unique_ptr<int> volatile_probe(new int(1));
    asm volatile("" : : "g"(volatile_probe.get()) : "memory");
    volatile_probe.reset();
    watching = false;
    CHECK(calls == 2);
    calls = 0;

    AmpChain chain;
    chain.prepare(48000.0);
    std::mt19937 random(5);
    const auto in = guitar(0.5, 1024);
    auto broken = in;
    broken[100] = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> out(in.size());
    std::vector<float> right(in.size());

    for (int block = 0; block < 5000; ++block) {
        // Exercise every path: parameter moves, voicing fades, IR swaps and
        // retirement, bad input, and recovery from an internal fault.
        const auto& info = kParams[random() % kParamCount];
        chain.params().set(info.id, info.min + (info.max - info.min) * static_cast<float>(random() % 101) / 100.0f);
        if (block % 40 == 0)
            chain.params().setVoicing(static_cast<Voicing>(random() % 3));
        if (block % 25 == 0)
            chain.params().setCabEnabled(random() % 3 != 0);
        if (block % 30 == 0)
            chain.params().setBypass(random() % 2);
        if (block % 45 == 0)
            chain.params().setMonoOutput(random() % 2);
        if (block % 35 == 0)
            chain.params().setMuted(random() % 2);
        if (block % 10 == 0) {
            auto ir = prepareIr(noise(1.0, 1 + random() % 3000, random()), 48000.0, 48000.0);
            if (block % 500 == 0)
                ir->reversedTaps[0] = std::numeric_limits<float>::quiet_NaN();
            chain.publishIr(std::move(ir));
        }
        constexpr std::array<std::size_t, 6> kBlocks{1, 64, 100, 128, 512, 1024};
        const auto& source = block % 50 == 0 ? broken : in;

        watching = true;
        chain.process(source.data(), out.data(), right.data(), kBlocks[random() % kBlocks.size()]);
        watching = false;
    }
    CHECK_MSG(calls == 0, std::to_string(calls) + " allocator calls");
}

/// With every effect on, while its controls and switches move.
TEST_CASE(no_allocations_effects)
{
    calls = 0;
    AmpChain chain;
    chain.prepare(48000.0);
    std::mt19937 random(6);
    const auto in = guitar(0.5, 512);
    std::vector<float> out(in.size());
    std::vector<float> right(in.size());
    for (int block = 0; block < 2000; ++block) {
        for (const auto& info : kParams) {
            if (!isEffectParam(info.id))
                continue;
            if (info.kind == ParamKind::onOff)
                chain.params().set(info.id, block % 100 < 90 ? 1.0f : 0.0f);
            else if (random() % 20 == 0)
                chain.params().set(info.id, random() % 2 ? info.max : info.min);
        }
        watching = true;
        chain.process(in.data(), out.data(), right.data(), 1 + random() % in.size());
        watching = false;
    }
    CHECK_MSG(calls == 0, std::to_string(calls) + " allocator calls");
}

/// The same for the layer that the JACK callback calls.
TEST_CASE(no_allocations_live)
{
    calls = 0;
    LiveChain live;
    live.params().setMuted(false);
    const auto in = guitar(0.5, 2048);
    std::vector<float> left(in.size());
    std::vector<float> right(in.size());
    for (int block = 0; block < 200; ++block) {
        if (block % 50 == 0) {
            live.setSessionRate(block % 100 == 0 ? 44100 : 48000);
            if (block != 150)  // also run with an update outstanding
                live.update();
        }
        watching = true;
        live.process(block % 9 == 0 ? nullptr : in.data(), left.data(), block % 7 == 0 ? nullptr : right.data(), in.size());
        watching = false;
    }
    CHECK_MSG(calls == 0, std::to_string(calls) + " allocator calls");
}
