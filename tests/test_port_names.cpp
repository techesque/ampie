// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/port_names.hpp"
#include "tests/check.hpp"

using namespace ampie;

TEST_CASE(port_names)
{
    CHECK(describeInputs({}).empty());
    CHECK(describeOutputs({}).empty());

    // PipeWire style: descriptive device names, possibly with colons, and ports
    // that need not be listed device by device.
    const auto inputs = describeInputs({"Scarlett: 2i2:capture_FL", "Webcam:capture_MONO", "Scarlett: 2i2:capture_FR"});
    const std::vector<InputChannel> expectedInputs{
        {"Scarlett: 2i2:capture_FL", "Scarlett: 2i2, input 1 (FL)"},
        {"Scarlett: 2i2:capture_FR", "Scarlett: 2i2, input 2 (FR)"},
        {"Webcam:capture_MONO", "Webcam, input 1 (MONO)"},
    };
    CHECK(inputs == expectedInputs);

    // Plain JACK style, a mono device, and an odd number of channels.
    const auto outputs = describeOutputs({"system:playback_1", "system:playback_2", "system:playback_3",
                                          "Speaker:playback_MONO", "HDMI:playback_FL", "HDMI:playback_FR"});
    const std::vector<OutputPair> expectedOutputs{
        {"system:playback_1", "system:playback_2", "system, outputs 1-2"},
        {"system:playback_3", "system:playback_3", "system, output 3"},
        {"Speaker:playback_MONO", "Speaker:playback_MONO", "Speaker, output 1 (MONO)"},
        {"HDMI:playback_FL", "HDMI:playback_FR", "HDMI, outputs 1-2 (FL/FR)"},
    };
    CHECK(outputs == expectedOutputs);

    // Odd names must not break anything.
    CHECK(describeInputs({"nocolon"}).size() == 1);
    CHECK(describeInputs({"device:"}).at(0).label == "device, input 1");
}
