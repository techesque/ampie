// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dsp/text_file.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace ampie {

namespace {
constexpr std::uintmax_t kMaxFileSize = 1 << 20;
}

std::string readTextFile(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error))
        throw std::runtime_error("cannot read \"" + path.string() + "\"");
    if (const auto size = std::filesystem::file_size(path, error); error || size > kMaxFileSize)
        throw std::runtime_error("\"" + path.string() + "\" is too large");

    std::ifstream in(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in)
        throw std::runtime_error("cannot read \"" + path.string() + "\"");
    return text;
}

void writeTextFile(const std::filesystem::path& path, std::string_view text)
{
    std::filesystem::path temporary = path;
    temporary += ".tmp";

    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();

    std::error_code error;
    if (out)
        std::filesystem::rename(temporary, path, error);
    if (!out || error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("cannot write \"" + path.string() + "\"");
    }
}

}  // namespace ampie
