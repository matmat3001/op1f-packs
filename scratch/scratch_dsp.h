#pragma once

// Fixed-point DSP for SCRATCH (BPM-locked Turntable Scratch Synth Engine)
// Zero floating-point and zero integer division (NO_LIBCALLS safe on Blackfin bf707).

#include <stdint.h>
#include "scratch_samples.h"

namespace scratch_dsp {

static inline uint32_t mul_u32_shr(uint32_t a, uint32_t b, int sh) {
    uint32_t a0 = a & 0xFFFFu;
    uint32_t a1 = a >> 16;
    uint32_t b0 = b & 0xFFFFu;
    uint32_t b1 = b >> 16;
    uint32_t p00 = a0 * b0;
    uint32_t p01 = a0 * b1;
    uint32_t p10 = a1 * b0;
    uint32_t p11 = a1 * b1;
    uint32_t mid = (p00 >> 16) + (p01 & 0xFFFFu) + (p10 & 0xFFFFu);
    uint32_t lo = (p00 & 0xFFFFu) | ((mid & 0xFFFFu) << 16);
    uint32_t hi = p11 + (p01 >> 16) + (p10 >> 16) + (mid >> 16);
    if (sh == 0) return lo;
    if (sh == 32) return hi;
    return (lo >> sh) | (hi << (32 - sh));
}

static inline int32_t clamp16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return v;
}

static inline int32_t soft_sat_q15(int32_t x) {
    if (x > 48000) x = 48000;
    if (x < -48000) x = -48000;
    int32_t xs = x >> 2;
    int32_t x2 = (xs * xs) >> 11;
    int32_t x3 = (x2 * xs) >> 12;
    int32_t y = x - ((x3 * 5461) >> 15);
    return clamp16(y);
}

static inline int32_t sin_q15(uint32_t phase) {
    static const int16_t QSIN[65] = {
        0, 804, 1608, 2410, 3212, 4011, 4808, 5602,
        6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
        12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
        18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
        23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
        27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
        30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
        32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
        32767
    };
    uint32_t quad = phase >> 30;
    uint32_t idx = (phase >> 24) & 63u;
    uint32_t frac = (phase >> 16) & 255u;
    int32_t a, b;
    if ((quad & 1u) == 0u) {
        a = QSIN[idx];
        b = QSIN[idx + 1u];
    } else {
        a = QSIN[64u - idx];
        b = QSIN[63u - idx];
    }
    int32_t v = a + (((b - a) * (int32_t)frac) >> 8);
    return (quad & 2u) ? -v : v;
}

static inline int32_t cos_q15(uint32_t phase) {
    return sin_q15(phase + 0x40000000u);
}

static inline uint32_t exp2_q16(int32_t x_q16) {
    if (x_q16 < -131072) x_q16 = -131072;
    if (x_q16 >  131072) x_q16 =  131072;
    int32_t oct = x_q16 >> 16;
    uint32_t f = (uint32_t)(x_q16 & 0xFFFF);
    uint32_t f2 = (f * f) >> 16;
    uint32_t poly = 65536u + ((f * (45426u + ((f2 * 19530u) >> 16))) >> 16);
    if (oct >= 0) return poly << oct;
    return poly >> (-oct);
}

// Compute 1/4-beat Q32 step @ 88.2 kHz from `period` (1/96 beat @ 44.1kHz * 2^18), zero division.
static inline uint32_t quarter_step_from_period(uint32_t period) {
    if (period < 1000000u) period = 60211200u;
    if (period > 1000000000u) period = 1000000000u;
    uint32_t norm = period;
    int sh = 0;
    while (norm < 0x80000000u) {
        norm <<= 1;
        ++sh;
    }
    uint32_t x = 0xC0000000u - (norm >> 1);
    for (int k = 0; k < 4; ++k) {
        uint32_t dx = mul_u32_shr(norm, x, 32);
        uint32_t err = 0x80000000u - dx;
        x = mul_u32_shr(x, err, 30);
    }
    uint32_t x_div3 = mul_u32_shr(x, 21845u, 16);
    int rsh = 16 - sh;
    if (rsh >= 0) return x_div3 >> rsh;
    return x_div3 << (-rsh);
}

static inline int32_t hermite_read(const int16_t* buf, int len, uint32_t pos_q16) {
    uint32_t idx = pos_q16 >> 16;
    if (idx >= (uint32_t)(len - 3)) idx = (uint32_t)(len - 4);
    int32_t f = (int32_t)((pos_q16 & 0xFFFFu) >> 1); // Q15: 0..32767
    int32_t ym1 = buf[(idx > 0u) ? (idx - 1u) : 0u];
    int32_t y0  = buf[idx];
    int32_t y1  = buf[idx + 1u];
    int32_t y2  = buf[idx + 2u];

    int32_t c0 = y0;
    int32_t c1 = (y1 - ym1) >> 1;
    int32_t c2 = ym1 - ((5 * y0) >> 1) + (2 * y1) - (y2 >> 1);
    int32_t c3 = ((y2 - ym1) >> 1) + ((3 * (y0 - y1)) >> 1);

    int32_t t = ((c3 * f) >> 15) + c2;
    t = ((t * f) >> 15) + c1;
    t = ((t * f) >> 15) + c0;
    return clamp16(t);
}

enum ScratchPattern {
    PAT_BABY = 0,
    PAT_STAB,
    PAT_CHIRP,
    PAT_TEAR,
    PAT_CHIRP2X,
    PAT_FLARE1,
    PAT_FLARE2,
    PAT_CRAB,
    PAT_REVERSE,
    PAT_BOOMERANG,
    PAT_STAB_TRIPLET,
    PAT_BRAKE,
    NUM_PATTERNS = 12
};

enum ScratchStage {
    STAGE_STROKE0 = 0,
    STAGE_GAP     = 1,
    STAGE_STROKE1 = 2,
    STAGE_RELEASE = 3,
    STAGE_DONE    = 4
};

struct VoiceState {
    uint32_t phase;
    uint32_t stage;
    uint32_t fader_q15;
    uint32_t prev_pos_q16;
    uint32_t lfsr;
    int32_t  rumble_lp;
    uint32_t sounding;
    uint32_t pattern;
    uint32_t ui_pos_q15;
    uint32_t ui_fader_q15;
    uint32_t gen;
    uint32_t release_pos_q16;
    uint32_t gap_phase;
    uint32_t spare[3];
};
static_assert(sizeof(VoiceState) == 64, "VoiceState must fit 64 bytes");

// Evaluate normalized platter position (0..32767 in Q15) & target fader (0 or 32767)
static inline void eval_scratch_pattern(uint32_t u_q32, int pat, int32_t* out_pos_q15, int32_t* out_fader_q15) {
    uint32_t u16 = u_q32 >> 16; // 0..65535
    int32_t pos = 0;
    int32_t fader = 32767;

    // Default smooth forward-back sine sweep: 0.5 - 0.5 * cos(2*pi*u)
    int32_t base_sweep = 16384 - (cos_q15(u_q32) >> 1);

    switch (pat) {
        case PAT_BABY:
            pos = base_sweep;
            fader = 32767;
            break;

        case PAT_STAB: {
            // Punchy forward stab (0..0.40), silent reset (0.40..1.00)
            if (u16 < 26214u) {
                uint32_t sub = (u16 * 163840u) >> 16; // 0..65535
                pos = 16384 - (cos_q15(sub << 15) >> 1);
                fader = 32767;
            } else {
                uint32_t sub = ((u16 - 26214u) * 109224u) >> 16; // 0..65535
                if (sub > 65535u) sub = 65535u;
                pos = 16384 + (cos_q15(sub << 15) >> 1);
                fader = 0;
            }
            break;
        }

        case PAT_CHIRP: {
            // Crisp forward (0..0.375), turnaround cut (0.375..0.50), crisp back (0.50..0.875), end cut
            if (u16 < 24576u) {
                uint32_t sub = (u16 * 174763u) >> 16; // 0..65536
                pos = 16384 - (cos_q15(sub << 15) >> 1);
                fader = 32767;
            } else if (u16 < 32768u) {
                pos = 32767;
                fader = 0;
            } else if (u16 < 57344u) {
                uint32_t sub = ((u16 - 32768u) * 174763u) >> 16; // 0..65536
                if (sub > 65535u) sub = 65535u;
                pos = 16384 + (cos_q15(sub << 15) >> 1);
                fader = 32767;
            } else {
                pos = 0;
                fader = 0;
            }
            break;
        }

        case PAT_TEAR: {
            // 2-step forward with mid-push freeze (0..0.28 push, 0.28..0.40 pause, 0.40..0.64 push, 0.64..1.00 pull)
            if (u16 < 18350u) {
                uint32_t sub = (u16 * 234055u) >> 16; // 0..65534
                pos = (16384 - (cos_q15(sub << 15) >> 1)) >> 1;
            } else if (u16 < 26214u) {
                pos = 16384;
            } else if (u16 < 41943u) {
                uint32_t sub = ((u16 - 26214u) * 273072u) >> 16; // 0..65536
                if (sub > 65535u) sub = 65535u;
                pos = 16384 + ((16384 - (cos_q15(sub << 15) >> 1)) >> 1);
            } else {
                uint32_t sub = ((u16 - 41943u) * 182047u) >> 16; // 0..65535
                if (sub > 65535u) sub = 65535u;
                pos = 16384 + (cos_q15(sub << 15) >> 1);
            }
            fader = 32767;
            break;
        }

        case PAT_CHIRP2X: {
            // Double-time chirp (2x speed, 0.5x excursion to preserve natural pitch)
            uint32_t u2 = (u16 << 1) & 65535u;
            if (u2 < 24576u) {
                uint32_t sub = (u2 * 174763u) >> 16;
                pos = (16384 - (cos_q15(sub << 15) >> 1)) >> 1;
                fader = 32767;
            } else if (u2 < 32768u) {
                pos = 16383;
                fader = 0;
            } else if (u2 < 57344u) {
                uint32_t sub = ((u2 - 32768u) * 174763u) >> 16;
                if (sub > 65535u) sub = 65535u;
                pos = (16384 + (cos_q15(sub << 15) >> 1)) >> 1;
                fader = 32767;
            } else {
                pos = 0;
                fader = 0;
            }
            break;
        }

        case PAT_FLARE1:
            pos = base_sweep;
            // 1 click inside forward (0.20..0.29) and 1 inside back (0.70..0.79)
            if ((u16 >= 13107u && u16 < 19005u) || (u16 >= 45875u && u16 < 51773u)) fader = 0;
            break;

        case PAT_FLARE2:
            pos = base_sweep;
            // 2 clicks forward + 2 clicks back
            if ((u16 >= 8500u  && u16 < 12500u) ||
                (u16 >= 20500u && u16 < 24500u) ||
                (u16 >= 41200u && u16 < 45200u) ||
                (u16 >= 53200u && u16 < 57200u)) {
                fader = 0;
            }
            break;

        case PAT_CRAB: {
            // Linear forward push (0..0.62) with 4-finger rapid fader burst, smooth pull back (0.62..1.00)
            if (u16 < 40632u) {
                pos = (int32_t)((u16 * 52850u) >> 16); // 0..32767
                if (u16 < 32768u && (u16 & 8191u) >= 4200u) {
                    fader = 0;
                }
            } else {
                uint32_t sub = ((u16 - 40632u) * 172462u) >> 16;
                if (sub > 65535u) sub = 65535u;
                pos = 16384 + (cos_q15(sub << 15) >> 1);
                fader = 32767;
            }
            break;
        }

        case PAT_REVERSE: {
            // Silent fast cue to end (0..0.15), full backward playback (0.15..1.00)
            if (u16 < 9830u) {
                uint32_t sub = (u16 * 436907u) >> 16; // 0..65535
                pos = 16384 - (cos_q15(sub << 15) >> 1);
                fader = 0;
            } else {
                uint32_t sub = ((u16 - 9830u) * 77101u) >> 16; // 0..65535
                if (sub > 65535u) sub = 65535u;
                pos = 16384 + (cos_q15(sub << 15) >> 1);
                fader = 32767;
            }
            break;
        }

        case PAT_BOOMERANG: {
            // Asymmetric double-bounce: quick 0.45-depth bounce (0..0.42), deeper 0.72-depth bounce (0.42..1.00) with return cut
            if (u16 < 27525u) {
                uint32_t sub = (u16 * 156031u) >> 16; // 0..65535
                pos = ((16384 - (cos_q15(sub << 16) >> 1)) * 14746) >> 15;
                if (u16 >= 17000u) fader = 0;
            } else {
                uint32_t sub = ((u16 - 27525u) * 112994u) >> 16; // 0..65535
                if (sub > 65535u) sub = 65535u;
                pos = ((16384 - (cos_q15(sub << 16) >> 1)) * 23593) >> 15;
                if (u16 >= 50000u) fader = 0;
            }
            break;
        }

        case PAT_STAB_TRIPLET: {
            // 3 punchy triplet stabs per stroke
            uint32_t u3 = (u16 * 3u) & 65535u;
            if (u3 < 32768u) {
                uint32_t sub = u3 << 1;
                pos = ((16384 - (cos_q15(sub << 15) >> 1)) * 14000) >> 15;
                fader = 32767;
            } else {
                uint32_t sub = (u3 - 32768u) << 1;
                pos = ((16384 + (cos_q15(sub << 15) >> 1)) * 14000) >> 15;
                fader = 0;
            }
            break;
        }

        case PAT_BRAKE: {
            // Turntable brake / power-down: smooth deceleration to a dead stop
            if (u16 < 57344u) {
                uint32_t t = (u16 * 74898u) >> 16;
                if (t > 65535u) t = 65535u;
                uint32_t inv = 65535u - t;
                uint32_t inv2 = (inv * inv) >> 16;
                pos = 32767 - (int32_t)(inv2 >> 1);
                if (pos < 0) pos = 0;
                fader = 32767;
            } else {
                pos = 32767;
                fader = 0;
            }
            break;
        }

        default:
            pos = base_sweep;
            fader = 32767;
            break;
    }

    *out_pos_q15 = pos;
    *out_fader_q15 = fader;
}

static inline void render_voice(
    VoiceState* v,
    int* out,
    uint32_t frames,
    uint32_t events,
    uint32_t period,
    int source_idx,   // 0..24
    int swing_pct,    // 0..100
    int swing_style,  // 0..4 (FUNK, JAZZ, SAMBA, CUMBIA, BROKEN)
    int pitch_st,     // -12..+12
    int cut_mode,     // 0=SOFT, 1=SHARP, 2=RAZOR
    int pattern_idx,  // 0..11
    uint32_t active_gen,
    const int16_t* custom_buf = nullptr,
    int custom_len = scratch_samples::SAMPLE_LEN
) {
    if (events & 4u) { // OP1F_VOICE_FRESH
        v->phase = 0;
        v->stage = STAGE_DONE;
        v->fader_q15 = 0;
        v->prev_pos_q16 = 0;
        v->lfsr = 0xACE1u;
        v->rumble_lp = 0;
        v->sounding = 0;
        v->release_pos_q16 = 0;
        v->gap_phase = 0;
    }
    if (events & 1u) { // OP1F_VOICE_BEGINS
        v->phase = 0;
        v->gap_phase = 0;
        v->release_pos_q16 = 0;
        v->stage = STAGE_STROKE0;
        v->sounding = 1;
        v->pattern = (uint32_t)pattern_idx;
        v->gen = active_gen;
        if (v->lfsr == 0u) v->lfsr = 0xACE1u;
    }
    if (events & 2u) { // OP1F_VOICE_ENDS
        v->sounding = 0;
        v->stage = STAGE_DONE;
    }

    // Strict monophony: if a newer note has started, silence this voice immediately
    if (v->gen != active_gen) {
        v->sounding = 0;
        v->stage = STAGE_DONE;
    }

    if (!v->sounding || v->stage >= STAGE_DONE) {
        v->sounding = 0;
        v->fader_q15 = 0;
        v->ui_fader_q15 = 0;
        for (uint32_t i = 0; i < frames; ++i) out[i] = 0;
        return;
    }

    // Track pitch class dynamically during active scratch strokes (handles glide & legato)
    if (v->stage < STAGE_RELEASE) {
        v->pattern = (uint32_t)pattern_idx;
    }

    const int16_t* sample_buf = nullptr;
    int active_len = scratch_samples::SAMPLE_LEN;
    if (source_idx == scratch_samples::NUM_SOURCES && custom_buf) {
        sample_buf = custom_buf;
        active_len = (custom_len > 16) ? custom_len : scratch_samples::SAMPLE_LEN;
    } else {
        int src = source_idx < 0 ? 0 : (source_idx >= scratch_samples::NUM_SOURCES ? scratch_samples::NUM_SOURCES - 1 : source_idx);
        sample_buf = scratch_samples::SAMPLES[src];
    }

    if (period < 1000000u) period = 60211200u;
    if (period > 1000000000u) period = 1000000000u;

    // Locked at 1/2 beat speed (0.5x quarter_step, 2.0x excursion so pitch stays 1.0x)
    uint32_t q_step = quarter_step_from_period(period);
    uint32_t phase_step = q_step >> 1;

    // Pitch scaling: -12..+12 st -> 0.5x .. 2.0x (Q16), affects source pitch ONLY
    int32_t pitch_q16 = pitch_st * 5461;
    uint32_t pitch_mul = exp2_q16(pitch_q16);

    uint32_t base_exc = mul_u32_shr(period, 3u, 16); // ~2756 samples at 120 BPM
    uint32_t exc_spd = base_exc << 1; // 2.0x excursion for 1/2 speed
    uint32_t max_excursion = mul_u32_shr(exc_spd, pitch_mul, 16);
    if (max_excursion < 400u) max_excursion = 400u;
    if (max_excursion > (uint32_t)(active_len - 16)) {
        max_excursion = (uint32_t)(active_len - 16);
    }

    // Release tail step in Q16 44.1kHz samples per 88.2kHz frame: 0.5 * pitch_mul
    uint32_t release_step_q16 = (32768u * pitch_mul) >> 16;
    if (release_step_q16 < 1024u) release_step_q16 = 1024u;
    const uint32_t max_rel_q16 = (uint32_t)(active_len - 4) << 16;

    // Fader slew rate in Q15 per sample @ 88.2 kHz
    static const int32_t FADER_SLEW[3] = { 280, 750, 2600 };
    int32_t slew = FADER_SLEW[(cut_mode < 0 || cut_mode > 2) ? 1 : cut_mode];

    // Swing inter-stroke rest gap in Q15 of a stroke (pitch- & speed-invariant)
    static const uint32_t GROOVE_GAP_Q15[5] = { 16384u, 21845u, 12000u, 9830u, 26214u };
    int st_idx = (swing_style < 0 || swing_style > 4) ? 0 : swing_style;
    uint32_t gap_ratio_q15 = ((GROOVE_GAP_Q15[st_idx] * (uint32_t)swing_pct) * 2621u) >> 18;
    if (gap_ratio_q15 > 30000u) gap_ratio_q15 = 30000u;
    uint32_t gap_limit_q32 = gap_ratio_q15 << 17;

    for (uint32_t i = 0; i < frames; ++i) {
        if (v->stage == STAGE_DONE) {
            v->sounding = 0;
            v->fader_q15 = 0;
            v->ui_fader_q15 = 0;
            out[i] = 0;
            continue;
        }

        if (v->stage == STAGE_RELEASE) {
            if (v->release_pos_q16 >= max_rel_q16) {
                v->stage = STAGE_DONE;
                v->sounding = 0;
                v->fader_q15 = 0;
                v->ui_fader_q15 = 0;
                out[i] = 0;
                continue;
            }

            int32_t f_cur = (int32_t)v->fader_q15;
            if (f_cur < 32767) {
                f_cur += slew;
                if (f_cur > 32767) f_cur = 32767;
            }
            v->fader_q15 = (uint32_t)f_cur;

            int32_t samp = hermite_read(sample_buf, active_len, v->release_pos_q16);
            uint32_t rem_samples = (max_rel_q16 - v->release_pos_q16) >> 16;
            if (rem_samples < 256u) {
                samp = (samp * (int32_t)rem_samples) >> 8;
            }
            samp = (samp * f_cur) >> 15;
            out[i] = samp << 16;

            v->release_pos_q16 += release_step_q16;
            v->ui_pos_q15 = (uint32_t)((v->release_pos_q16 >> 16) * 3u);
            if (v->ui_pos_q15 > 32767u) v->ui_pos_q15 = 32767u;
            v->ui_fader_q15 = (uint32_t)f_cur;
            continue;
        }

        int32_t pos_q15 = 0;
        int32_t target_fader = 0;

        if (v->stage == STAGE_GAP) {
            pos_q15 = 0;
            target_fader = 0;
            v->gap_phase += phase_step;
            if (v->gap_phase >= gap_limit_q32 || v->gap_phase < phase_step) {
                v->stage = STAGE_STROKE1;
                v->phase = 0;
            }
        } else {
            // STAGE_STROKE0 or STAGE_STROKE1: unwarped BPM-locked phase so swing & speed never bend pitch
            eval_scratch_pattern(v->phase, (int)v->pattern, &pos_q15, &target_fader);
            uint32_t next_ph = v->phase + phase_step;
            bool wrapped = (next_ph < v->phase);
            v->phase = next_ph;
            if (wrapped) {
                if (v->stage == STAGE_STROKE0) {
                    if (gap_limit_q32 > 0u) {
                        v->stage = STAGE_GAP;
                        v->gap_phase = 0;
                    } else {
                        v->stage = STAGE_STROKE1;
                        v->phase = 0;
                    }
                } else {
                    v->stage = STAGE_RELEASE;
                    v->release_pos_q16 = 0;
                }
            }
        }

        // Slew fader VCA
        int32_t f_cur = (int32_t)v->fader_q15;
        if (f_cur < target_fader) {
            f_cur += slew;
            if (f_cur > target_fader) f_cur = target_fader;
        } else if (f_cur > target_fader) {
            f_cur -= slew;
            if (f_cur < target_fader) f_cur = target_fader;
        }
        v->fader_q15 = (uint32_t)f_cur;

        // Map pos_q15 (0..32767) -> sample pos_q16
        uint32_t pos_q16 = ((uint32_t)pos_q15 * max_excursion) << 1;
        int32_t vel_delta = (int32_t)pos_q16 - (int32_t)v->prev_pos_q16;
        v->prev_pos_q16 = pos_q16;
        if (vel_delta < 0) vel_delta = -vel_delta;

        int32_t raw_samp = hermite_read(sample_buf, active_len, pos_q16);

        // Subtle vinyl needle rumble & friction scaled by platter speed
        uint32_t bit = ((v->lfsr >> 0) ^ (v->lfsr >> 2) ^ (v->lfsr >> 3) ^ (v->lfsr >> 5)) & 1u;
        v->lfsr = (v->lfsr >> 1) | (bit << 15);
        int32_t noise = ((int32_t)(v->lfsr & 0xFFFu) - 2048);
        v->rumble_lp += ((noise - v->rumble_lp) * 1800) >> 15;
        int32_t speed_amt = vel_delta >> 11;
        if (speed_amt > 64) speed_amt = 64;
        int32_t grit = (v->rumble_lp * speed_amt) >> 8;

        int32_t samp = clamp16(raw_samp + grit);
        samp = (samp * f_cur) >> 15;
        out[i] = samp << 16;

        v->ui_pos_q15 = (uint32_t)pos_q15;
        v->ui_fader_q15 = (uint32_t)f_cur;
    }
}

// ---- 44.1 kHz Tape Delay Stage (Dub Siren style) ----

enum {
    DLY_LEN = 32768,
    DLY_MASK = DLY_LEN - 1,
    CUSTOM_MAX_LEN = 98280
};

struct StageState {
    int16_t dly_l[DLY_LEN];
    int16_t dly_r[DLY_LEN];
    int16_t custom_buf[CUSTOM_MAX_LEN];
    uint32_t write_pos;
    uint32_t cur_dly_q12;
    int32_t fb_lp_l, fb_lp_r;
    int32_t fb_hp_l, fb_hp_r;
    int32_t fb_prev_l, fb_prev_r;
    uint32_t tail_energy;
    uint32_t wet_peak;
};
static_assert(sizeof(StageState) <= 327680u, "StageState must fit 320 KiB");

static inline void reset_stage(StageState* s) {
    if (!s) return;
    s->cur_dly_q12 = (11025u << 12); // ~250ms default
}

static inline void process_stage(
    StageState* s,
    int* left,
    int* right,
    uint32_t frames,
    uint32_t period,
    int delay_mix,   // 0..100
    int feedback,    // 0..100
    int dly_div_idx  // 0..7 synced divisions
) {
    if (!s) return;
    if (delay_mix <= 0 && s->tail_energy == 0u) {
        s->wet_peak = 0u;
        return;
    }
    if (period < 1000000u) period = 60211200u;
    uint32_t beat_44k = mul_u32_shr(period, 3u, 13);
    // 0:1/16, 1:1/8T, 2:1/16., 3:1/8, 4:1/4T, 5:1/8., 6:1/4, 7:1/2
    static const uint32_t DLY_MUL_Q14[8] = {
        4096u, 5461u, 6144u, 8192u, 10923u, 12288u, 16384u, 32768u
    };
    int d = dly_div_idx < 0 ? 0 : (dly_div_idx > 7 ? 7 : dly_div_idx);
    uint32_t target_samples = mul_u32_shr(beat_44k, DLY_MUL_Q14[d], 14);
    if (target_samples < 882u) target_samples = 882u;
    if (target_samples > DLY_LEN - 8) target_samples = DLY_LEN - 8;
    uint32_t target_q12 = target_samples << 12;

    int fb_clamped = feedback < 0 ? 0 : (feedback > 100 ? 100 : feedback);
    int32_t fb_q15 = fb_clamped * 327;
    int32_t dly_wet_q15 = delay_mix * 327;

    uint32_t energy = 0;
    uint32_t w_peak = 0;

    for (uint32_t i = 0; i < frames; ++i) {
        int32_t in_l = left[i] >> 16;
        int32_t in_r = right[i] >> 16;
        int32_t in_m = (in_l + in_r) >> 1;

        int32_t diff = (int32_t)target_q12 - (int32_t)s->cur_dly_q12;
        s->cur_dly_q12 = (uint32_t)((int32_t)s->cur_dly_q12 + (diff >> 9));

        uint32_t d_int = s->cur_dly_q12 >> 12;
        uint32_t d_frac = s->cur_dly_q12 & 0xFFFu;

        uint32_t r0 = (s->write_pos - d_int) & DLY_MASK;
        int32_t dl0 = s->dly_l[r0];
        int32_t tap_l = dl0;
        int32_t dr0 = s->dly_r[r0];
        int32_t tap_r = dr0;
        if (d_frac != 0u) {
            uint32_t r1 = (r0 - 1u) & DLY_MASK;
            int32_t dl1 = s->dly_l[r1];
            int32_t dr1 = s->dly_r[r1];
            tap_l += ((dl1 - dl0) * (int32_t)d_frac) >> 12;
            tap_r += ((dr1 - dr0) * (int32_t)d_frac) >> 12;
        }

        // Telephone EQ bandpass (~400 Hz HP + ~2.7 kHz LP) on delay send
        s->fb_hp_l = ((s->fb_hp_l * 30965) >> 15) + in_m - s->fb_prev_l;
        s->fb_prev_l = in_m;
        s->fb_lp_l += ((s->fb_hp_l - s->fb_lp_l) * 10486) >> 15;
        int32_t eq_in = clamp16(s->fb_lp_l);

        // Slight ping-pong cross-feedback (no reverb/Haas smearing)
        int32_t fb_from_r = (tap_r * fb_q15) >> 15;
        int32_t fb_from_l = (tap_l * fb_q15) >> 15;
        s->dly_l[s->write_pos] = (int16_t)clamp16(eq_in + fb_from_r);
        s->dly_r[s->write_pos] = (int16_t)clamp16((eq_in >> 2) + fb_from_l);
        s->write_pos = (s->write_pos + 1u) & DLY_MASK;

        // Subtle 75/25 ping-pong stereo spread
        int32_t pp_l = (tap_l * 3 + tap_r) >> 2;
        int32_t pp_r = (tap_r * 3 + tap_l) >> 2;
        int32_t dly_out_l = (pp_l * dly_wet_q15) >> 15;
        int32_t dly_out_r = (pp_r * dly_wet_q15) >> 15;

        int32_t mix_l = clamp16(in_l + dly_out_l);
        int32_t mix_r = clamp16(in_r + dly_out_r);
        left[i] = mix_l << 16;
        right[i] = mix_r << 16;

        uint32_t abs_l = (uint32_t)(mix_l < 0 ? -mix_l : mix_l);
        uint32_t abs_r = (uint32_t)(mix_r < 0 ? -mix_r : mix_r);
        energy += abs_l + abs_r;
        uint32_t abs_wl = (uint32_t)(dly_out_l < 0 ? -dly_out_l : dly_out_l);
        uint32_t abs_wr = (uint32_t)(dly_out_r < 0 ? -dly_out_r : dly_out_r);
        if (abs_wl > w_peak) w_peak = abs_wl;
        if (abs_wr > w_peak) w_peak = abs_wr;
    }
    s->tail_energy = energy;
    s->wet_peak = w_peak;
}

} // namespace scratch_dsp
