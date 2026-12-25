# Architecture

This explains how ampie is put together, and why some things are done the way they are.
The headers describe the details.

## Parts

| Folder | What it is | May use |
|---|---|---|
| `dsp/` | The signal chain, presets, IR loading | libsndfile, nlohmann/json |
| `audio/` | The JACK client, its devices, the worker thread | `dsp/`, JACK |
| `ui/` | The window, the preset list, the session | `audio/`, `dsp/`, gtkmm |
| `tools/` | `ampie-render` (only `dsp/`) and `ampie-live` | `audio/`, `dsp/` |

Each of the first three is a static library. This way the signal chain can be tested and
used without audio hardware or a display, and could be put into something else, such as
a plugin.

## The signal chain

`AmpChain` (`dsp/amp_chain.hpp`) runs these in order, in mono:

1. Input gain and DC blocker
2. `NoiseGate`
3. `Preamp`: high-pass filter, then three asymmetric soft-clipping stages with filters
   in between, at 4x oversampling
4. `ToneStack`: bass, mid, treble
5. `PowerAmp`: gentle saturation, also oversampled, and presence
6. `Cabinet`: off, built-in, or an impulse response (IR)
7. Master volume, bypass, `SafetyLimiter`, mute

Bypass replaces everything up to the master volume by the dry input, but the limiter and
mute still apply. The voicings are tables of numbers in `dsp/voicing.cpp`, not separate
code.

**Independence from the block size.** Controls are read every `kTickSamples` samples,
counted across calls and not from the start of each block. Any block size therefore gives
the same output.

**Oversampling** uses IIR half-band filters. Linear-phase filters would be more usual,
but delay the signal by tens of samples, which matters when playing live.

**Convolution** with the IR is done directly, one sample at a time. At 43 ms this is
affordable, adds no latency, and costs the same for every block; an FFT would be cheaper
on average but uneven. An AVX2 version is chosen automatically on x86-64 with GCC.

**Voicing changes** fade the amplifier out, switch, let the filters settle, and fade back
in. Other controls are smoothed. Changing the cabinet crossfades.

**Faults.** Input that is not finite is replaced by silence. If NaN or infinity still
turns up after the cabinet, that part of the block is silenced, all filters are cleared,
and the sound fades back in. This is why the code is not compiled with `-ffast-math`,
which would remove the checks.

## Threads

| Thread | Does | Must not |
|---|---|---|
| Audio (JACK's) | `LiveChain::process()` | allocate, lock, wait, do I/O, throw |
| Worker (`AudioEngine`) | Opens JACK, connects devices, prepares the chain, loads IRs, frees memory | touch GTK |
| Interface (GTK) | Draws, polls the engine, saves files | block for long |

JACK's other callbacks only set flags, because calling back into JACK from them is not
allowed. The worker looks at the flags about 20 times a second.

### How they communicate

- **Controls** go from the interface to the audio thread through `ParamBank`, a set of
  atomics.
- **Requests**, such as choosing a device, are queued by `AudioEngine` and carried out in
  order by the worker. The methods return at once.
- **Status** comes back as a snapshot, `AudioEngine::status()`, that the interface polls
  about 10 times a second. `settled` says whether it already reflects every request. No
  audio code ever calls into GTK.
- **Levels** for the meters are atomics that the audio thread raises and the interface
  resets.
- **IRs** go through `IrMailbox`. The worker prepares one and publishes a pointer; the
  audio thread picks it up, crossfades, and puts the old one on a list that the worker
  frees. The audio thread never frees memory.

The mutex in `AudioEngine` is shared by the interface and the worker only.

### Preparing for another sample rate

Preparing allocates, so it must not happen while audio is processed. `LiveChain` keeps the
two apart without a lock: the audio thread raises a flag and then checks whether the chain
is ready; the worker first marks it as not ready and then waits for the flag to drop. One
of them always sees the other. Until the chain is ready for the new rate, the output is
silent.

## The interface

`MainWindow` controls the engine directly and polls it with a timer: meters about 30 times
a second, the status every third time. It never assumes that a request has worked, but
shows what the status says.

`ui/` keeps logic that needs no display apart (`knob_model`, `meter_ballistics`,
`display_text`, `preset_library`, `session`), so that it can be tested by itself.

**Presets and the session.** `PresetLibrary` lists the files in the preset folder together
with the starter presets, which are built in as resources. The session is restored in the
constructor of `MainWindow`, before `AudioEngine::start()`, so that the engine connects to
the right devices at once. It is saved when it has changed, about every two seconds, and
on closing.

**Missing IRs.** `loadIr()` keeps the current cabinet if a file cannot be used, which is
right for a file the user has just picked. `restoreIr()` is for presets and the session:
there, the old cabinet belongs to other settings, so the built-in one is used and the path
is remembered as missing. Otherwise, starting ampie without a USB stick plugged in would
lose the path.

## Oddities, and their reasons

- **Clients of a dead server are abandoned.** PipeWire's libjack (seen in 1.6.2) crashes
  with a double free if a client that was connected is closed after the server has died.
  `AudioEngine::closeClient()` cuts such a client off and leaves it, at the cost of a
  little memory. A real JACK library is closed normally.
- **`AudioEngine::start()` always mutes**, on the calling thread and not on the worker, so
  that it cannot undo an unmute that comes after it.
- **Unplugged devices are not reconnected unasked.** A request to connect stands until it
  first succeeds, because devices can appear after the server. After that, coming back
  needs a click on Reconnect.
- **256 samples are requested at the first start** if the server uses a size that is not
  on offer, such as PipeWire's usual 1024.
- **Knobs are not based on `Gtk::Box`**, which passes the focus on, so that Tab would skip
  them, and overrides their accessible role.
- **`ChoiceBox` adds an entry when nothing is selected.** `Gtk::DropDown` would show its
  first item, which then could not be chosen.
- **The sanitizers get plain convolution code**, because the function that picks the AVX2
  version runs before they are ready.

## Tests

`tests/fake_audio.hpp` starts a private PipeWire server and simulated devices, and the
window test adds a private display server, broadway. Nothing appears on screen, and
nothing of the user's is read or changed. Any warning from GTK fails the window test.
`tests/test_allocations.cpp` replaces the C allocator to prove that processing does not
use it.

Not covered by any test: real devices, a plain JACK server, and how it sounds.

## Adding an effect

1. Write it in `dsp/` as a class with `prepare()`, `reset()` and a `process()` that is
   `noexcept` and follows the rules for the audio thread, like `NoiseGate`.
2. Give its controls an entry in `ParamId` and `kParams` (`dsp/params.hpp`), and change
   `kParamCount`. Presets then store them, and `ampie-live` accepts them.
3. Call it in `AmpChain`: `prepare()`, `tick()`, `processChunk()` and `recoverFromFault()`.
4. Add the knobs in `ui/main_window.cpp`.
5. Add tests. The existing ones for silence, extreme settings, block sizes and allocations
   then cover it as part of the chain.

Presets saved by the new version are rejected by older ones, because they contain unknown
keys. Older presets still load, with the default for the new control, so choose a default
that leaves the sound as it was.
