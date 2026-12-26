// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the ampie-render executable, whose path is the first argument, and
// compares its output with the library.
#include "dsp/amp_chain.hpp"
#include "dsp/preset.hpp"
#include "tests/check.hpp"
#include "tests/temp_dir.hpp"

#include <sndfile.h>
#include <sys/wait.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

using namespace ampie;
using namespace test;

namespace {

std::string renderPath;
std::string presetDir;

int render(const std::string& arguments)
{
    const int status = std::system(("'" + renderPath + "' " + arguments + " 2>&1").c_str());
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string quote(const std::filesystem::path& path) { return "'" + path.string() + "'"; }

void writeWav(const std::filesystem::path& path, const std::vector<float>& samples, int channels)
{
    SF_INFO info{};
    info.samplerate = 44100;
    info.channels = channels;
    info.format = SF_FORMAT_WAV | SF_FORMAT_FLOAT;
    SNDFILE* file = sf_open(path.c_str(), SFM_WRITE, &info);
    sf_write_float(file, samples.data(), static_cast<sf_count_t>(samples.size()));
    sf_close(file);
}

std::vector<float> readWav(const std::filesystem::path& path, int channels = 1)
{
    SF_INFO info{};
    SNDFILE* file = sf_open(path.c_str(), SFM_READ, &info);
    CHECK(file != nullptr);
    if (!file)
        return {};
    CHECK(info.samplerate == 44100 && info.channels == channels);
    CHECK(info.format == (SF_FORMAT_WAV | SF_FORMAT_PCM_24));
    std::vector<float> samples(static_cast<std::size_t>(info.frames * info.channels));
    sf_readf_float(file, samples.data(), info.frames);
    sf_close(file);
    return samples;
}

long readWavFrames(const std::filesystem::path& path)
{
    SF_INFO info{};
    SNDFILE* file = sf_open(path.c_str(), SFM_READ, &info);
    if (!file)
        return -1;
    sf_close(file);
    return static_cast<long>(info.frames);
}

}  // namespace

TEST_CASE(render_tool)
{
    const TempDir dir;
    const auto in = guitar(0.3, 44100, 44100.0);
    auto cab = noise(1.0, 2500, 3);
    for (std::size_t i = 0; i < cab.size(); ++i)
        cab[i] *= std::exp(-static_cast<float>(i) / 200.0f);
    std::vector<float> stereo;
    for (const float s : in) {
        stereo.push_back(s);
        stereo.push_back(0.9f);
    }
    writeWav(dir / "in.wav", in, 1);
    writeWav(dir / "stereo.wav", stereo, 2);
    writeWav(dir / "cab.wav", cab, 1);

    Preset preset;
    preset.settings.voicing = Voicing::lead;
    preset.settings[ParamId::gain] = 8.0f;
    savePreset(preset, dir / "p.json");
    preset.irPath = "cab.wav";  // relative to the preset file
    savePreset(preset, dir / "with-ir.json");

    const auto expected = [&](const AmpSettings& settings, bool ir) {
        AmpChain chain;
        chain.prepare(44100.0);
        chain.params().apply(settings);
        if (ir)
            chain.publishIr(loadIr(dir / "cab.wav", 44100.0));
        std::vector<float> left(in.size());
        std::vector<float> right(in.size());
        chain.process(in.data(), left.data(), right.data(), in.size());
        if (!settings[ParamId::roomOn])
            return left;
        std::vector<float> both;  // as in a stereo file
        for (std::size_t i = 0; i < in.size(); ++i) {
            both.push_back(left[i]);
            both.push_back(right[i]);
        }
        return both;
    };
    const auto matches = [&](const std::string& arguments, const std::vector<float>& reference, int channels = 1) {
        std::filesystem::remove(dir / "out.wav");
        CHECK(render(arguments) == 0);
        const auto out = readWav(dir / "out.wav", channels);
        CHECK(out.size() == reference.size());
        double worst = 0.0;
        for (std::size_t i = 0; i < std::min(out.size(), reference.size()); ++i)
            worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - reference[i]));
        CHECK_MSG(worst < 2.5e-7, arguments + ": " + std::to_string(worst));  // 24-bit rounding
    };
    const std::string files = quote(dir / "in.wav") + " " + quote(dir / "out.wav");
    const auto plain = expected(preset.settings, false);
    const auto withIr = expected(preset.settings, true);
    CHECK(rms(plain) > 1e-3);
    CHECK(plain != withIr);
    matches(files, expected(AmpSettings{}, false));
    matches(files + " --preset " + quote(dir / "p.json"), plain);
    matches(files + " --preset " + quote(dir / "p.json") + " --ir " + quote(dir / "cab.wav"), withIr);
    matches(files + " --preset " + quote(dir / "with-ir.json"), withIr);
    matches(quote(dir / "stereo.wav") + " " + quote(dir / "out.wav") + " --preset " + quote(dir / "p.json"), plain);
    preset.irPath.clear();
    preset.settings[ParamId::roomOn] = 1.0f;
    savePreset(preset, dir / "room.json");
    matches(files + " --preset " + quote(dir / "room.json"), expected(preset.settings, false), 2);
    preset.settings[ParamId::roomOn] = 0.0f;
    preset.settings[ParamId::tremOn] = 1.0f;  // an effect, but not a stereo one
    savePreset(preset, dir / "tremolo.json");
    matches(files + " --preset " + quote(dir / "tremolo.json"), expected(preset.settings, false));
    for (const char* name : {"clean", "crunch", "lead"}) {
        const auto path = std::filesystem::path(presetDir) / (std::string(name) + ".json");
        matches(files + " --preset " + quote(path), expected(loadPreset(path).settings, false));
    }

    // Failures: a message, a non-zero exit code, and no output file.
    std::ofstream(dir / "bad.json") << "{";
    std::filesystem::remove(dir / "out.wav");
    CHECK(render("--help") == 0);
    CHECK(render("") == 2);
    CHECK(render(files + " --wat") == 2);
    CHECK(render(files + " --ir") == 2);
    CHECK(render(files + " --preset " + quote(dir / "bad.json")) == 1);
    CHECK(render(files + " --ir " + quote(dir / "bad.json")) == 1);
    CHECK(render(quote(dir / "missing.wav") + " " + quote(dir / "out.wav")) == 1);
    CHECK(!std::filesystem::exists(dir / "out.wav"));

    // It must not overwrite its own input.
    CHECK(render(quote(dir / "in.wav") + " " + quote(dir / "in.wav")) == 1);
    CHECK(readWavFrames(dir / "in.wav") == static_cast<long>(in.size()));
}

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::puts("usage: test-render path/to/ampie-render path/to/presets");
        return 2;
    }
    renderPath = argv[1];
    presetDir = argv[2];
    return test::run("");
}
