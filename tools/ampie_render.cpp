// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// ampie-render: run a WAV file through the amplifier offline.
#include "dsp/amp_chain.hpp"
#include "dsp/cab_ir.hpp"
#include "dsp/preset.hpp"

#include <sndfile.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr const char* kUsage =
    "Usage: ampie-render in.wav out.wav [--preset p.json] [--ir cab.wav]\n"
    "\n"
    "Processes a guitar recording with the same DSP as the ampie application.\n"
    "Only the first channel is used. The output is a 24-bit WAV file at the input's\n"
    "sample rate and length. It is stereo if the preset uses the chorus or a reverb,\n"
    "and otherwise mono.\n"
    "\n"
    "  --preset FILE  settings to use (default: built-in defaults)\n"
    "  --ir FILE      cabinet impulse response; overrides the preset's cabinet\n"
    "  --help         show this message\n";

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Options {
    fs::path input;
    fs::path output;
    std::optional<fs::path> preset;
    std::optional<fs::path> ir;
};

Options parseArguments(const std::vector<std::string_view>& args)
{
    Options options;
    std::vector<fs::path> files;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--preset" || args[i] == "--ir") {
            if (i + 1 == args.size())
                throw UsageError(std::string(args[i]) + " needs a file name");
            (args[i] == "--ir" ? options.ir : options.preset) = fs::path(args[i + 1]);
            ++i;
        } else if (args[i].starts_with("--")) {
            throw UsageError("unknown option " + std::string(args[i]));
        } else {
            files.emplace_back(args[i]);
        }
    }
    if (files.size() != 2)
        throw UsageError("expected an input file and an output file");
    options.input = files[0];
    options.output = files[1];
    return options;
}

using SoundFile = std::unique_ptr<SNDFILE, int (*)(SNDFILE*)>;

void render(const Options& options)
{
    SF_INFO inInfo{};
    const SoundFile in(sf_open(options.input.c_str(), SFM_READ, &inInfo), sf_close);
    if (!in)
        throw std::runtime_error("cannot read \"" + options.input.string() + "\": " + sf_strerror(nullptr));
    if (inInfo.samplerate < ampie::kMinSampleRate || inInfo.samplerate > ampie::kMaxSampleRate)
        throw std::runtime_error("unsupported sample rate: " + std::to_string(inInfo.samplerate) + " Hz");
    if (inInfo.channels > 1)
        std::fprintf(stderr, "ampie-render: note: using channel 1 of %d\n", inInfo.channels);

    // Load everything that can fail before touching the output file.
    ampie::Preset preset;
    fs::path irPath;
    if (options.preset) {
        preset = ampie::loadPreset(*options.preset);
        irPath = ampie::irFile(preset, *options.preset);
    }
    if (options.ir) {
        irPath = *options.ir;
        preset.settings.cabEnabled = true;
    }

    ampie::AmpChain chain;
    chain.prepare(inInfo.samplerate);
    chain.params().apply(preset.settings);
    if (!irPath.empty() && preset.settings.cabEnabled)
        chain.publishIr(ampie::loadIr(irPath, inInfo.samplerate));

    std::error_code ignored;
    for (const fs::path& source : {options.input, options.preset.value_or(fs::path()), irPath})
        if (!source.empty() && fs::equivalent(source, options.output, ignored))
            throw std::runtime_error("the output file would overwrite \"" + source.string() + "\"");

    SF_INFO outInfo{};
    outInfo.samplerate = inInfo.samplerate;
    const bool stereo = std::any_of(ampie::kParams.begin(), ampie::kParams.end(), [&](const ampie::ParamInfo& info) {
        return ampie::isStereoEffect(info.id) && chain.params().isOn(info.id);
    });
    outInfo.channels = stereo ? 2 : 1;
    outInfo.format = SF_FORMAT_WAV | SF_FORMAT_PCM_24;
    SoundFile out(sf_open(options.output.c_str(), SFM_WRITE, &outInfo), sf_close);
    if (!out)
        throw std::runtime_error("cannot write \"" + options.output.string() + "\": " + sf_strerror(nullptr));

    constexpr sf_count_t kBlock = 1024;
    const auto channels = static_cast<std::size_t>(inInfo.channels);
    std::vector<float> frames(static_cast<std::size_t>(kBlock) * channels);
    std::vector<float> left(static_cast<std::size_t>(kBlock));
    std::vector<float> right(left.size());
    std::vector<float> result(stereo ? 2 * left.size() : left.size());
    sf_count_t got = 0;
    while ((got = sf_readf_float(in.get(), frames.data(), kBlock)) > 0) {
        const auto count = static_cast<std::size_t>(got);
        for (std::size_t i = 0; i < count; ++i)
            left[i] = frames[i * channels];
        chain.process(left.data(), left.data(), right.data(), count);
        for (std::size_t i = 0; i < count; ++i) {
            if (stereo) {
                result[2 * i] = left[i];
                result[2 * i + 1] = right[i];
            } else {
                result[i] = left[i];  // both sides are the same
            }
        }
        if (sf_writef_float(out.get(), result.data(), got) != got)
            throw std::runtime_error("cannot write \"" + options.output.string() + "\": " + sf_strerror(out.get()));
    }
    if (sf_error(in.get()) != SF_ERR_NO_ERROR)
        throw std::runtime_error("cannot read \"" + options.input.string() + "\": " + sf_strerror(in.get()));
    if (sf_close(out.release()) != 0)
        throw std::runtime_error("cannot finish writing \"" + options.output.string() + "\"");
}

}  // namespace

int main(int argc, char** argv)
{
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    for (const auto arg : args) {
        if (arg == "--help" || arg == "-h") {
            std::fputs(kUsage, stdout);
            return 0;
        }
    }
    try {
        render(parseArguments(args));
        return 0;
    } catch (const UsageError& e) {
        std::fprintf(stderr, "ampie-render: %s\n\n%s", e.what(), kUsage);
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ampie-render: %s\n", e.what());
        return 1;
    }
}
