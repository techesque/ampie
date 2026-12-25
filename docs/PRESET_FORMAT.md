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
| `version` | Always `1` | the file is rejected |
| `name` | The name in the list | the file name is shown |
| `voicing` | `"clean"`, `"crunch"` or `"lead"` | `"crunch"` |
| `params` | The controls, see below | their defaults |
| `cab.enabled` | `true` or `false`: cabinet on or off | `true` |
| `cab.ir` | Path of the impulse response. An empty text means the built-in cabinet | the built-in cabinet |

A relative path in `cab.ir` starts at the folder that the preset file is in, so a preset
and its impulse response can be passed on together. ampie itself saves full paths.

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

## Checks

Files are checked strictly, so that a typing mistake is reported and not ignored. A file
is rejected, with a message, if it is not valid JSON, has an unknown key, a value of the
wrong kind or out of range, or another `version`.

`ampie-render in.wav out.wav --preset file.json` is a quick way to check one.

Mute, bypass, the devices and the buffer size are not part of a preset. ampie keeps the
last three in `session.json`, whose format may change without notice.
