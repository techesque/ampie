# ampie

ampie is a guitar amplifier for Linux. Plug a guitar into a USB audio interface, and
ampie turns the signal into the sound of an amplifier and speaker cabinet in real
time, played through the same interface or another sound card. It is a standalone
program written in C++20 with a GTK 4 interface, for PipeWire or a JACK server.

![The ampie window, with the amplifier's knobs, a section for each effect, level meters and the preset list](docs/screenshot.png)

*Taken with simulated audio devices, so the latency shown is not a real result.*

## Features

- **Three voicings:** Clean, Crunch and Lead, which differ in gain structure and
  filtering, not just in the amount of gain
- **A complete signal chain:** input gain, noise gate, three-stage preamp, tone
  controls, power amp with presence, cabinet, master volume and a safety limiter. The
  distortion stages run at four times the sample rate to reduce aliasing
- **Effects:** a compressor, tremolo or vibrato, a chorus, a spring reverb and a room
  reverb, each with its own switch. The chorus and the reverbs are in stereo. All are off
  until you switch them on
- **Cabinets:** a simple built-in one, or your own impulse responses (IRs) from WAV
  files, without added latency
- **Presets:** save, load and delete your own, next to three built-in ones. The last
  sound and devices are restored at the next start
- **Audio devices:** separate choice of input and output, buffer sizes from 64 to 512
  samples, and reconnecting after a device or the server went away
- **Feedback on what is going on:** level meters, reported latency, DSP load and
  dropouts, and messages that explain problems
- **Keyboard control** of every knob, slider and switch, with labels for screen readers
- **Safe by default:** it always starts muted

## Status

This is an early version, 0.1.0. The automated tests cover the signal processing, the
audio engine and the window, using simulated audio devices. Tone, latency and
long-term stability have not been systematically tested with real guitars and
interfaces yet, and it has only been run with PipeWire, not with a plain JACK server.
Reports are welcome.

### Possible future features

These are ideas, not promises. None of them has been started:

- A delay effect (not started)
- A tuner
- Recording
- Neural amp models
- Plugin versions, for use in a digital audio workstation

The signal chain is built from separate modules, so that such things can be added.

## Programs

There are three programs:

- `ampie`: the amplifier with its window
- `ampie-live`: the same amplifier, controlled from a terminal
- `ampie-render`: runs a WAV file through the amplifier, without any audio server

## Installing

```sh
./install.sh
```

This installs what is missing through your package manager (Debian, Ubuntu, Fedora
or Arch), builds ampie, and installs it for you alone, in `~/.local`. Use
`./install.sh --system` to install it for all users, in `/usr/local`, and
`./install.sh --help` for the other options.

What it did is recorded in `~/.local/share/ampie/INSTALL.LOG`, or
`/usr/local/share/ampie/INSTALL.LOG` with `--system`: the command and time, the
packages added or upgraded, and the files and folders. Each run is added at the end.

To remove it, add `--uninstall` to the options you installed it with. Your presets,
the log and the packages it added are kept.

The next two sections are for building it by hand.

## Dependencies

A C++20 compiler, Meson 1.6 or later, gtkmm 4.14 or later, a JACK library, libsndfile and
nlohmann/json. The package names below were checked by building on Ubuntu 26.04
only.

**Debian and Ubuntu** (Ubuntu 24.04 and Debian 12 are too old for gtkmm 4.14):

```sh
sudo apt install g++ meson pkg-config libgtkmm-4.0-dev libjack-jackd2-dev \
    libsndfile1-dev nlohmann-json3-dev pipewire-jack
```

**Fedora:**

```sh
sudo dnf install gcc-c++ meson gtkmm4.0-devel libsndfile-devel json-devel \
    pipewire-jack-audio-connection-kit-devel
```

**Arch:**

```sh
sudo pacman -S base-devel meson gtkmm-4.0 libsndfile nlohmann-json pipewire-jack
```

If you use a real JACK server instead of PipeWire, install its development package
in place of PipeWire's JACK package.

## Building

```sh
meson setup build
meson compile -C build
meson test -C build                # needs no audio hardware
meson test -C build --benchmark    # processing time, as a share of real time
sudo meson install -C build        # optional; adds ampie to the applications menu
```

The default build is optimised. An unoptimised one is too slow to play through.

The window test needs `gtk4-broadwayd` (in `libgtk-4-bin` on Debian and Ubuntu),
and the audio tests need `pipewire`. Without these they are left out. They use
private servers and temporary folders, and do not touch your audio session or your
presets.

## Running

With PipeWire, start it through `pw-jack`, which selects PipeWire's version of the
JACK library:

```sh
pw-jack build/ui/ampie     # without installing
pw-jack ampie              # installed
```

`pw-jack` is not needed if PipeWire's library is the only one on the system, or if
you use a real JACK server, which has to be running already. The entry in the
applications menu uses `pw-jack` if it was installed when ampie was built.

**ampie always starts muted**, and mutes itself when it reconnects. Turn your
speakers down before you unmute, because a microphone or a guitar near them can
feed back.

1. Choose the input your guitar is plugged into, and an output.
2. Set the gain on the interface itself so that the IN meter moves well but CLIP
   does not light up.
3. Click Unmute, or press Ctrl+M.

Drag a knob up or down, or scroll over it. Hold Shift for fine steps, and
double-click to reset. With the keyboard, use Tab to reach a knob, then the arrow
keys, Page Up and Page Down, Home and End, and Delete to reset. The sliders of the
compressor take the same keys.

If the window is too small to show everything, scroll down to the effects.

### Effects

Each effect has a section of its own below the amplifier. Its controls are greyed out
until you switch it on. The compressor works on the guitar itself, between the noise gate
and the preamp. The others follow the cabinet, in this order, before the master volume:

- **Compressor:** evens out the level, and so also how much the preamp distorts. Whatever
  is louder than Threshold is turned down, more so with a higher Ratio. Attack and Release
  set how fast. Make-up brings the level back up, or drives the preamp harder. The more
  gain you use, the less you hear of it, because distortion compresses as well.
- **Tremolo / vibrato:** moves the level (tremolo) or the pitch (vibrato) up and down.
  Vibrato delays the sound by up to 4 ms on average, less at fast rates or small depths.
- **Chorus:** adds a copy that drifts in pitch. Mix goes from the plain sound (0) to only
  the copy (10).
- **Spring reverb:** the reverb of the springs in a guitar amplifier, which splashes when
  you play hard. Decay is the time in seconds until it has died away.
- **Room reverb:** from a small to a large room. Damping makes the reverb darker.

The chorus and the two reverbs are in stereo. Without them, both outputs get the same
signal. An output with only one channel gets the mix of both sides.

Bypass passes the guitar through without the effects as well.

### Presets

"Save…" stores the controls and the cabinet under a name, and the list next to it
loads presets. Once you change something, the preset is shown as "(changed)", and
choosing it again brings it back as it was saved.

Clean, Crunch and Lead are built in and cannot be deleted. If you save your own
preset under one of these names it takes their place, until you delete it.

Your presets are JSON files in `~/.config/ampie/presets/` (or under
`$XDG_CONFIG_HOME`). You can copy others into this folder while ampie is running;
they are listed when you return to the window. A relative IR path in a preset
starts at the folder the preset is in, so a preset and its IR can be shared
together.

A preset that uses an effect cannot be opened with versions of ampie from before there
were effects. Presets without effects still can.

The current sound, devices, buffer size and bypass are kept in
`~/.config/ampie/session.json` and restored at the next start.

### Cabinet

"Load IR…" loads a WAV file. No IRs are included; without one, a simple built-in
cabinet is used. ampie uses only the first channel of a file, and only its first
43 ms, resamples it if necessary and evens out its level. Switch the cabinet off if
you play through a real guitar speaker.

### From a terminal

```sh
pw-jack build/tools/ampie-live --list
pw-jack build/tools/ampie-live --input 1 --output 1 --buffer 128 --preset presets/lead.json
build/tools/ampie-render guitar.wav out.wav --preset presets/crunch.json --ir cab.wav
```

In `ampie-live`, type `help` for the commands. `--help` shows the options of either
program.

## Latency

- Choose the smallest buffer that does not crackle. At 48 kHz, 64 samples last
  1.3 ms, 128 last 2.7 ms, 256 last 5.3 ms and 512 last 10.7 ms. The sound is
  delayed by at least one buffer on the way in and one on the way out.
- The buffer size is a request. The status bar shows the size actually in use,
  which can be larger if the server or another program insists on it.
- The latency shown is the one that the server reports. What you hear can be later,
  because not all devices report their own delay. To know the real figure, measure
  it with a loopback cable.
- Use the same interface for input and output if you can. Two devices run on
  separate clocks, and matching them adds some delay.
- Bluetooth headphones are too slow to play through.
- If "Xruns" keeps rising, choose a larger buffer, close other heavy programs, use
  the "performance" power profile, and connect the interface directly instead of
  through a hub.

## Troubleshooting

**"No audio server was found"**: start ampie through `pw-jack`, and check that
PipeWire is running with `systemctl --user status pipewire`. With a real JACK
server, start the server first. Then click Reconnect.

**No sound**: check that ampie is unmuted, that Master is not at "Off", and that the
IN meter moves when you play. If it does not, choose another input. If only quiet
notes are missing, turn Gate down.

**A device is "(not available)"**: it is unplugged, or has another name than last
time. Plug it in and click Reconnect, or choose another one. A device that was
unplugged while in use is not reconnected until you ask for it.

**An interface does not appear, or not all of its inputs**: some need the "Pro
Audio" profile, which you can choose in the configuration tab of `pavucontrol`.

**The buffer size does not change**: another program may be holding it, or PipeWire
may be configured with a fixed or minimum size. `pw-top` shows the size (QUANT) that
each device is using.

**Different input and output devices**: PipeWire corrects for the difference between
their clocks. A plain JACK server does not: it runs on one device, and the other
one needs a bridge, such as `zita-a2j` or `zita-j2a`, or `alsa_in` or `alsa_out`.

**LIMIT stays on**: turn down Master. The limiter keeps every sample at or below
-1 dBFS. This is a sample peak, not a true peak: between samples, the analogue
signal can be slightly higher.

**"The impulse response was not loaded"**: the message gives the reason. The file
has to be a WAV file that is not silent. If a saved one is missing, for example
because it is on a USB stick, the built-in cabinet is used, but its path is kept
until you choose something else.

**"The last settings could not be restored"**: the session file was damaged. ampie
has started with the defaults and kept the old file as `session-damaged.json`.

## Source code

- `dsp/`: the signal chain, presets and IR loading, without GTK or JACK
- `audio/`: the JACK client and its devices
- `ui/`: the window, the list of presets and the session
- `tools/`: `ampie-live` and `ampie-render`
- `presets/`: the built-in presets
- `data/`: the desktop file and icon
- `man/`: the manual pages
- `docs/`: more documentation
- `tests/`: the tests and the benchmark

## More documentation

- [Contributing](CONTRIBUTING.md): reporting problems, building, and rules for the code
- [Architecture](docs/ARCHITECTURE.md): how the parts and threads work together
- [Preset files](docs/PRESET_FORMAT.md): the format, for writing your own
- [Tested hardware](docs/HARDWARE.md): results with real interfaces
- [Changelog](CHANGELOG.md), [security](SECURITY.md) and
  [code of conduct](CODE_OF_CONDUCT.md)

Once ampie is installed, `man ampie`, `man ampie-live` and `man ampie-render` describe
the programs.

## Disclaimer of warranty

ampie is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
PURPOSE. You use it at your own risk. To the extent that the law allows, the
copyright holders and contributors are not liable for any damages arising from its
use, including loss of data and damage to equipment or hearing. Sections 15 to 17 of
the [GNU General Public License](LICENSE) contain the full terms, which apply in
place of this summary.

**Protect your hearing and your speakers.** Amplifiers can produce loud and sudden
sounds, and feedback can build up quickly. Start with the volume of your speakers or
headphones turned down, and raise it slowly. The mute at the start and the safety
limiter reduce the risk, but cannot rule it out: the limiter does not know how loud
your equipment is.

## Licence

Copyright 2026 James Rudge

ampie is free software: you can redistribute it and modify it under the terms of
the GNU General Public License, either version 3 or, at your option, any later
version. See [LICENSE](LICENSE) for the details.
