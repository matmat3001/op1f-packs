# Otherside

Mid/Side and stereo field utility for the OP-1 Field with solo monitoring (`STEREO`, `LEFT`, `RIGHT`, `MID`, `SIDES`), L/R channel swap, mono bass maker, and stereo width up to `400%`.

![Otherside Stereo 250% spread](images/otherside_02_stereo_wide.png)

## Controls

| Control | Action | Parameter | Range / Notes |
| --- | --- | --- | --- |
| `blue` | Turn | Solo Mode | `STEREO`, `LEFT`, `RIGHT`, `MID`, `SIDES` |
| `blue` | Click | Cycle Mode | Advances to the next monitoring mode |
| `ochre` | Turn / Click | Channel Swap | Toggles `L<->R` and `R<->L` |
| `grey` | Turn | Mono Maker | `<0 HZ` to `<500 HZ` in `10 HZ` steps (sums lows to mono) |
| `grey` | Click | Reset Mono | Resets Mono Maker to `<0 HZ` (`OFF`) |
| `orange` | Turn | Stereo Spread | `0%` to `400%` in `10%` steps (`0%` = mono, `100%` = unity) |
| `orange` | Click | Reset Spread | Resets Spread to `100%` |
| `help` | Press | Controls Overlay | Opens/closes on-screen help |

## Monitoring & Mono Bass Maker

- **Solo Modes**: Isolate `LEFT`, `RIGHT`, `MID` (center), or `SIDES` (difference) to inspect your mix. The 3D Moon sphere dims inactive hemispheres and wave arcs to reflect what you're hearing.
- **Mono Maker**: Raising `grey` brings up a horizontal cutoff bar across the Moon, summing all frequencies below the chosen Hz threshold to mono while keeping highs wide.

![Otherside Mid mode with 320 Hz Mono Maker](images/otherside_05_mid_high_mono.png)

## Help Overlay

![Otherside help overlay](images/otherside_10_help.png)
