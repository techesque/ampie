# Changelog

Notable changes, newest first. Version numbers follow
[Semantic Versioning](https://semver.org).

## Unreleased: 0.1.0

The first version.

- Signal chain with input gain, noise gate, three-stage preamp, tone controls, power amp,
  cabinet, master volume and safety limiter, and three voicings: Clean, Crunch and Lead
- Cabinet impulse responses from WAV files, and a built-in cabinet
- Real-time audio through PipeWire's JACK library or a JACK server, with a choice of
  devices and buffer size, and reconnecting
- `ampie`, with a GTK 4 window: knobs, level meters, status bar and messages
- Presets, and restoring the last session
- `ampie-live`, for use from a terminal, and `ampie-render`, for WAV files
- `install.sh`, which records its changes in a log
