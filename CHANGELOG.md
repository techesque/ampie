# Changelog

Notable changes, newest first. Version numbers follow
[Semantic Versioning](https://semver.org).

## Unreleased: 0.1.0

The first version.

- Signal chain with input gain, noise gate, three-stage preamp, tone controls, power amp,
  cabinet, master volume and safety limiter, and three voicings: Clean, Crunch and Lead
- Effects, each with its own switch: a compressor before the preamp, and tremolo or
  vibrato, chorus, spring reverb and room reverb after the cabinet. The chorus and the
  reverbs are in stereo. All are off by default, and then the sound is exactly as without
  them
- Presets with effects are version 2 of the file format. Those of version 1 still load, and
  presets that use no effects are still written as version 1
- Cabinet impulse responses from WAV files, and a built-in cabinet
- Real-time audio through PipeWire's JACK library or a JACK server, with a choice of
  devices and buffer size, and reconnecting
- `ampie`, with a GTK 4 window: knobs and sliders, level meters, status bar and messages
- Presets, and restoring the last session
- `ampie-live`, for use from a terminal, and `ampie-render`, for WAV files
- `install.sh`, which records its changes in a log
