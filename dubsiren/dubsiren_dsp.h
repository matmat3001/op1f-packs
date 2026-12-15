#pragma once

// Fixed-point DSP for Dub Siren (Akai Ring The Alarm-inspired):
// - 88.2 kHz per-voice PWM oscillator + 4-shape LFO (Sine, Tri, Square, Saw) + bipolar decay env + LPF
// - 44.1 kHz post-instrument stereo stage: tape-style dub delay (self-resonating + slew) + spring reverb
// Zero floating-point and zero integer division (NO_LIBCALLS safe on Blackfin bf707).

#include <stdint.h>

namespace dubsiren_dsp {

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
    // Soft clipper for Q15-ish signals (allows gentle overdrive up to ~1.5x without 32-bit overflow)
    if (x > 48000) x = 48000;
    if (x < -48000) x = -48000;
    int32_t xs = x >> 2; // max +-12000 -> xs*xs max 144,000,000 (safe in int32_t)
    int32_t x2 = (xs * xs) >> 11; // x^2 in Q15
    int32_t x3 = (x2 * xs) >> 12; // x^3 in Q15
    int32_t y = x - ((x3 * 5461) >> 15);
    return clamp16(y);
}

// Quarter-wave sine LUT (65 entries, Q15: 0..32767)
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

// 6 LFO shapes: 0=Sine, 1=Tri, 2=Square, 3=One-shot Upward Ramp (Riser), 4=Downward Saw (Laser), 5=One-shot Downward Ramp (Downer)
static inline int32_t eval_lfo(uint32_t phase, int shape) {
    switch (shape) {
        case 0: // Sine
            return sin_q15(phase);
        case 1: { // Triangle
            int32_t t = (int32_t)(phase >> 15); // 0..131071
            return (t < 65536) ? (t - 32768) : (98303 - t);
        }
        case 2: // Square
            return (phase < 0x80000000u) ? 32767 : -32768;
        case 3: // Upward Ramp (Riser)
            return (int32_t)(phase >> 16) - 32768;
        case 4: // Downward Saw (Laser)
        case 5: // One-shot Downward Ramp (Downer)
            return 32767 - (int32_t)(phase >> 16);
        case 6: { // Air Raid Spin-Up (exponential motor curve)
            uint32_t u = phase >> 16;
            uint32_t u2 = (u * u) >> 16;
            return (int32_t)u2 - 32768;
        }
        default:
            return sin_q15(phase);
    }
}

// 2^(x/65536) approximation for x in [-65536*2, +65536*2] (returns Q16 multiplier)
static inline uint32_t exp2_q16(int32_t x_q16) {
    if (x_q16 < -131072) x_q16 = -131072; // -2 octaves
    if (x_q16 >  131072) x_q16 =  131072; // +2 octaves
    int32_t oct = x_q16 >> 16;
    uint32_t f = (uint32_t)(x_q16 & 0xFFFF); // 0..65535
    // 2^f ≈ 1 + f*(0.6931 + 0.2402*f + 0.0667*f^2) in Q16
    uint32_t f2 = (f * f) >> 16;
    uint32_t poly = 65536u + ((f * (45426u + ((f2 * 19530u) >> 16))) >> 16);
    if (oct >= 0) return poly << oct;
    return poly >> (-oct);
}

struct VoiceState {
    uint32_t osc_phase;
    uint32_t lfo_phase;
    uint32_t env_q24;     // 0..16777215 (decays from 1<<24 on note start)
    int32_t  lp1;
    int32_t  lp2;
    uint32_t sounding;
    uint32_t lfo_done;
    uint32_t spare[9];
};
static_assert(sizeof(VoiceState) == 64, "VoiceState must fit 64 bytes");

// Compute 1/4-beat LFO step @ 88.2 kHz from `period` (1/96 beat @ 44.1kHz * 2^18), zero division.
static inline uint32_t lfo_quarter_step_from_period(uint32_t period) {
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
    int rsh = 18 - sh;
    if (rsh >= 0) return x_div3 >> rsh;
    return x_div3 << (-rsh);
}

static inline void render_voice(
    VoiceState* v,
    int* out,
    uint32_t frames,
    uint32_t base_step,
    uint32_t events,
    uint32_t period,
    int lfo_rate_idx, // 0..9 synced divisions
    int lfo_depth,    // 0..100
    int lfo_shape,    // 0..5
    int env_mod,      // -100..100
    int lfo_reset,    // 0 or 1
    int trem_50 = 0   // 1 = 1/16 tremolo LFO @ 50% depth
) {
    if (events & 4u) { // OP1F_VOICE_FRESH
        v->osc_phase = 0;
        v->lfo_phase = 0;
        v->env_q24 = 0;
        v->lp1 = 0;
        v->lp2 = 0;
        v->sounding = 0;
        v->lfo_done = 0;
        v->spare[0] = 0;
    }
    if (events & 2u) { // OP1F_VOICE_ENDS
        v->sounding = 0;
    }
    if (events & 1u) { // OP1F_VOICE_BEGINS
        v->env_q24 = 0x01000000u; // 1.0 in Q24
        if (lfo_reset) v->lfo_phase = 0;
        v->lfo_done = 0;
        v->spare[0] = 0;
        v->sounding = 1;
    }
    if (!v->sounding) {
        for (uint32_t i = 0; i < frames; ++i) out[i] = 0;
        return;
    }

    // BPM-synced LFO base step @ 88.2 kHz
    // 0:1/1, 1:1/2, 2:1/4., 3:1/4, 4:1/8., 5:1/8, 6:1/8T, 7:1/16, 8:1/16T, 9:1/32
    static const uint32_t RATE_MUL_Q16[10] = {
        16384u, 32768u, 43691u, 65536u, 87381u,
        131072u, 196608u, 262144u, 393216u, 524288u
    };
    int r = lfo_rate_idx < 0 ? 0 : (lfo_rate_idx > 9 ? 9 : lfo_rate_idx);
    uint32_t q_step = lfo_quarter_step_from_period(period);
    uint32_t lfo_base_step = mul_u32_shr(q_step, RATE_MUL_Q16[r], 16);
    uint32_t trem_step = q_step << 2; // 1/16 note rate @ 88.2 kHz

    // Decay envelope coefficient (~1.1s decay at 88.2kHz so 2-beat risers stay bright)
    uint32_t env_val = v->env_q24 >> 9; // 0..32767
    v->env_q24 = mul_u32_shr(v->env_q24, 65380u, 16);

    // Bipolar env mod on LFO speed (reciprocal multiply, zero division)
    // (x * 655) >> 16 == x / 100.05
    int32_t env_mod_q15 = ((int32_t)env_val * ((env_mod * 655) >> 6)) >> 10; // -32767..+32767
    int32_t lfo_speed_exp = env_mod_q15 * 2; // up to +-1 octave on LFO speed
    uint32_t lfo_mul = exp2_q16(lfo_speed_exp);
    uint32_t lfo_step = mul_u32_shr(lfo_base_step, lfo_mul, 16);
    if (lfo_shape == 6) lfo_step >>= 1; // 2-bar motor spin-up for Air Raid

    // LPF cutoff driven by bipolar env_mod:
    // Base cutoff around ~4.5 kHz, swept up (positive env_mod) or down (negative env_mod)
    int32_t cutoff_q15 = 12000 + (env_mod_q15 >> 1);
    if (cutoff_q15 < 1800) cutoff_q15 = 1800;
    if (cutoff_q15 > 29000) cutoff_q15 = 29000;

    int32_t depth_q15 = (lfo_depth * 327); // 0..32700

    for (uint32_t i = 0; i < frames; ++i) {
        int32_t lfo;
        if (lfo_shape == 3 || lfo_shape == 5 || lfo_shape == 6) {
            if (v->lfo_done) {
                lfo = (lfo_shape == 3 || lfo_shape == 6) ? 32767 : -32768;
            } else {
                lfo = eval_lfo(v->lfo_phase, lfo_shape);
                uint32_t next_ph = v->lfo_phase + lfo_step;
                if (next_ph < v->lfo_phase) {
                    v->lfo_phase = 0xFFFFFFFFu;
                    v->lfo_done = 1;
                } else {
                    v->lfo_phase = next_ph;
                }
            }
        } else {
            lfo = eval_lfo(v->lfo_phase, lfo_shape); // -32768..+32767
            v->lfo_phase += lfo_step;
        }

        // LFO modulates pitch (+-1.5 octaves, or +-2.0 octaves for Air Raid shape 6)
        int32_t pitch_mod_q16 = (lfo_shape == 6) ? (((lfo * depth_q15) >> 15) * 4) : (((lfo * depth_q15) >> 15) * 3);
        uint32_t pitch_mul = exp2_q16(pitch_mod_q16);
        uint32_t osc_step = mul_u32_shr(base_step, pitch_mul, 16);
        if (osc_step > 0x40000000u) osc_step = 0x40000000u;

        // LFO also modulates PWM duty (center 50% = 0x80000000u, swing +-35%)
        int32_t pw_off = ((lfo * depth_q15) >> 15) * 45000; // +-1.47e9
        uint32_t pw = 0x80000000u + (uint32_t)pw_off;
        if (pw < 0x18000000u) pw = 0x18000000u;
        if (pw > 0xE8000000u) pw = 0xE8000000u;

        v->osc_phase += osc_step;
        int32_t raw_pwm = (v->osc_phase < pw) ? 3000 : -3000;
        int32_t raw = raw_pwm;
        int32_t eff_cut = cutoff_q15;
        if (lfo_shape == 6) {
            int32_t raw_saw = (((int32_t)(v->osc_phase >> 16) - 32768) * 3000) >> 15;
            raw = ((raw_pwm * 3) + raw_saw) >> 2;
            eff_cut = 14000 + ((lfo + 32768) >> 2);
            if (eff_cut > 29000) eff_cut = 29000;
        }

        // 2-pole warm LPF
        v->lp1 += ((raw - v->lp1) * eff_cut) >> 15;
        v->lp2 += ((v->lp1 - v->lp2) * eff_cut) >> 15;

        int32_t samp = v->lp2;
        if (trem_50) {
            int32_t trem_sin = sin_q15(v->spare[0]);
            v->spare[0] += trem_step;
            int32_t gain_q15 = 24576 + (trem_sin >> 2); // 0.5 .. 1.0 (50% depth)
            samp = (samp * gain_q15) >> 15;
        }
        out[i] = samp << 16;
    }
}

// ---- 44.1 kHz Tape Dub Delay + One-Knob Spring Reverb Stage ----

enum {
    DLY_LEN = 65536, // ~1.48 sec @ 44.1 kHz (power of 2 for mask)
    DLY_MASK = DLY_LEN - 1
};

struct StageState {
    int16_t dly_l[DLY_LEN];
    int16_t dly_r[DLY_LEN];
    uint32_t write_pos;
    uint32_t cur_dly_q12;
    int32_t fb_lp_l, fb_lp_r;
    int32_t fb_hp_l, fb_hp_r;
    int32_t fb_prev_l, fb_prev_r;

    // 4-comb + 2-allpass Schroeder Spring Reverb (@ 44.1 kHz)
    int16_t comb0[1687];
    int16_t comb1[1931];
    int16_t comb2[2153];
    int16_t comb3[2411];
    int16_t ap0[347];
    int16_t ap1[113];
    uint32_t c0_i, c1_i, c2_i, c3_i, a0_i, a1_i;
    int32_t spr_lp0, spr_lp1, spr_lp2, spr_lp3;
    uint32_t tail_energy;
    uint32_t wet_energy;
    uint32_t wet_peak;
    int16_t spread_buf[64];
    uint32_t spread_i;
    uint32_t spread_ph;
};
static_assert(sizeof(StageState) <= 393216u, "StageState must fit 384 KiB");

static inline void reset_stage(StageState* s) {
    if (!s) return;
    // op1f_memory() zero-clears the 1 MiB block across frames before returning non-null.
    // Avoid a >540 KB audio-thread loop here, which exceeds OP1F_STAGE_CYCLES_OFF (290k cycles).
    s->cur_dly_q12 = (14112u << 12); // 320 ms default
}

static inline void process_stage(
    StageState* s,
    int* left,
    int* right,
    uint32_t frames,
    uint32_t period,
    int delay_mix,     // 0..100
    int spring_mix,    // 0..100
    int feedback,      // 0..100
    int dly_div_idx,   // 0..7 synced divisions
    int stereo_spread = 0 // 1 = subtle Haas + auto-pan stereo spread
) {
    if (!s) return;
    if (delay_mix <= 0 && spring_mix <= 0 && s->tail_energy == 0u) {
        s->wet_energy = 0u;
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

    // Feedback Q15: 0..100 -> 0..32700 (capped at 100%)
    int fb_clamped = feedback < 0 ? 0 : (feedback > 100 ? 100 : feedback);
    int32_t fb_q15 = (fb_clamped * 327);
    int32_t dly_wet_q15 = delay_mix * 327;
    int32_t spr_wet_q15 = spring_mix * 327;

    uint32_t energy = 0;
    uint32_t w_energy = 0;
    uint32_t w_peak = 0;

    for (uint32_t i = 0; i < frames; ++i) {
        int32_t in_l = left[i] >> 16;  // Q15
        int32_t in_r = right[i] >> 16; // Q15

        s->spread_buf[s->spread_i & 63u] = (int16_t)in_r;
        if (stereo_spread) {
            int32_t r_haas = s->spread_buf[(s->spread_i - 28u) & 63u];
            int32_t pan = sin_q15(s->spread_ph) >> 3; // +-4096 (~+-12.5% pan)
            s->spread_ph += 194760u; // ~2 Hz @ 44.1 kHz
            in_l = clamp16((in_l * (32768 - pan)) >> 15);
            in_r = clamp16((r_haas * (32768 + pan)) >> 15);
        }
        s->spread_i = (s->spread_i + 1u) & 63u;

        // Tape delay time slew (smooth pitch-warp when turning time knob)
        int32_t diff = (int32_t)target_q12 - (int32_t)s->cur_dly_q12;
        s->cur_dly_q12 = (uint32_t)((int32_t)s->cur_dly_q12 + (diff >> 9));

        uint32_t d_int = s->cur_dly_q12 >> 12;
        uint32_t d_frac = s->cur_dly_q12 & 0xFFFu;

        uint32_t r0_l = (s->write_pos - d_int) & DLY_MASK;
        int32_t dl0 = s->dly_l[r0_l];
        int32_t tap_l = dl0;
        if (d_frac != 0u) {
            int32_t dl1 = s->dly_l[(r0_l - 1u) & DLY_MASK];
            tap_l += ((dl1 - dl0) * (int32_t)d_frac) >> 12;
        }

        // Slight stereo offset on R tap (+11ms) for lush dub width
        uint32_t r0_r = (s->write_pos - d_int - 485u) & DLY_MASK;
        int32_t dr0 = s->dly_r[r0_r];
        int32_t tap_r = dr0;
        if (d_frac != 0u) {
            int32_t dr1 = s->dly_r[(r0_r - 1u) & DLY_MASK];
            tap_r += ((dr1 - dr0) * (int32_t)d_frac) >> 12;
        }

        // Tape feedback tone: warm LP (~3.2kHz) + gentle HP (~90Hz) + soft saturation
        s->fb_lp_l += ((tap_l - s->fb_lp_l) * 11000) >> 15;
        s->fb_lp_r += ((tap_r - s->fb_lp_r) * 11000) >> 15;

        s->fb_hp_l = ((s->fb_hp_l * 32300) >> 15) + s->fb_lp_l - s->fb_prev_l;
        s->fb_hp_r = ((s->fb_hp_r * 32300) >> 15) + s->fb_lp_r - s->fb_prev_r;
        s->fb_prev_l = s->fb_lp_l;
        s->fb_prev_r = s->fb_lp_r;

        int32_t fb_l = clamp16((s->fb_hp_l * fb_q15) >> 15);
        int32_t fb_r = clamp16((s->fb_hp_r * fb_q15) >> 15);

        // Cross-feedback subtle ping-pong + input feed (soft-saturated with headroom)
        int32_t wr_l = soft_sat_q15(in_l + ((fb_l * 29491) >> 15) + (fb_r >> 4));
        int32_t wr_r = soft_sat_q15(in_r + ((fb_r * 29491) >> 15) + (fb_l >> 4));
        s->dly_l[s->write_pos] = (int16_t)wr_l;
        s->dly_r[s->write_pos] = (int16_t)wr_r;
        s->write_pos = (s->write_pos + 1u) & DLY_MASK;

        int32_t dly_out_l = (tap_l * dly_wet_q15) >> 15;
        int32_t dly_out_r = (tap_r * dly_wet_q15) >> 15;

        int32_t spr_out = 0;
        if (spring_mix > 0) {
            // Spring reverb fed by dry + delay repeats
            int32_t spr_in = clamp16(((in_l + in_r) >> 2) + ((dly_out_l + dly_out_r) >> 3));
            int32_t c0 = s->comb0[s->c0_i];
            int32_t c1 = s->comb1[s->c1_i];
            int32_t c2 = s->comb2[s->c2_i];
            int32_t c3 = s->comb3[s->c3_i];

            s->spr_lp0 += ((c0 - s->spr_lp0) * 16000) >> 15;
            s->spr_lp1 += ((c1 - s->spr_lp1) * 15000) >> 15;
            s->spr_lp2 += ((c2 - s->spr_lp2) * 14000) >> 15;
            s->spr_lp3 += ((c3 - s->spr_lp3) * 13000) >> 15;

            s->comb0[s->c0_i] = (int16_t)clamp16((spr_in >> 2) + ((s->spr_lp0 * 25500) >> 15));
            s->comb1[s->c1_i] = (int16_t)clamp16((spr_in >> 2) + ((s->spr_lp1 * 25800) >> 15));
            s->comb2[s->c2_i] = (int16_t)clamp16((spr_in >> 2) + ((s->spr_lp2 * 26100) >> 15));
            s->comb3[s->c3_i] = (int16_t)clamp16((spr_in >> 2) + ((s->spr_lp3 * 26400) >> 15));

            s->c0_i = (s->c0_i + 1u >= 1687u) ? 0u : s->c0_i + 1u;
            s->c1_i = (s->c1_i + 1u >= 1931u) ? 0u : s->c1_i + 1u;
            s->c2_i = (s->c2_i + 1u >= 2153u) ? 0u : s->c2_i + 1u;
            s->c3_i = (s->c3_i + 1u >= 2411u) ? 0u : s->c3_i + 1u;

            int32_t sum = (c0 + c1 + c2 + c3) >> 2;

            // 2 series allpasses for metallic spring chirp
            int32_t a0_d = s->ap0[s->a0_i];
            int32_t a0_in = clamp16(sum + ((a0_d * 16000) >> 15));
            s->ap0[s->a0_i] = (int16_t)a0_in;
            int32_t a0_out = clamp16(a0_d - ((a0_in * 16000) >> 15));
            s->a0_i = (s->a0_i + 1u >= 347u) ? 0u : s->a0_i + 1u;

            int32_t a1_d = s->ap1[s->a1_i];
            int32_t a1_in = clamp16(a0_out + ((a1_d * 16000) >> 15));
            s->ap1[s->a1_i] = (int16_t)a1_in;
            int32_t a1_out = clamp16(a1_d - ((a1_in * 16000) >> 15));
            s->a1_i = (s->a1_i + 1u >= 113u) ? 0u : s->a1_i + 1u;

            spr_out = (a1_out * spr_wet_q15) >> 15;
        }

        int32_t wet_l = dly_out_l + spr_out;
        int32_t wet_r = dly_out_r - (spr_out >> 1) + (spr_out >> 2);
        int32_t mix_l = clamp16(in_l + wet_l);
        int32_t mix_r = clamp16(in_r + wet_r);

        left[i]  = mix_l << 16;
        right[i] = mix_r << 16;

        uint32_t abs_l = (uint32_t)(mix_l < 0 ? -mix_l : mix_l);
        uint32_t abs_r = (uint32_t)(mix_r < 0 ? -mix_r : mix_r);
        energy += abs_l + abs_r;

        uint32_t abs_wl = (uint32_t)(wet_l < 0 ? -wet_l : wet_l);
        uint32_t abs_wr = (uint32_t)(wet_r < 0 ? -wet_r : wet_r);
        w_energy += abs_wl + abs_wr;
        if (abs_wl > w_peak) w_peak = abs_wl;
        if (abs_wr > w_peak) w_peak = abs_wr;
    }
    s->tail_energy = energy;
    s->wet_energy = w_energy;
    s->wet_peak = w_peak;
}

} // namespace dubsiren_dsp
