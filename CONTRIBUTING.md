# Contributing to ampie

Bug reports, test results with real hardware, and code are all welcome. For a larger
change, please open an issue first, so that we can agree on the approach.

## Reporting a problem

Use the bug report form, and include as much as you can of:

- Your distribution, and the version of PipeWire (`pipewire --version`) or JACK
- Your audio interface, and the output device if it is another one
- The whole status bar: sample rate, buffer size, reported latency, DSP load, xruns
- What you did, what happened, and what you expected
- A preset that shows the problem, if it is about the sound

If the problem can be heard, check whether `ampie-render` produces it as well, with a
recording of the guitar on its own. If it does, the cause is in the signal processing;
if not, it is in the live audio. Do not post a recording or an impulse response that you
are not allowed to share.

If you played through ampie without problems, that is useful too: see
[tested hardware](docs/HARDWARE.md).

## Building and testing

The [README](README.md#dependencies) lists the dependencies.

```sh
meson setup build
meson compile -C build
meson test -C build
meson test -C build --benchmark
```

The tests need no audio hardware and do not touch your audio session or presets. Run one
of them with `meson test -C build window -v`; `meson test -C build --list` shows the names.

For changes to memory handling or threads, also run the tests with sanitizers:

```sh
meson setup build-asan -Db_sanitize=address,undefined -Dbuildtype=debugoptimized
meson compile -C build-asan
ASAN_OPTIONS=detect_leaks=0 meson test -C build-asan
```

Leak detection is off here because PipeWire, D-Bus and fontconfig keep some memory until
the program ends, which would fail the window and engine tests.

## Rules for the code

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains how the parts fit together.

**The audio thread.** Everything reached from `LiveChain::process()` or
`AmpChain::process()` must finish in time, every time. There it is forbidden to:

- allocate or free memory, which includes growing a `std::vector` or `std::string`
- lock a mutex, or wait for another thread
- read or write files, print or log
- throw exceptions
- call GTK or JACK's non-real-time functions

Pass values in through atomics (`ParamBank`), and smooth anything that would click. The
`no_allocations` test catches allocations, but nothing catches the rest, so please check
for them yourself.

**The parts.** `dsp/` must not depend on GTK or JACK, and `audio/` must not depend on
GTK. A new runtime dependency needs a good reason.

**Safety.** The program always starts muted, mutes when it reconnects, and never sends
more than -1 dBFS. Changes must keep it that way.

**Tests.** Add one for a new feature or a fixed bug. Look at the existing files in
`tests/`; they use a small helper, `tests/check.hpp`, and no test framework.

**Style.** Follow the code around yours: C++20, four spaces, lines up to about 120
characters, and comments that explain why. New source files start with the same two SPDX
lines as the others. The code must compile without warnings.

**Messages** shown to the user say what happened and what to do about it, in plain words.

## Sending a change

Keep each pull request to one subject, describe why the change is needed, and say how you
tested it. If it affects the sound, say how, and whether you listened to it.

## Licence

ampie is released under the GNU General Public License, version 3 or later. By
contributing you agree that your contribution is released under the same terms, and you
confirm that you have the right to do so. Do not add impulse responses, samples or code
whose licence does not allow it.
