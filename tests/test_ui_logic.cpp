// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The parts of the interface that need no display.
#include "tests/check.hpp"
#include "ui/display_text.hpp"
#include "ui/knob_model.hpp"
#include "ui/meter_ballistics.hpp"
#include "ui/slider_model.hpp"

#include <cmath>
#include <limits>

using namespace ampie;
using namespace test;

namespace {
bool near(double a, double b) { return std::fabs(a - b) < 1e-4; }
}  // namespace

TEST_CASE(knob_steps)
{
    KnobModel gain(paramInfo(ParamId::gain));
    CHECK(near(gain.value(), 5.0) && near(gain.position(), 0.5));
    gain.step(1.0, false);
    CHECK(near(gain.value(), 5.5));
    gain.step(-2.0, true);
    CHECK(near(gain.value(), 5.3));
    gain.page(1.0);
    CHECK(near(gain.value(), 7.8));
    gain.page(9.0);
    CHECK(gain.value() == 10.0f && gain.position() == 1.0);
    gain.reset();
    CHECK(gain.value() == 5.0f);

    KnobModel master(paramInfo(ParamId::master));
    master.step(1.0, false);
    CHECK(near(master.value(), -5.0));
    master.set(-1000.0);
    CHECK(master.value() == -60.0f && master.position() == 0.0);
    master.set(std::numeric_limits<double>::quiet_NaN());
    CHECK(master.value() == -60.0f);

    // Never "-0.0"
    KnobModel input(paramInfo(ParamId::input));
    input.set(-0.04);
    CHECK(input.value() == 0.0f && !std::signbit(input.value()));
}

TEST_CASE(knob_dragging)
{
    KnobModel gain(paramInfo(ParamId::gain));
    gain.set(0.0);
    gain.drag(200.0, false);
    CHECK(gain.value() == 10.0f);
    gain.drag(-100.0, true);
    CHECK(near(gain.value(), 9.5));

    // Movements below the resolution add up.
    gain.set(5.0);
    for (int i = 0; i < 100; ++i)
        gain.drag(1.0, true);
    CHECK(near(gain.value(), 5.5));
    for (int i = 0; i < 16; ++i)
        gain.step(0.125, false);
    CHECK(near(gain.value(), 6.5));
}

TEST_CASE(slider_positions)
{
    // A threshold in dB is spread evenly.
    SliderModel threshold(paramInfo(ParamId::compThreshold));
    CHECK(near(threshold.value(), -25.0) && near(threshold.position(), 35.0 / 60.0));
    threshold.setPosition(0.5);
    CHECK(near(threshold.value(), -30.0) && near(threshold.position(), 0.5));
    threshold.step(1.0, false);
    CHECK(near(threshold.value(), -29.0));
    threshold.step(-1.0, true);
    CHECK(near(threshold.value(), -29.1));
    threshold.page(1.0);
    CHECK(near(threshold.value(), -24.1));

    // Times by their ratio: halfway between 10 and 1000 ms is 100 ms.
    SliderModel release(paramInfo(ParamId::compRelease));
    release.setPosition(0.5);
    CHECK(near(release.value(), 100.0) && near(release.position(), 0.5));
    release.setPosition(0.0);
    CHECK(release.value() == 10.0f && release.position() == 0.0);
    release.setPosition(1.0);
    CHECK(release.value() == 1000.0f && near(release.position(), 1.0));
    release.set(100.0);
    release.step(20.0, false);
    CHECK(near(release.value(), 1000.0));
    for (int i = 0; i < 200; ++i)
        release.step(-1.0, true);
    CHECK(release.value() == 10.0f);

    // There and back leaves every value where it was.
    for (const ParamId id : {ParamId::compThreshold, ParamId::compAttack, ParamId::compRelease}) {
        SliderModel model(paramInfo(id));
        for (int i = 0; i <= 100; ++i) {
            model.setPosition(i / 100.0);
            const float value = model.value();
            SliderModel other(paramInfo(id));
            other.set(value);
            other.setPosition(other.position());
            CHECK(other.value() == value);
        }
        model.reset();
        CHECK(model.value() == paramInfo(id).def);
        model.setPosition(7.0);
        CHECK(model.value() == paramInfo(id).max);
        model.setPosition(std::numeric_limits<double>::quiet_NaN());
        CHECK(model.value() == paramInfo(id).max);
    }
}

TEST_CASE(meter_movement)
{
    MeterBallistics meter(0.999f);
    CHECK(meter.levelDb() == MeterBallistics::kFloorDb && !meter.warning());

    meter.update(0.5f, 0.033);
    CHECK(std::fabs(meter.levelDb() + 6.02) < 0.01);  // up at once
    meter.update(0.0f, 0.5);
    CHECK(meter.levelDb() < -15.0 && meter.levelDb() > -25.0);  // down slowly
    CHECK(std::fabs(meter.maximumDb() + 6.02) < 0.01);          // still marked
    for (int i = 0; i < 100; ++i)
        meter.update(0.0f, 0.1);
    CHECK(meter.levelDb() == MeterBallistics::kFloorDb && meter.maximumDb() == MeterBallistics::kFloorDb);
    CHECK(!meter.warning());

    meter.update(1.0f, 0.033);
    CHECK(meter.warning() && meter.levelDb() == 0.0);
    meter.update(0.1f, 1.0);
    CHECK(meter.warning());  // long enough to be noticed
    meter.update(0.1f, 1.5);
    CHECK(!meter.warning());

    // Whatever the input device sends, the display stays within its scale.
    meter.update(std::numeric_limits<float>::infinity(), 0.033);
    CHECK(meter.levelDb() == 0.0 && meter.warning());
    meter.update(1e-30f, 1000.0);
    CHECK(meter.levelDb() == MeterBallistics::kFloorDb);
}

TEST_CASE(display_texts)
{
    CHECK(valueText(paramInfo(ParamId::gain), 5.0f) == "5.0");
    CHECK(valueText(paramInfo(ParamId::gain), 0.0f) == "0.0");
    CHECK(valueText(paramInfo(ParamId::input), 3.0f) == "+3.0 dB");
    CHECK(valueText(paramInfo(ParamId::input), 0.0f) == "0.0 dB");
    CHECK(valueText(paramInfo(ParamId::input), -20.0f) == "-20.0 dB");
    CHECK(valueText(paramInfo(ParamId::master), -60.0f) == "Off");
    CHECK(valueText(paramInfo(ParamId::gate), -90.0f) == "Off");
    CHECK(valueText(paramInfo(ParamId::compThreshold), -60.0f) == "-60.0 dB");
    CHECK(valueText(paramInfo(ParamId::compMakeup), 6.0f) == "+6.0 dB");
    CHECK(valueText(paramInfo(ParamId::compRatio), 4.0f) == "4.0:1");
    CHECK(valueText(paramInfo(ParamId::compRelease), 150.0f) == "150.0 ms");
    CHECK(valueText(paramInfo(ParamId::tremRate), 5.0f) == "5.0 Hz");
    CHECK(valueText(paramInfo(ParamId::roomDecay), 1.5f) == "1.5 s");

    EngineStatus status;
    CHECK(statusTexts(status).sampleRate == "Connecting…");
    status.serverError = "No audio server was found.";
    CHECK(statusTexts(status).sampleRate == "Not connected" && statusTexts(status).buffer.empty());
    CHECK(audioProblem(status) == status.serverError);

    status = {};
    status.running = true;
    status.sampleRate = 48000;
    status.bufferSize = 256;
    status.latencyMs = 12.34;
    status.dspLoad = 7.6f;
    status.xruns = 3;
    status.routeError = "The input is not available.";
    CHECK(audioProblem(status) == status.routeError);
    CHECK(statusTexts(status).sampleRate == "48000 Hz");
    CHECK(statusTexts(status).buffer == "Buffer 256");
    CHECK(statusTexts(status).latency == "Reported latency 12.3 ms");
    CHECK(statusTexts(status).load == "DSP load 8%");
    CHECK(statusTexts(status).xruns == "Xruns 3");
    status.requestedBufferSize = 64;
    CHECK(statusTexts(status).buffer == "Buffer 256 (64 requested)");

    CHECK(cabinetText(status) == "Built-in cabinet");
    status.irPath = "/home/someone/IRs/my cab.wav";
    CHECK(cabinetText(status) == "my cab.wav");
    CHECK(status.chosenIr() == status.irPath && irProblem(status).empty());
    status.irError = "cannot read it";
    CHECK(irProblem(status) == "The impulse response was not loaded: cannot read it.");
    status.irPath.clear();
    status.missingIr = "/media/stick/other cab.wav";
    status.irError = "Unknown format.";
    CHECK(cabinetText(status) == "other cab.wav (not loaded)" && status.chosenIr() == status.missingIr);
    CHECK(irProblem(status) ==
          "The impulse response was not loaded: Unknown format. The built-in cabinet is used instead.");
}

TEST_CASE(preset_choices)
{
    CHECK(tremoloChoices(false) == (Choices{{"Tremolo", "Vibrato"}, 0}));
    CHECK(tremoloChoices(true) == (Choices{{"Tremolo", "Vibrato"}, 1}));

    const std::vector<std::string> names{"Clean", "Lead"};
    CHECK(presetChoices(names, "", false) == (Choices{names, {}}));
    CHECK(presetChoices(names, "Lead", false) == (Choices{names, 1}));
    CHECK(presetChoices(names, "Lead", true) == (Choices{names, {}, "Lead (changed)"}));
    CHECK(presetChoices(names, "Deleted", true) == (Choices{names, {}}));
}

TEST_CASE(device_choices)
{
    EngineStatus status;
    CHECK(inputChoices(status) == Choices{} && outputChoices(status) == Choices{});

    status.inputs = {{"A:1", "A, input 1"}, {"B:1", "B, input 1"}};
    status.outputs = {{"A:l", "A:r", "A, outputs 1-2"}, {"C:m", "C:m", "C, output 1"}};
    CHECK(!inputChoices(status).selected);
    status.input = "B:1";
    status.outputLeft = status.outputRight = "C:m";
    CHECK(inputChoices(status) == (Choices{{"A, input 1", "B, input 1"}, 1}));
    CHECK(outputChoices(status) == (Choices{{"A, outputs 1-2", "C, output 1"}, 1}));

    // An unplugged device stays visible as the current choice.
    status.input = "D:1";
    status.outputs.clear();
    CHECK(inputChoices(status) == (Choices{{"A, input 1", "B, input 1", "D:1 (not available)"}, 2}));
    CHECK(outputChoices(status) == (Choices{{"C:m (not available)"}, 0}));

    status.bufferSize = 1024;
    CHECK(!bufferChoices(status).selected && bufferChoices(status).labels.size() == kBufferSizes.size());
    status.bufferSize = 128;
    CHECK(bufferChoices(status).selected == 1);
    status.requestedBufferSize = 512;  // what was asked for, not what came of it
    CHECK(bufferChoices(status).selected == 3);
}
