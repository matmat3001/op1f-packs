#pragma once

namespace otherside {

typedef unsigned int u32;

enum class SoloMode : int {
    Stereo = 0,
    LeftSolo = 1,
    RightSolo = 2,
    MidSolo = 3,
    SideSolo = 4,
    Count = 5
};

struct Params {
    SoloMode solo = SoloMode::Stereo;
    bool swap_lr = false;
    int mono_maker_hz = 0;    // 0 or 20..500
    int width_pct = 100;      // 0..400
};

static inline int add_held(int a, int b) {
    u32 s = (u32)a + (u32)b;
    u32 over = 0u - ((~((u32)a ^ (u32)b) & ((u32)a ^ s)) >> 31);
    u32 most = ((u32)a >> 31) + 0x7fffffffu;
    return (int)((s & ~over) | (most & over));
}

// x * g / 65536 for g in [0..65536], rounded toward 0
static inline int scaled_q16(int x, u32 g) {
    u32 sign = 0u - ((u32)x >> 31);
    u32 m = ((u32)x ^ sign) - sign;
    u32 p = (m >> 16) * g + (((m & 0xffffu) * g) >> 16);
    return (int)((p ^ sign) - sign);
}

// x * g / 65536 for g in [0..262144] (up to 4.0x), saturated to Q1.31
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

class OthersideDSP {
public:
    void init(int sample_rate) {
        (void)sample_rate;
        lp_state_ = 0;
        lp_alpha_q16_ = 0u;
    }

    void set_params(const Params& p) {
        params_ = p;

        // 1-pole LPF alpha = (2*pi*f/44100)/(1 + 2*pi*f/44100) * 65536 for f = 0, 10, ..., 500 Hz
        static const u32 MONO_ALPHA_Q16[51] = {
            0u, 93u, 186u, 279u, 372u, 464u, 557u, 649u, 741u, 833u, 925u,
            1016u, 1107u, 1198u, 1289u, 1380u, 1470u, 1560u, 1650u, 1740u, 1829u,
            1918u, 2007u, 2096u, 2185u, 2273u, 2361u, 2449u, 2536u, 2624u, 2711u,
            2798u, 2885u, 2971u, 3057u, 3143u, 3229u, 3315u, 3400u, 3485u, 3570u,
            3655u, 3739u, 3823u, 3907u, 3991u, 4074u, 4158u, 4241u, 4323u, 4406u
        };
        if (p.mono_maker_hz < 20) {
            lp_alpha_q16_ = 0u;
            lp_state_ = 0;
        } else {
            int idx = (p.mono_maker_hz * 103) >> 10; // approx / 10
            if (idx < 2) idx = 2;
            if (idx > 50) idx = 50;
            lp_alpha_q16_ = MONO_ALPHA_Q16[idx];
        }
    }

    void process_block(int* left, int* right, int num_frames) {
        int w_pct = params_.width_pct;
        if (w_pct < 0) w_pct = 0;
        if (w_pct > 400) w_pct = 400;
        u32 w_q16 = ((u32)w_pct * 671089u) >> 10;

        for (int i = 0; i < num_frames; ++i) {
            int l = left[i];
            int r = right[i];

            if (params_.swap_lr) {
                int tmp = l; l = r; r = tmp;
            }

            int mid = (l >> 1) + (r >> 1);
            int side = (l >> 1) - (r >> 1);

            if (lp_alpha_q16_ > 0u) {
                lp_state_ = add_held(lp_state_, scaled_q16(side - lp_state_, lp_alpha_q16_));
                side = add_held(side, -lp_state_);
            }

            if (w_q16 != 65536u) {
                side = scaled_sat_q16(side, w_q16);
            }

            int wet_l = 0;
            int wet_r = 0;
            switch (params_.solo) {
                case SoloMode::LeftSolo:
                    wet_l = l;
                    wet_r = l;
                    break;
                case SoloMode::RightSolo:
                    wet_l = r;
                    wet_r = r;
                    break;
                case SoloMode::MidSolo:
                    wet_l = mid;
                    wet_r = mid;
                    break;
                case SoloMode::SideSolo:
                    wet_l = side;
                    wet_r = (side == (int)0x80000000u) ? 0x7fffffff : -side;
                    break;
                case SoloMode::Stereo:
                default:
                    wet_l = add_held(mid, side);
                    wet_r = add_held(mid, (side == (int)0x80000000u) ? 0x7fffffff : -side);
                    break;
            }

            left[i] = wet_l;
            right[i] = wet_r;
        }
    }

private:
    Params params_{};
    u32 lp_alpha_q16_ = 0u;
    int lp_state_ = 0;
};

} // namespace otherside
