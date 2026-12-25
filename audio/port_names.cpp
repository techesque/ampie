// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/port_names.hpp"

#include <algorithm>
#include <cstddef>

namespace ampie {

namespace {

struct Port {
    std::string name;     // full JACK name
    std::string number;   // position within the device, counting from 1
    std::string channel;  // "FL", "AUX0"; empty if it would only repeat the number
};

struct Device {
    std::string name;
    std::vector<Port> ports;
};

/// "Device name:capture_FL". The device name may contain colons itself, but the
/// port part does not.
std::vector<Device> groupByDevice(const std::vector<std::string>& names)
{
    std::vector<Device> devices;
    for (const auto& name : names) {
        const auto colon = name.rfind(':');
        const std::string deviceName = name.substr(0, colon);
        std::string channel = colon == std::string::npos ? std::string() : name.substr(colon + 1);
        if (const auto underscore = channel.rfind('_'); underscore != std::string::npos)
            channel.erase(0, underscore + 1);

        auto device = std::find_if(devices.begin(), devices.end(), [&](const Device& d) { return d.name == deviceName; });
        if (device == devices.end())
            device = devices.insert(devices.end(), Device{deviceName, {}});

        std::string number = std::to_string(device->ports.size() + 1);
        if (!channel.empty() && channel.find_first_not_of("0123456789") == std::string::npos) {
            number = channel;
            channel.clear();
        }
        device->ports.push_back({name, number, channel});
    }
    return devices;
}

std::string inBrackets(const std::string& text) { return text.empty() ? std::string() : " (" + text + ")"; }

}  // namespace

std::vector<InputChannel> describeInputs(const std::vector<std::string>& ports)
{
    std::vector<InputChannel> inputs;
    for (const auto& device : groupByDevice(ports))
        for (const auto& port : device.ports)
            inputs.push_back({port.name, device.name + ", input " + port.number + inBrackets(port.channel)});
    return inputs;
}

std::vector<OutputPair> describeOutputs(const std::vector<std::string>& ports)
{
    std::vector<OutputPair> outputs;
    for (const auto& device : groupByDevice(ports)) {
        for (std::size_t i = 0; i < device.ports.size(); i += 2) {
            const Port& left = device.ports[i];
            if (i + 1 == device.ports.size()) {
                outputs.push_back(
                    {left.name, left.name, device.name + ", output " + left.number + inBrackets(left.channel)});
                continue;
            }
            const Port& right = device.ports[i + 1];
            const std::string channels =
                left.channel.empty() || right.channel.empty() ? std::string() : left.channel + "/" + right.channel;
            outputs.push_back({left.name, right.name,
                               device.name + ", outputs " + left.number + "-" + right.number + inBrackets(channels)});
        }
    }
    return outputs;
}

}  // namespace ampie
