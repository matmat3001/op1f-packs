# Pitch Shifter

Real-time pitch and formant shifter for the OP-1 Field with independent or linked formant control, fine cents tuning, stereo detune, and Modern / Vintage engine modes.

![Pitch Shifter fine pitch in Modern mode](images/pitchshifter_03_fine_pitch.png)

## Controls

| Control | Action | Parameter | Range / Notes |
| --- | --- | --- | --- |
| `blue` | Turn | Pitch | `-12` to `+12` semitones |
| `blue` | Click | Reset Pitch | Resets Pitch to `0` |
| `shift` + `blue` | Turn | Fine Pitch | `-100` to `+100` cents in `5 ct` steps |
| `shift` + `blue` | Click | Reset Fine Pitch | Resets Fine Pitch to `0` cents |
| `ochre` | Turn | Formant | `-12` to `+12` semitones (auto-unlinks when turned independently) |
| `ochre` | Click | Reset Formant | Resets Formant to `0` and re-enables **LINK** |
| `shift` + `ochre` | Turn / Click | Formant Link | Enables or disables Pitch-Formant linking |
| `grey` | Turn | Detune | `0` to `50` cents stereo detune spread |
| `grey` | Click | Reset Detune | Resets Detune to `0` |
| `orange` | Turn | Mix | `0%` to `100%` dry/wet balance |
| `orange` | Click | Engine Mode | Toggles between **MODERN** and **VINTAGE** |
| `help` | Press | Controls Overlay | Opens/closes on-screen help |

## Modern & Vintage Modes

Click `orange` to switch between **MODERN** (clean phase-locked pitch & formant shifting) and **VINTAGE** (grittier classic hardware-style shifting with red/plum UI accents).

![Pitch Shifter in Vintage mode](images/pitchshifter_06_vintage_mode.png)

## Detune & XY Pad

Turning `grey` adds stereo detune spread around the shifted signal, visualized as dual ticks flanking the XY node.

![Pitch Shifter with +12 semitones and 50 ct detune](images/pitchshifter_08_extreme_spread.png)

## Help Overlay

![Pitch Shifter help overlay](images/pitchshifter_10_help.png)
