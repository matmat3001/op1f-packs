# Quantizer

Scale-locking note repeater, 5-style groove swing, gate length, chord strum, and arpeggiator for the OP-1 Field synth and drum engines.

![Quantizer with Funk 67% swing and C Major scale](images/quantizer_02_swing_funk_67.png)

## Controls

| Control | Action | Parameter | Range / Notes |
| --- | --- | --- | --- |
| `blue` | Turn | Repeat Rate | `OFF`, `1/2`, `1/2T`, `1/4`, `1/4T`, `1/8`, `1/8T`, `1/16`, `1/16T`, `1/32`, `1/32T` |
| `blue` | Click | Toggle Repeat | `ON` / `OFF` |
| `ochre` | Turn | Swing or Gate | Swing `0%`–`100%` (11 sweet spots) or Gate `10%`–`100%` |
| `ochre` | Click | Switch Sub-Mode | Toggles `ochre` between **SWING** and **GATE** |
| `shift` + `ochre` | Click | Swing Style | Cycles `FUNK`, `JAZZ`, `SAMBA`, `CUMBIA`, `BROKEN` |
| `grey` | Turn | Key & Scale | `OFF` or `A`–`G#` Major / Minor (24 scales) |
| `grey` | Click | Toggle Scale | `ON` / `OFF` |
| `orange` | Turn | Strum or Arp | Strum `OFF`, `1P`–`24P` or Arp `OFF`, `UP`, `DOWN`, `UP+1` |
| `orange` | Click | Switch Sub-Mode | Toggles `orange` between **STRUM** and **ARP** |
| `help` | Press | Controls Overlay | Opens/closes on-screen help & `VEL ACCENTS` toggle |

## Swing Styles & Groove Accents

Hold `shift` and click `ochre` to cycle through the five groove templates:

- **FUNK**: classic 16th-note push on odd steps.
- **JAZZ**: triplet-feel swing on off-beat subdivisions.
- **SAMBA**: 4-step alternating forward/backward push-pull groove.
- **CUMBIA**: syncopated 4-step Latin micro-timing curve.
- **BROKEN**: staggered broken-beat timing offset.

![Quantizer with Samba 75% swing and C Minor scale](images/quantizer_04_swing_samba_75.png)

## Strum, Arp & Scale Keyboard

The isometric 1-octave keyboard at the bottom highlights the active scale notes in cream/silver and currently sounding notes in bright white (or red when **ARP** is active). When **STRUM** is active, the key spacing expands visually to reflect the strum stagger (`1P`–`24P` pulses).

![Quantizer with 8P chord strum active](images/quantizer_07_strum_8p.png)

## Help Overlay & System Settings

Press `help` to open the controls overlay. While open, click or turn `grey` to toggle **VEL ACCENTS** between `COUPLED` (velocity accents scale with swing depth) and `DECOUPLED` (velocity accents always active). This setting stays in sync with `shift` + `com` -> `T1` -> **PACKS**.

![Quantizer help overlay](images/quantizer_10_help.png)
