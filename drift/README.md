# Drift

16-row, 32-step micro-timing sequencer with per-row swing styles, forward/backward timing drift, row muting, and an 8-slot preset bank.

![Drift sequencer running at 16 steps](images/drift_02_play_running.png)

## Controls

| Control | Action | Parameter | Range / Notes |
| --- | --- | --- | --- |
| `blue` | Turn | Cursor Step | Moves cursor horizontally across steps (`1`–`32`) |
| `shift` + `blue` | Turn | Cursor Row | Moves cursor vertically across rows (`1`–`16`, `F3`–`G#4`) |
| `blue` | Click | Toggle Note | Adds or removes a step at the cursor |
| `ochre` | Turn | Row Swing | `0%`–`100%` (11 sweet spots) for the selected row |
| `ochre` | Click | Reset Row Swing | Resets selected row swing to `0%` |
| `shift` + `ochre` | Turn | Global Swing | Adjusts swing across all 16 rows simultaneously |
| `shift` + `ochre` | Click | Swing Style | Cycles `FUNK`, `JAZZ`, `SAMBA`, `CUMBIA`, `BROKEN` |
| `grey` | Turn | Row Drift | `-12` to `+12` pulses micro-timing offset for selected row |
| `grey` | Click | Reset Row Drift | Resets selected row drift to `0` |
| `shift` + `grey` | Turn | Global Drift | Adjusts timing drift across all 16 rows |
| `shift` + `grey` | Click | Reset All Drift | Resets drift to `0` on all 16 rows |
| `orange` | Turn | Pattern Length | `1`, `2`, `3`, `4`, `5`, `6`, `7`, `8`, `12`, `16`, `32` steps |
| `orange` | Click | Play Hold | Starts or stops sequencer playback |
| `shift` + `orange` | Click | Mute Row | Mutes or unmutes the selected row |
| `shift` + `orange` | Turn | Extend & Duplicate | Doubles/extends pattern while copying existing notes |

## Global Edits & Paged 32-Step Grid

Patterns longer than 16 steps automatically page between `1/2` and `2/2` in the header bar. Holding `shift` while turning `ochre` or `grey` displays full-height global brackets on the right-hand Swing and Drift columns.

![Drift global Shift edit brackets](images/drift_05_global_shift.png)

## Live Recording & Preset Bank

Hold `shift` and press any keyboard key to record notes at the cursor (or quantized to the nearest step while playing). Press `shift` + `help` to open the 8-slot **PRESETS** bank:

- `blue` or `ochre`: select slot `1`–`8`
- `blue` click: **LOAD** preset
- `orange` click: **SAVE** current pattern to slot
- `grey` click: **EXIT** preset bank

![Drift preset bank overlay](images/drift_08_preset_bank.png)

## Help Overlay & System Settings

Press `help` to open the controls overlay. While open:

- Click or turn `ochre` to switch **SWING STYLE** between `PER-ROW` and `GLOBAL`.
- Click or turn `grey` to switch **VEL ACCENTS** between `COUPLED` and `DECOUPLED`.

Both options stay in sync with `shift` + `com` -> `T1` -> **PACKS**.

![Drift help overlay](images/drift_10_help.png)
