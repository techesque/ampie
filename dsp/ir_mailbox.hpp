// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Lock-free hand-over of impulse responses between a worker and the audio
// thread. Ownership moves in with publish() and back out through retire(), so
// memory is only ever freed on the worker's side.
#pragma once

#include "dsp/cab_ir.hpp"

#include <atomic>
#include <memory>

namespace ampie {

class IrMailbox {
public:
    IrMailbox() = default;
    ~IrMailbox()
    {
        delete pending_.load(std::memory_order_acquire);
        collect();
    }
    IrMailbox(const IrMailbox&) = delete;
    IrMailbox& operator=(const IrMailbox&) = delete;

    // --- Worker side ---

    /// Offer an IR. One that the audio thread has not picked up yet is replaced.
    void publish(std::unique_ptr<CabIr> ir)
    {
        delete pending_.exchange(ir.release(), std::memory_order_acq_rel);
        collect();
    }

    /// Free IRs the audio thread has finished with.
    void collect()
    {
        CabIr* ir = retired_.exchange(nullptr, std::memory_order_acquire);
        while (ir) {
            CabIr* next = ir->nextRetired;
            delete ir;
            ir = next;
        }
    }

    // --- Audio side ---

    CabIr* take() noexcept
    {
        // The plain load keeps the common empty case free of a locked instruction.
        if (!pending_.load(std::memory_order_relaxed))
            return nullptr;
        return pending_.exchange(nullptr, std::memory_order_acquire);
    }

    /// The only competing write is collect() emptying the list, so this loop
    /// cannot spin for long.
    void retire(CabIr* ir) noexcept
    {
        CabIr* head = retired_.load(std::memory_order_relaxed);
        do {
            ir->nextRetired = head;
        } while (!retired_.compare_exchange_weak(head, ir, std::memory_order_release, std::memory_order_relaxed));
    }

private:
    std::atomic<CabIr*> pending_{nullptr};
    std::atomic<CabIr*> retired_{nullptr};
    static_assert(std::atomic<CabIr*>::is_always_lock_free);
};

}  // namespace ampie
