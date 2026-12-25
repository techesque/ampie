// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Small settings files. Not for the audio thread.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace ampie {

/// Both throw std::runtime_error with a readable message.
std::string readTextFile(const std::filesystem::path& path);
/// Writes to a temporary file and renames it, so a failure cannot leave a
/// half-written file behind or damage the previous one.
void writeTextFile(const std::filesystem::path& path, std::string_view text);

}  // namespace ampie
