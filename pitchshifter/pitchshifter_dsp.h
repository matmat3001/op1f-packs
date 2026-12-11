#pragma once

namespace pitchshifter {

typedef unsigned int u32;

enum class EngineMode : int {
    Modern = 0,
    Vintage = 1
};

struct Params {
    int pitch_st = 0;        // -12..+12
    int fine_ct = 0;         // -100..+100
    int formant_st = 0;      // -12..+12
    bool link_formant = true;
    int detune_ct = 0;       // 0..50
    int mix_pct = 100;       // 0..100
    EngineMode mode = EngineMode::Modern;
};

static inline int add_held(int a, int b) {
    u32 s = (u32)a + (u32)b;
    u32 over = 0u - ((~((u32)a ^ (u32)b) & ((u32)a ^ s)) >> 31);
    u32 most = ((u32)a >> 31) + 0x7fffffffu;
    return (int)((s & ~over) | (most & over));
}

static inline int scaled_q16(int x, u32 g) {
    u32 sign = 0u - ((u32)x >> 31);
    u32 m = ((u32)x ^ sign) - sign;
    u32 p = (m >> 16) * g + (((m & 0xffffu) * g) >> 16);
    return (int)((p ^ sign) - sign);
}

static inline int scaled_sat_q16(int x, u32 g) {
    u32 sign = 0u - ((u32)x >> 31);
    u32 m = ((u32)x ^ sign) - sign;
    u32 hi = m >> 16;
    u32 lo = m & 0xffffu;
    u32 p_lo = (lo * g) >> 16;
    if (g > 65536u && hi > 0u) {
        u32 g_hi = g >> 16;
        u32 g_lo = g & 0xffffu;
        u32 term_hi = hi * g_hi;
        if (term_hi >= 32768u) {
            return sign ? (int)0x80000000u : 0x7fffffff;
        }
        u32 total = (term_hi << 16) + hi * g_lo + p_lo;
        if (total > 0x7fffffffu) total = 0x7fffffffu;
        return (int)((total ^ sign) - sign);
    }
    u32 p = hi * g + p_lo;
    if (p > 0x7fffffffu) p = 0x7fffffffu;
    return (int)((p ^ sign) - sign);
}

static inline u32 pct_to_q16(int pct) {
    if (pct <= 0) return 0u;
    if (pct >= 100) return 65536u;
    return ((u32)pct * 671089u) >> 10;
}

static inline u32 cents_to_ratio_q16(int cents) {
    static const u32 SEMI_Q16[13] = {
        65536u, 69433u, 73562u, 77936u, 82570u, 87480u, 92682u,
        98193u, 104032u, 110218u, 116772u, 123715u, 131072u
    };
    int oct = 0;
    int c = cents;
    while (c < 0) { c += 1200; --oct; }
    while (c >= 1200) { c -= 1200; ++oct; }
    int s = 0;
    while (c >= 100) { c -= 100; ++s; }
    u32 r0 = SEMI_Q16[s];
    u32 r1 = SEMI_Q16[s + 1];
    u32 delta = (((r1 - r0) * (u32)c) * 10486u) >> 20;
    u32 r = r0 + delta;
    if (oct > 0) {
        if (oct > 2) oct = 2;
        r <<= oct;
    } else if (oct < 0) {
        if (oct < -2) oct = -2;
        r >>= (-oct);
    }
    return r;
}

// Precalculated 256-entry Hann window LUT (Q16, 0..65536) and 4-tap Catmull-Rom cubic kernel LUT (Q14)
struct PrecalcTables {
    u32 hann_q16[256];
    short cubic_q14[256][4];
    bool initialized;
};

static inline PrecalcTables& get_tables() {
    static PrecalcTables tbl{};
    if (!tbl.initialized) {
        static const short QSIN[65] = {
            0, 804, 1608, 2411, 3212, 4011, 4808, 5602, 6393, 7180, 7962, 8740, 9512, 10279, 11039, 11793,
            12540, 13279, 14010, 14733, 15447, 16151, 16846, 17531, 18205, 18868, 19520, 20160, 20788, 21403, 22006, 22595,
            23170, 23732, 24279, 24812, 25330, 25833, 26320, 26791, 27246, 27684, 28106, 28511, 28899, 29269, 29622, 29957,
            30274, 30572, 30853, 31114, 31357, 31581, 31786, 31972, 32138, 32286, 32413, 32522, 32610, 32679, 32729, 32758,
            32767
        };
        for (int p = 0; p < 256; ++p) {
            int a = (p + 64) & 255;
            int c = 0;
            if (a < 64) c = QSIN[a];
            else if (a < 128) c = QSIN[128 - a];
            else if (a < 192) c = -QSIN[a - 128];
            else c = -QSIN[256 - a];
            tbl.hann_q16[p] = (u32)(32768 - c);

            // Catmull-Rom 4-tap kernel in Q14 at u = p / 256
            // w[-1] = -0.5*u + u^2 - 0.5*u^3
            // w[0]  = 1 - 2.5*u^2 + 1.5*u^3
            // w[1]  = 0.5*u + 2*u^2 - 1.5*u^3
            // w[2]  = -0.5*u^2 + 0.5*u^3
            int u  = p;               // Q8
            int u2 = (u * u) >> 8;    // Q8
            int u3 = (u2 * u) >> 8;   // Q8
            int w_m1 = (-(u >> 1) + u2 - (u3 >> 1)) << 6;
            int w_0  = (256 - ((u2 * 5) >> 1) + ((u3 * 3) >> 1)) << 6;
            int w_1  = ((u >> 1) + (u2 << 1) - ((u3 * 3) >> 1)) << 6;
            int w_2  = (-(u2 >> 1) + (u3 >> 1)) << 6;
            tbl.cubic_q14[p][0] = (short)w_m1;
            tbl.cubic_q14[p][1] = (short)w_0;
            tbl.cubic_q14[p][2] = (short)w_1;
            tbl.cubic_q14[p][3] = (short)w_2;
        }
        tbl.initialized = true;
    }
    return tbl;
}

class PitchShifterDSP {
public:
    static constexpr int kBufSize = 8192;
    static constexpr int kBufMask = kBufSize - 1;
    // 2048-sample grain (~46.4 ms at 44.1 kHz, power-of-two) for smoother vocal/polyphonic sustain
    static constexpr u32 kGrainMask = 0x07FFFFFFu; // (2048 << 16) - 1
    static constexpr u32 kHalfSpan  = (1024u << 16);

    void init(int sample_rate) {
        (void)sample_rate;
        (void)get_tables();
        for (int i = 0; i < kBufSize; ++i) {
            buf_l_[i] = 0;
            buf_r_[i] = 0;
        }
        write_idx_ = 0;
        phase_l_ = 0u;
        phase_r_ = 0u;
        wsola_off_l_[0] = wsola_off_l_[1] = 0;
        wsola_off_r_[0] = wsola_off_r_[1] = 0;
        last_half_l_ = 0;
        last_half_r_ = 0;
        env_fast_ = 0;
        env_slow_ = 0;
        transient_hold_ = 0;
        zoh_accum_q16_ = 0u;
        zoh_hold_l_ = 0;
        zoh_hold_r_ = 0;
        for (int i = 0; i < 4; ++i) {
            ssm_l_[i] = 0;
            ssm_r_[i] = 0;
        }
        for (int i = 0; i < 6; ++i) {
            svf_l_[i] = 0;
            svf_r_[i] = 0;
        }
    }

    void set_params(const Params& p) {
        params_ = p;
    }

    void process_block(int* left, int* right, int num_frames) {
        const PrecalcTables& tbl = get_tables();
        int total_ct = params_.pitch_st * 100 + params_.fine_ct;
        u32 pitch_ratio_q16 = cents_to_ratio_q16(total_ct);

        int half_detune = params_.detune_ct >> 1;
        u32 ratio_l_q16 = cents_to_ratio_q16(total_ct + half_detune);
        u32 ratio_r_q16 = cents_to_ratio_q16(total_ct - half_detune);

        int eff_formant_ct = params_.link_formant ? total_ct : (params_.formant_st * 100);
        int comp_ct = eff_formant_ct - total_ct;
        if (comp_ct < -1400) comp_ct = -1400;
        if (comp_ct > 1400) comp_ct = 1400;
        u32 comp_q16 = cents_to_ratio_q16(comp_ct);
        u32 sqrt_comp_q16 = cents_to_ratio_q16(comp_ct >> 1);
        u32 inv_sqrt_comp_q16 = cents_to_ratio_q16(-(comp_ct >> 1));

        bool is_vintage = (params_.mode == EngineMode::Vintage);
        u32 min_ratio = (pitch_ratio_q16 < 65536u) ? pitch_ratio_q16 : 65536u;
        u32 zoh_step_q16 = is_vintage ? ((38699u * min_ratio) >> 16) : 65536u;
        if (zoh_step_q16 < 9600u) zoh_step_q16 = 9600u;

        u32 ssm_alpha_q16 = is_vintage ? ((40600u * min_ratio) >> 16) : 65536u;
        if (ssm_alpha_q16 < 18000u) ssm_alpha_q16 = 18000u;
        if (ssm_alpha_q16 > 45000u) ssm_alpha_q16 = 45000u;

        u32 mix_q16 = pct_to_q16(params_.mix_pct);
        u32 dry_q16 = 65536u - mix_q16;

        if (total_ct == 0 && params_.detune_ct == 0 && !is_vintage) {
            if (comp_ct == 0) return;
            for (int i = 0; i < num_frames; ++i) {
                int dry_l = left[i];
                int dry_r = right[i];
                int wet_l = apply_svf_formant(dry_l, comp_q16, sqrt_comp_q16, inv_sqrt_comp_q16, svf_l_);
                int wet_r = apply_svf_formant(dry_r, comp_q16, sqrt_comp_q16, inv_sqrt_comp_q16, svf_r_);
                if (mix_q16 == 65536u) {
                    left[i] = wet_l;
                    right[i] = wet_r;
                } else if (mix_q16 > 0u) {
                    left[i] = add_held(scaled_q16(dry_l, dry_q16), scaled_q16(wet_l, mix_q16));
                    right[i] = add_held(scaled_q16(dry_r, dry_q16), scaled_q16(wet_r, mix_q16));
                }
            }
            return;
        }

        int rate_l = 65536 - (int)ratio_l_q16;
        int rate_r = 65536 - (int)ratio_r_q16;

        for (int i = 0; i < num_frames; ++i) {
            int dry_l = left[i];
            int dry_r = right[i];

            // 1. Transient detector (fast vs slow |x| envelope)
            int al = (dry_l < 0) ? -dry_l : dry_l;
            int ar = (dry_r < 0) ? -dry_r : dry_r;
            int peak = (al > ar) ? al : ar;
            env_fast_ += (peak - env_fast_) >> 4;
            env_slow_ += (peak - env_slow_) >> 9;
            if (!is_vintage && env_fast_ > (env_slow_ << 1) + 0x01000000) {
                transient_hold_ = 384;
            } else if (transient_hold_ > 0) {
                --transient_hold_;
            }
            bool is_transient = (!is_vintage) && (transient_hold_ > 0);

            int in_l = dry_l;
            int in_r = dry_r;
            if (is_vintage) {
                in_l = add_held(in_l, in_l >> 3);
                in_r = add_held(in_r, in_r >> 3);
            }
            buf_l_[write_idx_] = in_l;
            buf_r_[write_idx_] = in_r;
            write_idx_ = (write_idx_ + 1) & kBufMask;

            // 2. Two-stage WSOLA phase-aligned dual-grain pitch shifter
            int wet_l = read_wsola_grain(tbl, buf_l_, phase_l_, rate_l, wsola_off_l_, last_half_l_, is_vintage, is_transient);
            int wet_r = read_wsola_grain(tbl, buf_r_, phase_r_, rate_r, wsola_off_r_, last_half_r_, is_vintage, is_transient);

            // 3. 3-band resonant SVF formant shaping
            if (!is_vintage || !params_.link_formant) {
                if (comp_ct != 0) {
                    wet_l = apply_svf_formant(wet_l, comp_q16, sqrt_comp_q16, inv_sqrt_comp_q16, svf_l_);
                    wet_r = apply_svf_formant(wet_r, comp_q16, sqrt_comp_q16, inv_sqrt_comp_q16, svf_r_);
                }
            }

            // 4. Vintage SP-1200 stage
            if (is_vintage) {
                zoh_accum_q16_ += zoh_step_q16;
                if (zoh_accum_q16_ >= 65536u) {
                    zoh_accum_q16_ -= 65536u;
                    zoh_hold_l_ = wet_l & (int)0xFFF00000u;
                    zoh_hold_r_ = wet_r & (int)0xFFF00000u;
                }
                wet_l = run_ssm2044(zoh_hold_l_, ssm_alpha_q16, ssm_l_);
                wet_r = run_ssm2044(zoh_hold_r_, ssm_alpha_q16, ssm_r_);
            }

            if (mix_q16 == 65536u) {
                left[i] = wet_l;
                right[i] = wet_r;
            } else if (mix_q16 > 0u) {
                left[i] = add_held(scaled_q16(dry_l, dry_q16), scaled_q16(wet_l, mix_q16));
                right[i] = add_held(scaled_q16(dry_r, dry_q16), scaled_q16(wet_r, mix_q16));
            }
        }
    }

private:
    Params params_{};
    int buf_l_[kBufSize]{};
    int buf_r_[kBufSize]{};
    int write_idx_ = 0;
    u32 phase_l_ = 0u;
    u32 phase_r_ = 0u;
    int wsola_off_l_[2]{};
    int wsola_off_r_[2]{};
    int last_half_l_ = 0;
    int last_half_r_ = 0;
    int env_fast_ = 0;
    int env_slow_ = 0;
    int transient_hold_ = 0;
    u32 zoh_accum_q16_ = 0u;
    int zoh_hold_l_ = 0;
    int zoh_hold_r_ = 0;
    int ssm_l_[4]{};
    int ssm_r_[4]{};
    int svf_l_[6]{};
    int svf_r_[6]{};

    // Two-stage WSOLA search: coarse (-128..+128 step 8, 16 taps) then fine (-7..+7 step 1, 24 taps)
    int find_wsola_offset(const int* buf, int ref_delay, int cand_base_delay) const {
        int best_off = 0;
        int best_err = 0x7fffffff;
        int ref_d = ref_delay + 140;
        int cand_d = cand_base_delay + 140;

        for (int off = -128; off <= 128; off += 8) {
            int err = (off < 0 ? -off : off) >> 2;
            for (int t = 0; t < 64; t += 4) {
                int s_ref = buf[(write_idx_ - ref_d - 4 - t) & kBufMask] >> 18;
                int s_cand = buf[(write_idx_ - cand_d - off - 4 - t) & kBufMask] >> 18;
                int d = s_ref - s_cand;
                err += (d < 0) ? -d : d;
            }
            if (err < best_err) {
                best_err = err;
                best_off = off;
            }
        }

        int fine_center = best_off;
        best_err = 0x7fffffff;
        for (int off = fine_center - 7; off <= fine_center + 7; ++off) {
            int err = (off < 0 ? -off : off) >> 2;
            for (int t = 0; t < 48; t += 2) {
                int s_ref = buf[(write_idx_ - ref_d - 4 - t) & kBufMask] >> 18;
                int s_cand = buf[(write_idx_ - cand_d - off - 4 - t) & kBufMask] >> 18;
                int d = s_ref - s_cand;
                err += (d < 0) ? -d : d;
            }
            if (err < best_err) {
                best_err = err;
                best_off = off;
            }
        }
        return best_off;
    }

    int read_wsola_grain(
        const PrecalcTables& tbl, const int* buf, u32& phase, int rate, int off[2], int& last_half, bool is_vintage, bool is_transient
    ) const {
        phase = (u32)((int)phase + rate) & kGrainMask;

        u32 ph0 = phase;
        u32 ph1 = (phase + kHalfSpan) & kGrainMask;

        int cur_half = (ph0 >= kHalfSpan) ? 1 : 0;
        if (!is_vintage && cur_half != last_half) {
            int incoming = (rate >= 0) ? cur_half : (1 - cur_half);
            int outgoing = 1 - incoming;
            if (is_transient) {
                off[incoming] = 0;
            } else {
                int ref_d = (int)((incoming == 0 ? ph1 : ph0) >> 16) + off[outgoing];
                int base_d = (int)((incoming == 0 ? ph0 : ph1) >> 16);
                off[incoming] = find_wsola_offset(buf, ref_d, base_d);
            }
            last_half = cur_half;
        }

        int p0 = (int)((ph0 >> 19) & 255u); // 2048 >> 3 = 256
        u32 w0 = tbl.hann_q16[p0];
        u32 w1 = 65536u - w0;

        int s0 = read_tap_cubic(tbl, buf, ph0, off[0], is_vintage);
        int s1 = read_tap_cubic(tbl, buf, ph1, off[1], is_vintage);
        return add_held(scaled_q16(s0, w0), scaled_q16(s1, w1));
    }

    int read_tap_cubic(const PrecalcTables& tbl, const int* buf, u32 ph_q16, int wsola_off, bool nearest) const {
        int delay = (int)(ph_q16 >> 16) + wsola_off + 140;
        int i0 = (write_idx_ - delay - 4) & kBufMask;
        if (nearest) return buf[i0];

        int t = (int)((ph_q16 >> 8) & 255u);
        const short* k = tbl.cubic_q14[t];

        // 4-tap Catmull-Rom using precalculated Q14 kernel (4 multiplies + 3 adds)
        int ym1 = buf[(i0 + 1) & kBufMask] >> 15;
        int y0  = buf[i0] >> 15;
        int y1  = buf[(i0 - 1) & kBufMask] >> 15;
        int y2  = buf[(i0 - 2) & kBufMask] >> 15;

        int acc = ym1 * k[0] + y0 * k[1] + y1 * k[2] + y2 * k[3];
        int res = acc >> 14;
        if (res > 65535) res = 65535;
        if (res < -65536) res = -65536;
        return res << 15;
    }

    static int run_ssm2044(int in, u32 alpha_q16, int s[4]) {
        int fb = (s[3] >> 3) + (s[3] >> 4);
        int x = add_held(in, -fb);
        for (int p = 0; p < 4; ++p) {
            s[p] = add_held(s[p], scaled_q16(x - s[p], alpha_q16));
            x = s[p];
        }
        return s[3];
    }

    int apply_svf_formant(int x, u32 comp_q16, u32 sqrt_q16, u32 inv_sqrt_q16, int st[6]) const {
        int hp1 = add_held(x, -add_held(scaled_q16(st[1], 55706u), st[0]));
        st[1] = add_held(st[1], scaled_q16(hp1, 4653u));
        st[0] = add_held(st[0], scaled_q16(st[1], 4653u));
        int low = st[0];

        int hp2 = add_held(x, -add_held(scaled_q16(st[3], 49152u), st[2]));
        st[3] = add_held(st[3], scaled_q16(hp2, 13893u));
        st[2] = add_held(st[2], scaled_q16(st[3], 13893u));
        int mid = st[3];

        int hp3 = add_held(x, -add_held(scaled_q16(st[5], 55706u), st[4]));
        st[5] = add_held(st[5], scaled_q16(hp3, 27525u));
        st[4] = add_held(st[4], scaled_q16(st[5], 27525u));
        int high = hp3;

        int out_lo = scaled_sat_q16(low, inv_sqrt_q16);
        int out_mid = scaled_sat_q16(mid, comp_q16);
        int out_hi = scaled_sat_q16(high, sqrt_q16);
        return add_held(out_lo, add_held(out_mid, out_hi));
    }
};

} // namespace pitchshifter
