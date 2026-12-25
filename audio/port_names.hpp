// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Turns JACK port names into choices a person can recognise. No JACK calls.
#pragma once

#include <string>
#include <vector>

namespace ampie {

struct InputChannel {
    std::string port;   // full JACK name
    std::string label;  // "Scarlett 2i2 USB, input 1 (FL)"

    bool operator==(const InputChannel&) const = default;
};

struct OutputPair {
    std::string left;  // full JACK names; the same port twice for a mono device
    std::string right;
    std::string label;  // "Built-in Audio, outputs 1-2 (FL/FR)"

    bool operator==(const OutputPair&) const = default;
};

std::vector<InputChannel> describeInputs(const std::vector<std::string>& ports);

/// Pairs up each device's ports in order. An odd one left over gets both sides.
std::vector<OutputPair> describeOutputs(const std::vector<std::string>& ports);

}  // namespace ampie
