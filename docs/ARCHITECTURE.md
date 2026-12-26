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

`AmpChain` (`dsp/amp_chain.hpp`) runs these in order, in mono up to the chorus:

1. Input gain and DC blocker
2. `NoiseGate`
3. `Compressor`: feed-forward, with a soft knee and no look-ahead
4. `Preamp`: high-pass filter, then three asymmetric soft-clipping stages with filters
   in between, at 4x oversampling
5. `ToneStack`: bass, mid, treble
6. `PowerAmp`: gentle saturation, also oversampled, and presence
7. `Cabinet`: off, built-in, or an impulse response (IR)
8. The other effects:
   1. `TremoloVibrato`: a slow oscillator that moves the level or a short delay
   2. `Chorus`: a modulated delay, mixed with the dry signal
   3. `SpringReverb`: chains of all-pass filters in two feedback loops
   4. `RoomReverb`: a feedback delay network with eight lines
9. Master volume, bypass, `SafetyLimiter`, mute

Bypass replaces everything up to the master volume by the dry input, and so also the
effects, but the limiter and mute still apply. The voicings are tables of numbers in
`dsp/voicing.cpp`, not separate code.

**Independence from the block size.** Controls are read every `kTickSamples` samples,
counted across calls and not from the start of each block. Any block size therefore gives
the same output.

**The compressor comes before the preamp**, as a pedal would, where it reacts to how the
strings are played. After the distortion there would be little left to compress. It follows
the noise gate, because in front of it the make-up gain would lift hum over the threshold.

**Effects that are off** leave the signal alone, bit for bit, and cost next to nothing.
Switching fades between the two (`EffectSwitch` in `dsp/effect_parts.hpp`). Once an effect
has faded out it clears its state, so a reverb tail is cut short and does not come back
later. Long delay lines are cleared by forgetting how much was written (`DelayLine`),
because overwriting them would hold up the audio thread.

**The spring reverb** follows published descriptions of how springs carry sound, which are
named in `dsp/spring_reverb.hpp`. The all-pass filters delay high notes more than low ones,
which turns every echo into a chirp. The drive in front of them saturates softly, and
pushes the start of a note harder than the rest.

**Stability of the reverbs.** The all-pass filters and the mixing matrix keep the energy,
interpolation inside the loops is linear, which can only lower it, and the feedback gain
is calculated from the decay time and is always below 1.

**Stereo.** The guitar is mono, and so is everything up to the tremolo. The chorus and the
reverbs keep the sides of what they are given, and add a different copy or reverb to each,
made from the average of both. As long as these three are off, left and right are the same,
bit for bit. The limiter turns both sides down together, so that a loud sound does not move
to one side.

An output device with one channel gets the average of the sides, which the chain makes when
`ParamBank::setMonoOutput()` says so. `AudioEngine` sets that when it connects the outputs.
Like bypass and mute it is not a setting, so it is not saved. `ampie-render` writes a stereo
file if one of the three is on.

**Oversampling** uses IIR half-band filters. Linear-phase filters would be more usual,
but delay the signal by tens of samples, which matters when playing live. The effects are
not oversampled: only the drive of the spring reverb is non-linear in a way that adds
harmonics, and it sits between low-pass filters at about 4 kHz, so that what folds back is
about 100 dB below the signal. The test `spring_reverb_aliasing` measures it.

**Convolution** with the IR is done directly, one sample at a time. At 43 ms this is
affordable, adds no latency, and costs the same for every block; an FFT would be cheaper
on average but uneven. An AVX2 version is chosen automatically on x86-64 with GCC.

**Voicing changes** fade the amplifier out, switch, let the filters settle, and fade back
in. Other controls are smoothed. Changing the cabinet crossfades.

**Faults.** Input that is not finite is replaced by silence. If NaN or infinity still turns
up after the cabinet or after the effects, that part of the block is silenced, all filters
and effects are cleared, and the sound fades back in. Each effect also limits its input to
60 dB above full scale, so that nothing finite can overflow in it. This is why the code is
not compiled with `-ffast-math`, which would remove the checks.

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

`ui/` keeps logic that needs no display apart (`knob_model`, `slider_model`,
`meter_ballistics`, `display_text`, `preset_library`, `session`), so that it can be tested
by itself.

Each effect is an `EffectSection`, built from an entry in `effectSpecs()` that says which of
its controls are knobs and which are sliders. Everything fits into the window at its usual
size. If it is smaller, the amplifier and the effects scroll together.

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

The effects are tested one by one in `tests/test_effects.cpp`: silence, extreme settings at
every kind of sample rate, block sizes, clicks when switching or turning controls, and
whether each does what its controls say, such as the rate of the tremolo or the decay time
of the reverbs. `tests/test_chain.cpp` tests them as part of the amplifier.
`effects_off_change_nothing` compares the chain with one put together without effects.

Not covered by any test: real devices, a plain JACK server, and how it sounds. That applies
to the effects in particular: that a chorus is at the right rate does not mean that it
sounds good.

## Adding an effect

1. Write it in `dsp/` as a class with `prepare()`, `reset()` and a `process()` that is
   `noexcept` and follows the rules for the audio thread, like `Chorus`. Use `EffectSwitch`
   to switch it, and return at once while it is idle, so that it does not change the sound
   when it is off.
2. Give its controls an entry in `ParamId` and `kParams` (`dsp/params.hpp`), and change
   `kParamCount`. Its switch is a control too, of the kind `onOff`, and off by default.
   Presets then store them, and `ampie-live` accepts them.
3. Call it in `AmpChain`: `prepare()`, `setEffectControls()` (which `tick()` calls),
   `processChunk()` and `recoverFromFault()`.
4. Raise the version of the preset files in `dsp/preset.cpp`, as described below.
5. Add an entry to `effectSpecs()` in `ui/main_window.cpp`, and check that everything still
   fits into the window.
6. Add tests: to `forEachEffect()` in `tests/test_effects.cpp`, which covers what all effects
   have in common, and for what only this one does. Add its switch to `kSwitches` in
   `tests/test_chain.cpp`.
7. Update the lists of controls in `docs/PRESET_FORMAT.md` and `man/ampie-live.1`.

Older versions of ampie reject presets with keys that they do not know. `presetToJson()`
therefore writes the lowest version that can hold the preset: 1 if every effect is at its
defaults, otherwise 2. New controls need version 3, written only if one of them is used.
Older presets still load, with the default for the new control, so choose a default that
leaves the sound as it was.
