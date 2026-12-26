# Preset files

A preset is a JSON file with the extension `.json`, in UTF-8 and no larger than 1 MiB.
Those in `~/.config/ampie/presets/` (or under `$XDG_CONFIG_HOME`) appear in ampie's list.

```json
{
  "format": "ampie-preset",
  "version": 1,
  "name": "My sound",
  "voicing": "crunch",
  "params": {
    "input": 0,
    "gate": -65,
    "gain": 5.5,
    "bass": 5,
    "mid": 6,
    "treble": 5.5,
    "presence": 3,
    "master": -6
  },
  "cab": { "enabled": true, "ir": "irs/my cab.wav" }
}
```

| Key | Meaning | If left out |
|---|---|---|
| `format` | Always `"ampie-preset"` | the file is rejected |
| `version` | `1`, or `2` if there are controls of effects, see [Versions](#versions) | the file is rejected |
| `name` | The name in the list | the file name is shown |
| `voicing` | `"clean"`, `"crunch"` or `"lead"` | `"crunch"` |
| `params` | The controls, see below | their defaults |
| `cab.enabled` | `true` or `false`: cabinet on or off | `true` |
| `cab.ir` | Path of the impulse response. An empty text means the built-in cabinet | the built-in cabinet |

A relative path in `cab.ir` starts at the folder that the preset file is in, so a preset
and its impulse response can be passed on together. ampie itself saves full paths.

With effects, `version` is 2, and `params` has more keys. This one adds a spring reverb and
a slow vibrato to the default sound:

```json
{
  "format": "ampie-preset",
  "version": 2,
  "name": "Seasick",
  "params": {
    "trem_on": 1,
    "trem_mode": 1,
    "trem_rate": 2.5,
    "spring_on": 1,
    "spring_mix": 4,
    "spring_decay": 3
  }
}
```

## Versions

| Version | Read by | Contains |
|---|---|---|
| 1 | every version of ampie | the controls of the amplifier only |
| 2 | versions with effects | the controls of the amplifier and of the effects |

ampie writes version 1, without the keys of the effects, as long as every one of them has
its default value. Such a preset can still be opened with a version from before there were
effects. As soon as any of them differs, even if the effect is switched off, it writes
version 2 with all keys. Older versions of ampie reject that with "unsupported version 2".

A version 1 file loads as it always did, with all effects switched off. It must not contain
keys of effects: those are rejected with a message that says that version 2 is needed.

## Controls

| Key | Unit | Lowest | Highest | Default | |
|---|---|---|---|---|---|
| `input` | dB | -20 | 20 | 0 | |
| `gate` | dB | -90 | -20 | -70 | the lowest value switches it off |
| `gain` | | 0 | 10 | 5 | |
| `bass` | | 0 | 10 | 5 | |
| `mid` | | 0 | 10 | 5 | |
| `treble` | | 0 | 10 | 5 | |
| `presence` | | 0 | 10 | 3 | |
| `master` | dB | -60 | 6 | -6 | the lowest value is silent |

The rest belong to the effects, and need version 2:

| Key | Unit | Lowest | Highest | Default | |
|---|---|---|---|---|---|
| `comp_on` | | 0 | 1 | 0 | switch of the compressor |
| `comp_threshold` | dB | -60 | 0 | -20 | |
| `comp_ratio` | :1 | 1 | 20 | 4 | |
| `comp_attack` | ms | 0.5 | 100 | 10 | |
| `comp_release` | ms | 10 | 1000 | 150 | |
| `comp_makeup` | dB | 0 | 24 | 6 | |
| `trem_on` | | 0 | 1 | 0 | switch of the tremolo or vibrato |
| `trem_mode` | | 0 | 1 | 0 | 0 is tremolo, 1 is vibrato |
| `trem_rate` | Hz | 0.5 | 12 | 5 | |
| `trem_depth` | | 0 | 10 | 5 | |
| `chorus_on` | | 0 | 1 | 0 | switch of the chorus |
| `chorus_rate` | Hz | 0.1 | 5 | 0.8 | |
| `chorus_depth` | | 0 | 10 | 5 | |
| `chorus_mix` | | 0 | 10 | 5 | 0 is only the plain sound, 10 only the effect |
| `spring_on` | | 0 | 1 | 0 | switch of the spring reverb |
| `spring_mix` | | 0 | 10 | 3 | as for the chorus |
| `spring_decay` | s | 0.5 | 5 | 2 | time for a drop of 60 dB |
| `spring_tone` | | 0 | 10 | 5 | |
| `room_on` | | 0 | 1 | 0 | switch of the room reverb |
| `room_mix` | | 0 | 10 | 3 | as for the chorus |
| `room_size` | | 0 | 10 | 5 | |
| `room_decay` | s | 0.2 | 8 | 1.5 | time for a drop of 60 dB, without damping |
| `room_damping` | | 0 | 10 | 5 | higher is darker |

**Switches** are numbers like all other controls, not `true` or `false`: 0 is off and 1 is
on. Values in between are allowed, and rounded to the nearer of the two when the file is
read. The same goes for `trem_mode`. (`cab.enabled` is older, and is `true` or `false`.)

## Checks

Files are checked strictly, so that a typing mistake is reported and not ignored. A file
is rejected, with a message, if it is not valid JSON, has an unknown key, a value of the
wrong kind or out of range, a key that its `version` does not have, or another `version`.

`ampie-render in.wav out.wav --preset file.json` is a quick way to check one.

Mute, bypass, the devices and the buffer size are not part of a preset. ampie keeps the
last three in `session.json`, whose format may change without notice.
