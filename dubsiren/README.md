# Dub Siren

Ring The Alarm-inspired dub siren synth engine with 6 presets, BPM-synced LFO modulation, tape dub delay, and spring reverb.

![Dub Siren active PULL IT UP preset](images/dubsiren_active.png)

## Controls

| Control | Action | Parameter | Range / Notes |
| --- | --- | --- | --- |
| `blue` | Turn / Click | Preset | Cycles through the 6 built-in siren presets |
| `ochre` | Turn | LFO Rate | BPM-synced `1/1` to `1/32` (`1/1`, `1/2`, `1/4.`, `1/4`, `1/8.`, `1/8`, `1/8T`, `1/16`, `1/16T`, `1/32`) |
| `ochre` | Click | Reset Rate | Resets LFO rate to `1/8.` |
| `shift` + `ochre` | Turn | LFO Depth | `0`–`100` modulation depth |
| `shift` + `ochre` | Click | Reset Depth | Resets LFO depth to `62` |
| `grey` | Turn | Delay Time | BPM-synced `1/16`, `1/8T`, `1/16.`, `1/8`, `1/4T`, `1/8.`, `1/4`, `1/2` |
| `grey` | Click | Reset Time | Resets delay time to `1/8.` |
| `orange` | Turn | Delay + Spring + FB | `0%`–`100%` chained dub delay level, spring reverb, and feedback |
| `orange` | Click | Reset Delay | Resets chained delay mix to `50%` |
| `keys` | Press | Trigger Siren | Triggers the siren oscillator and dub delay tail |
| `help` | Press | Controls Overlay | Opens/closes on-screen help |

## Presets

| Preset | Character | Default Rate | Delay Time | Delay Mix |
| --- | --- | --- | --- | --- |
| **PULL IT UP** | Classic dancehall triangle siren burst | `1/8` | `1/8.` | `60%` |
| **RISER** | 2-beat upward ramp with 1/16 tremolo & stereo spread | `1/2` | `1/4` | `60%` |
| **DOWNER** | 2-beat downward drop with 1/16 tremolo & stereo spread | `1/2` | `1/4` | `60%` |
| **SWARM** | Sine tape dub swarm with 100% feedback | `1/8` | `1/4T` | `75%` |
| **LASER** | Fast downward saw zap | `1/8` | `1/8` | `55%` |
| **AIR KING** | 2-bar air-raid spin-up with deep spring wash | `1/2` | `1/16` | `100%` |

![Dub Siren AIR KING preset](images/dubsiren_air_king.png)

## Visuals & Help Overlay

The centered 3D 4-horn air raid siren rotates continuously while audio-reactive ochre (**OSC**) and red (**DELAY**) thunderbolts radiate outward while the siren and its delay tail ring out.

![Dub Siren help overlay](images/dubsiren_help.png)
