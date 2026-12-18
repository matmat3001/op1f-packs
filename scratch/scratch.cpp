#include "build_r6e_card.h"
#include "scratch_dsp.h"
#include "../op_font_34.h"
#include "../op_help_overlay.h"

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

extern "C" const Op1fCard op1f_card_scratch OP1F_NAMED("op1f_card_scratch");

enum {
    ASK_MEM       = 0,
    ASK_ENGINE    = 1,
    ASK_STAGE     = 2,
    FRAME_LEVEL_4 = 40,
    BLOCK_LEVEL_9 = 52
};

enum {
    P_SOURCE   = 0, // E1: Source (0..11 built-in, 12=CUSTOM)
    P_SWING    = 1, // E2: Swing index (0..10 -> 11 sweet spots)
    P_PITCH    = 2, // E3: Pitch (-12..+12 semitones)
    P_DELAY    = 3, // E4: Tape Delay mix (0..100%)
    P_SW_STYLE = 4, // Shift+E2: Swing style (0..4: FUNK, JAZZ, SAMBA, CUMBIA, BROKEN)
    P_DLY_TIME = 5  // Shift+E4: Delay time division (0..7)
};

static const int SWING_PCT[11] = { 0, 10, 20, 33, 40, 50, 60, 67, 75, 85, 100 };

// OP-1 Field OLED palette (RGB565)
static const u32 COL_BG      = OP1F_COLOUR(0x00, 0x00, 0x00);
static const u32 COL_WHITE   = OP1F_COLOUR(0xFF, 0xFF, 0xFF);
static const u32 COL_CREAM   = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
static const u32 COL_SILVER  = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
static const u32 COL_SLATE   = OP1F_COLOUR(0x68, 0x73, 0x7D);
static const u32 COL_DARK    = OP1F_COLOUR(0x23, 0x2D, 0x36);

static const u32 COL_E1      = OP1F_COLOUR(0x4A, 0x77, 0x9D);
static const u32 COL_E2      = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
static const u32 COL_E2_DARK = OP1F_COLOUR(0x28, 0x1E, 0x12);
static const u32 COL_E3      = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
static const u32 COL_E3_DARK = OP1F_COLOUR(0x26, 0x2A, 0x2E);
static const u32 COL_E4      = OP1F_COLOUR(0xE6, 0x2E, 0x1B);
static const u32 COL_E4_DARK = OP1F_COLOUR(0x36, 0x0A, 0x06);

static volatile u32 g_shown_where = 0;
static volatile u32 g_shown_how = 0;
static volatile u32 g_any_riding = 0;
static volatile u32 g_active_slot = 0;
static volatile u32 g_block_counter = 0;
static volatile u32 g_last_voice_block = 0;

static volatile u32 g_ui_sounding = 0;
static volatile u32 g_ui_pattern = 0;
static volatile u32 g_ui_pos_q15 = 0;
static volatile u32 g_ui_fader_q15 = 0;
static volatile u32 g_ui_samples_44k = 0;
static volatile u32 g_bubble_active = 0;
static volatile u32 g_bubble_pat = 0;
static volatile u32 g_bubble_start_sample = 0;
static volatile u32 g_voice_gen = 0;
static volatile u32 g_active_voice = 0xFFFFFFFFu;
static u32 g_prev_voice = 0xFFFFFFFFu;
static u32 g_begins_this_block = 0;
static volatile bool g_help_open = false;

static volatile int g_fx_delay = 0;
static volatile int g_fx_fb = 0;
static volatile int g_fx_time = 3;
static u32 g_stage_dirty = 0;
static u32 g_clear_pos = 0;
static scratch_dsp::StageState* g_stage_mem = nullptr;
static int g_stage_inited = 0;

enum {
    CAP_ARMED = 0,
    CAP_REC   = 1,
    CAP_READY = 2
};

static volatile u32 g_custom_cap_state = CAP_ARMED;
static volatile u32 g_custom_has_data = 0u;
static volatile int g_custom_len = scratch_dsp::CUSTOM_MAX_LEN;
static u32 g_custom_write_pos = 0u;
static u32 g_custom_quiet_cnt = 0u;
static int g_custom_peak = 0;
static int g_last_builtin_src = 0;

static u32 g_stood = 0;
static volatile int g_pending_reset_param = -1;
static volatile int g_pending_cycle_param = -1;
static volatile int g_pending_e1_click = 0;
static int g_turn_accum[4] = { 0, 0, 0, 0 };
static volatile int g_pending_turn[4] = { 0, 0, 0, 0 };
static volatile int g_pending_turn_shift[4] = { 0, 0, 0, 0 };

// Extract pitch class 0..11 (C..B) from Op1fVoiceBlock::step without float or division.
static int note_pc_from_step(u32 step) {
    if (step == 0u) return 0;
    while (step < 12377242u)  step <<= 1;
    while (step >= 24754484u) step >>= 1;
    if (step < 13113241u) return 0;
    if (step < 13892989u) return 1;
    if (step < 14719130u) return 2;
    if (step < 15594366u) return 3;
    if (step < 16521646u) return 4;
    if (step < 17504065u) return 5;
    if (step < 18544903u) return 6;
    if (step < 19647625u) return 7;
    if (step < 20815925u) return 8;
    if (step < 22053689u) return 9;
    if (step < 23364998u) return 10;
    return 11;
}

// ---- Audio callbacks ----

extern "C" void scratch_render(const Op1fVoiceBlock* now) OP1F_NAMED("scratch_render");
extern "C" void scratch_render(const Op1fVoiceBlock* now) {
    int* out = now->out;
    scratch_dsp::VoiceState* v = (scratch_dsp::VoiceState*)now->state;
    if (now->bytes < (u32)BLOCK_LEVEL_9 || !v) {
        for (u32 k = 0; k < now->frames; ++k) out[k] = 0;
        return;
    }

    const int* vals = now->values;
    int src = vals[P_SOURCE];
    if (src < 0) src = 0;
    if (src > scratch_samples::NUM_SOURCES) src = scratch_samples::NUM_SOURCES;

    int sw_idx = vals[P_SWING];
    if (sw_idx < 0) sw_idx = 0;
    if (sw_idx > 10) sw_idx = 10;
    int swing_pct = SWING_PCT[sw_idx];

    int pitch_st = vals[P_PITCH];
    if (pitch_st < -12) pitch_st = -12;
    if (pitch_st > 12) pitch_st = 12;

    int dly = vals[P_DELAY];
    if (dly < 0) dly = 0;
    if (dly > 100) dly = 100;
    g_fx_delay = dly;
    int fb = (dly <= 0) ? 0 : (15 + ((dly * 45 * 655 + 32768) >> 16));
    if (fb > 65) fb = 65;
    g_fx_fb = fb;

    int sw_style = 0; // FUNK only

    int cut_mode = 1; // SHARP

    int dly_time = vals[P_DLY_TIME];
    if (dly_time < 0) dly_time = 0;
    if (dly_time > 7) dly_time = 7;
    g_fx_time = dly_time;

    int pc = note_pc_from_step(now->step);
    int pat = (pc >= 5) ? (pc - 5) : (pc + 7); // Map starting on F (OP-1f keybed)

    g_last_voice_block = g_block_counter;
    g_any_riding = 1u;
    g_active_slot = now->slot & 7u;

    // Detect start of a new audio block (voices render 0..5 sequentially)
    if (now->voice <= g_prev_voice) {
        g_begins_this_block = 0u;
    }
    g_prev_voice = now->voice;

    uint32_t render_gen = (uint32_t)g_voice_gen;
    if (now->events & 1u) {
        if (g_begins_this_block == 0u) {
            g_begins_this_block = 1u;
            ++g_voice_gen;
            render_gen = (uint32_t)g_voice_gen;
            g_active_voice = now->voice;
            g_bubble_active = 1u;
            g_bubble_pat = (u32)pat;
            g_bubble_start_sample = g_ui_samples_44k;
        } else {
            // Unison/chord: only allow the first triggered voice in this block to sound
            render_gen = 0u;
        }
    }

    scratch_dsp::render_voice(
        v, out, now->frames, now->events, now->period,
        src, swing_pct, sw_style, pitch_st, cut_mode, pat,
        render_gen, g_stage_mem ? g_stage_mem->custom_buf : nullptr, (int)g_custom_len
    );

    if (now->voice == g_active_voice) {
        g_ui_sounding = v->sounding ? 1u : 0u;
        if (v->sounding) {
            if (v->pattern != g_bubble_pat) {
                g_bubble_active = 1u;
                g_bubble_pat = v->pattern;
                g_bubble_start_sample = g_ui_samples_44k;
            }
            g_ui_pattern = v->pattern;
            g_ui_pos_q15 = v->ui_pos_q15;
            g_ui_fader_q15 = v->ui_fader_q15;
        } else {
            g_ui_fader_q15 = 0u;
        }
    }
}

extern "C" void scratch_reset(unsigned slot, unsigned voice, void* state) OP1F_NAMED("scratch_reset");
extern "C" void scratch_reset(unsigned slot, unsigned voice, void* state) {
    (void)slot;
    (void)voice;
    if (!state) return;
    u32* words = (u32*)state;
    for (u32 i = 0; i < sizeof(scratch_dsp::VoiceState) / 4u; ++i) words[i] = 0;
}

static void clear_stage_step(scratch_dsp::StageState* s) {
    if (!s) return;
    if (g_clear_pos == 0u) {
        s->fb_lp_l = 0; s->fb_lp_r = 0;
        s->fb_hp_l = 0; s->fb_hp_r = 0;
        s->fb_prev_l = 0; s->fb_prev_r = 0;
    }
    u32 end = g_clear_pos + 2048u;
    if (end > scratch_dsp::DLY_LEN) end = scratch_dsp::DLY_LEN;
    for (u32 i = g_clear_pos; i < end; ++i) {
        s->dly_l[i] = 0;
        s->dly_r[i] = 0;
    }
    g_clear_pos = end;
    if (g_clear_pos >= scratch_dsp::DLY_LEN) {
        g_clear_pos = 0u;
        g_stage_dirty = 0u;
    }
}

extern "C" void scratch_stage(const Op1fBlock* now) OP1F_NAMED("scratch_stage");
extern "C" void scratch_stage(const Op1fBlock* now) {
    if (!now) return;

    if (!g_stage_mem) {
        g_stage_mem = (scratch_dsp::StageState*)op1f_memory(&op1f_card_scratch, ASK_MEM);
        if (!g_stage_mem) return;
    }
    if (!g_stage_inited) {
        scratch_dsp::reset_stage(g_stage_mem);
        for (u32 i = 0; i < (u32)scratch_dsp::CUSTOM_MAX_LEN; ++i) {
            g_stage_mem->custom_buf[i] = 0;
        }
        g_stage_inited = 1;
    }

    if (now->host == 1u) { // Drum Sampler audio capture (pass-through untouched)
        u32 cap = g_custom_cap_state;
        if (cap == CAP_READY) return;
        u32 start_idx = 0u;
        if (cap == CAP_ARMED) {
            bool hit = false;
            for (u32 i = 0; i < now->frames; ++i) {
                int m = ((now->left[i] >> 16) + (now->right[i] >> 16)) >> 1;
                if (m > 512 || m < -512) {
                    hit = true;
                    start_idx = i;
                    break;
                }
            }
            if (!hit) return;
            g_custom_cap_state = CAP_REC;
            g_custom_write_pos = 0u;
            g_custom_quiet_cnt = 0u;
            g_custom_peak = 0;
            cap = CAP_REC;
        }
        if (cap == CAP_REC) {
            bool done = false;
            u32 rec_len = 0u;
            for (u32 i = start_idx; i < now->frames; ++i) {
                int m = ((now->left[i] >> 16) + (now->right[i] >> 16)) >> 1;
                if (m > 32767) m = 32767;
                if (m < -32768) m = -32768;
                g_stage_mem->custom_buf[g_custom_write_pos++] = (int16_t)m;
                int am = (m < 0) ? -m : m;
                if (am > g_custom_peak) g_custom_peak = am;
                if (am < 128) ++g_custom_quiet_cnt;
                else          g_custom_quiet_cnt = 0u;

                if (g_custom_write_pos >= (u32)scratch_dsp::CUSTOM_MAX_LEN) {
                    rec_len = (u32)scratch_dsp::CUSTOM_MAX_LEN;
                    done = true;
                    break;
                }
                // Stop automatically after 50ms of silence (once at least 50ms captured)
                if (g_custom_write_pos >= 2205u && g_custom_quiet_cnt >= 2205u) {
                    rec_len = g_custom_write_pos - 2205u + 256u;
                    if (rec_len < 512u) rec_len = 512u;
                    done = true;
                    break;
                }
            }
            if (done) {
                // 32-sample linear fade-out at tail
                for (u32 f = 0; f < 32u; ++f) {
                    u32 idx = rec_len - 32u + f;
                    int s_val = g_stage_mem->custom_buf[idx];
                    g_stage_mem->custom_buf[idx] = (int16_t)((s_val * (int)(31u - f)) >> 5);
                }
                // Peak normalization to <= 29000 via 12-iteration binary search (zero float, zero division)
                if (g_custom_peak > 64 && g_custom_peak < 29000) {
                    int lo = 4096;
                    int hi = 262144;
                    for (int it = 0; it < 12; ++it) {
                        int mid = (lo + hi) >> 1;
                        if (((g_custom_peak * mid) >> 12) <= 29000) lo = mid;
                        else hi = mid;
                    }
                    if (lo > 4096) {
                        for (u32 j = 0; j < rec_len; ++j) {
                            int v = ((int)g_stage_mem->custom_buf[j] * lo) >> 12;
                            if (v > 32767) v = 32767;
                            if (v < -32768) v = -32768;
                            g_stage_mem->custom_buf[j] = (int16_t)v;
                        }
                    }
                }
                g_custom_len = (int)rec_len;
                g_custom_has_data = 1u;
                g_custom_cap_state = CAP_READY;
            }
        }
        return;
    }

    if (now->host != 0u) return; // Synth instrument only
    ++g_block_counter;
    g_ui_samples_44k += now->frames;

    u32 age = g_block_counter - g_last_voice_block;
    u32 dry_energy = 0u;
    for (u32 i = 0; i < now->frames; i += 4u) {
        int sl = now->left[i] >> 16;
        int sr = now->right[i] >> 16;
        dry_energy += (u32)(sl < 0 ? -sl : sl) + (u32)(sr < 0 ? -sr : sr);
    }
    if ((!g_any_riding && age > 4u) || (age > 16u && dry_energy > 128u)) {
        g_stage_mem->wet_peak = 0u;
        g_stage_mem->tail_energy = 0u;
        if (g_stage_dirty) {
            clear_stage_step(g_stage_mem);
        }
        return;
    }
    g_stage_dirty = 1u;
    g_clear_pos = 0u;

    scratch_dsp::process_stage(
        g_stage_mem, now->left, now->right, now->frames, now->period,
        g_fx_delay, g_fx_fb, g_fx_time
    );
}

// ---- UI & Input ----

extern "C" void scratch_shown(unsigned where, unsigned how) OP1F_NAMED("scratch_shown");
extern "C" void scratch_shown(unsigned where, unsigned how) {
    g_shown_where = where;
    g_shown_how = how;
}

static void put_int(char* out, int n) {
    int at = 0;
    if (n < 0) { out[at++] = '-'; n = -n; }
    char digits[12];
    int d = 0;
    u32 u = (u32)n;
    do {
        u32 tens = 0;
        while (u >= 10u) { u -= 10u; ++tens; }
        digits[d++] = (char)('0' + u);
        u = tens;
    } while (u && d < 11);
    while (d > 0) out[at++] = digits[--d];
    out[at] = 0;
}

static void put_signed_int(char* out, int n) {
    if (n > 0) {
        out[0] = '+';
        put_int(out + 1, n);
    } else {
        put_int(out, n);
    }
}

static void draw_txt(void* canvas, int x, int y, const char* txt, u32 col, int h, int gap, int stroke) {
    op_font_34::paint_aa(canvas, x, y, txt, col, h, gap, stroke, op1f_paint_mask);
}

static void draw_txt_right(void* canvas, int rx, int y, const char* txt, u32 col, int h, int gap, int stroke) {
    int w = op_font_34::measure(txt, h, gap);
    op_font_34::paint_aa(canvas, rx - w, y, txt, col, h, gap, stroke, op1f_paint_mask);
}

static void draw_txt_center(void* canvas, int cx, int y, const char* txt, u32 col, int h, int gap, int stroke) {
    int w = op_font_34::measure(txt, h, gap);
    op_font_34::paint_aa(canvas, cx - (w >> 1), y, txt, col, h, gap, stroke, op1f_paint_mask);
}

static u32 isqrt32(u32 n) {
    u32 x = n;
    u32 c = 0u;
    u32 d = 1u << 30;
    while (d > n) d >>= 2;
    while (d != 0u) {
        if (x >= c + d) {
            x -= c + d;
            c = (c >> 1) + d;
        } else {
            c >>= 1;
        }
        d >>= 2;
    }
    return c;
}

static inline int iabs_val(int v) { return v < 0 ? -v : v; }
static inline int imin_val(int a, int b) { return a < b ? a : b; }
static inline int imax_val(int a, int b) { return a > b ? a : b; }

static inline u8 cov_from_sd_q4(int d_q4) {
    int c = 128 - (d_q4 << 4);
    if (c <= 0) return 0;
    if (c >= 255) return 255;
    return (u8)c;
}

static inline int sd_circle_q4(int px, int py, int cx, int cy, int r) {
    int dx = px - cx;
    int dy = py - cy;
    return (int)isqrt32((u32)(dx * dx + dy * dy)) - r;
}

static int sd_capsule_q4(int px, int py, int ax, int ay, int bx, int by, int r) {
    int minx = (ax < bx ? ax : bx) - r - 96;
    int maxx = (ax > bx ? ax : bx) + r + 96;
    if (px < minx || px > maxx) return 256;
    int miny = (ay < by ? ay : by) - r - 96;
    int maxy = (ay > by ? ay : by) + r + 96;
    if (py < miny || py > maxy) return 256;
    int vx = bx - ax;
    int vy = by - ay;
    int wx = px - ax;
    int wy = py - ay;
    int vv = vx * vx + vy * vy;
    int t_q8 = 0;
    if (vv > 0) {
        int dot = wx * vx + wy * vy;
        if (dot <= 0) {
            t_q8 = 0;
        } else if (dot >= vv) {
            t_q8 = 256;
        } else {
            int lo = 0, hi = 256;
            for (int it = 0; it < 8; ++it) {
                int mid = (lo + hi) >> 1;
                if (((mid * vv) >> 8) <= dot) lo = mid;
                else hi = mid;
            }
            t_q8 = lo;
        }
    }
    int dx = wx - ((vx * t_q8) >> 8);
    int dy = wy - ((vy * t_q8) >> 8);
    return (int)isqrt32((u32)(dx * dx + dy * dy)) - r;
}

static int sd_round_box_q4(int px, int py, int cx, int cy, int hx, int hy, int r) {
    int dx = iabs_val(px - cx) - (hx - r);
    int dy = iabs_val(py - cy) - (hy - r);
    int ox = dx > 0 ? dx : 0;
    int oy = dy > 0 ? dy : 0;
    int inside = dx > dy ? dx : dy;
    if (inside > 0) inside = 0;
    return (int)isqrt32((u32)(ox * ox + oy * oy)) + inside - r;
}

// Smooth union with k = 64 Q4 units (4.0px): zero division
static inline int smin64_q4(int a, int b) {
    int d = a - b;
    if (d < 0) d = -d;
    int m = a < b ? a : b;
    if (d >= 64) return m;
    int h = 64 - d;
    return m - ((h * h) >> 8);
}

// Smooth union with k = 32 Q4 units (2.0px): zero division
static inline int smin32_q4(int a, int b) {
    int d = a - b;
    if (d < 0) d = -d;
    int m = a < b ? a : b;
    if (d >= 32) return m;
    int h = 32 - d;
    return m - ((h * h) >> 7);
}

static u8 g_aa_row[224];
static u8 g_sdf_fill[160 * 144];
static u8 g_sdf_ring[160 * 144];

// Pre-rendered UI caches for fluid Blackfin BF707 frame rates
static u8  g_mask_sheen[191 * 191];
static u8  g_mask_groove[191 * 191];
static u8  g_mask_ring[171 * 171];
static u16 g_label_r_q4[63 * 63];
static u8  g_hand_fill[85 * 115];
static u8  g_hand_ring[85 * 115];
static u8  g_fhand_fill[73 * 77];
static u8  g_fhand_ring[73 * 77];
static u8  g_bubble_mask[160 * 64];
static int g_gfx_inited = 0;
static int g_cached_crab_splay = -1;
static int g_cached_bubble_pat = -1;
static int g_cached_bubble_bx0 = 0;
static int g_cached_bubble_by0 = 0;
static int g_cached_bubble_w = 0;
static int g_cached_bubble_h = 0;

static void composite_capsule_to_buf(u8* buf, int bw, int bh, int x0, int y0, int x1, int y1, int half_w_q4) {
    int pad = (half_w_q4 >> 4) + 3;
    int bx0 = imax_val(0, imin_val(x0, x1) - pad);
    int by0 = imax_val(0, imin_val(y0, y1) - pad);
    int bx1 = imin_val(bw - 1, imax_val(x0, x1) + pad);
    int by1 = imin_val(bh - 1, imax_val(y0, y1) + pad);
    int ax_q4 = (x0 << 4) + 8;
    int ay_q4 = (y0 << 4) + 8;
    int bx_q4 = (x1 << 4) + 8;
    int by_q4 = (y1 << 4) + 8;
    for (int y = by0; y <= by1; ++y) {
        int py_q4 = (y << 4) + 8;
        u8* row = &buf[y * bw];
        for (int x = bx0; x <= bx1; ++x) {
            int px_q4 = (x << 4) + 8;
            u8 c = cov_from_sd_q4(sd_capsule_q4(px_q4, py_q4, ax_q4, ay_q4, bx_q4, by_q4, half_w_q4));
            if (c > row[x]) row[x] = c;
        }
    }
}

static void composite_round_box_to_buf(u8* buf, int bw, int bh, int cx, int cy, int hx_q4, int hy_q4, int r_q4) {
    int px_pad = (hx_q4 >> 4) + 2;
    int py_pad = (hy_q4 >> 4) + 2;
    int bx0 = imax_val(0, cx - px_pad);
    int by0 = imax_val(0, cy - py_pad);
    int bx1 = imin_val(bw - 1, cx + px_pad);
    int by1 = imin_val(bh - 1, cy + py_pad);
    int cx_q4 = (cx << 4) + 8;
    int cy_q4 = (cy << 4) + 8;
    for (int y = by0; y <= by1; ++y) {
        int py_q4 = (y << 4) + 8;
        u8* row = &buf[y * bw];
        for (int x = bx0; x <= bx1; ++x) {
            int px_q4 = (x << 4) + 8;
            u8 c = cov_from_sd_q4(sd_round_box_q4(px_q4, py_q4, cx_q4, cy_q4, hx_q4, hy_q4, r_q4));
            if (c > row[x]) row[x] = c;
        }
    }
}

static void bake_fhand_cache(int crab_splay) {
    constexpr int W = 73;
    constexpr int H = 77;
    constexpr int cap_local = 26;
    constexpr int fy_local = 18;
    int f_hx = cap_local + 8;
    int f_hy = fy_local + 18;
    int fhx_q4 = (f_hx << 4) + 8;
    int fhy_q4 = (f_hy << 4) + 8;
    int cap_q4 = (cap_local << 4) + 8;
    int fy_q4  = (fy_local << 4) + 8;
    int splay_q4 = crab_splay << 4;

    for (int ry = 0; ry < H; ++ry) {
        int py_q4 = (ry << 4) + 8;
        u8* dfill = &g_fhand_fill[ry * W];
        u8* dring = &g_fhand_ring[ry * W];
        for (int rx = 0; rx < W; ++rx) {
            int px_q4 = (rx << 4) + 8;
            int d = sd_round_box_q4(px_q4, py_q4, fhx_q4 + 35, fhy_q4 + 60, 265, 192, 168);
            d = smin32_q4(d, sd_round_box_q4(px_q4, py_q4, fhx_q4 + 95, fhy_q4 + 265, 192, 142, 120));
            d = smin32_q4(d, sd_capsule_q4(px_q4, py_q4, fhx_q4 - 168, fhy_q4 + 25, cap_q4 - 125, fy_q4 + 20, 72));
            d = smin32_q4(d, sd_capsule_q4(px_q4, py_q4, fhx_q4 - 35,  fhy_q4 - 72, cap_q4 + 90, fy_q4 - 2, 72));
            d = smin32_q4(d, sd_capsule_q4(px_q4, py_q4, fhx_q4 + 95,  fhy_q4 - 35, cap_q4 + 210 + splay_q4, fy_q4 + 70, 68));
            d = smin32_q4(d, sd_capsule_q4(px_q4, py_q4, fhx_q4 + 205, fhy_q4 + 35, cap_q4 + 315 + (splay_q4 >> 1), fy_q4 + 140, 62));
            dfill[rx] = cov_from_sd_q4(d);
            dring[rx] = cov_from_sd_q4(iabs_val(d) - 14);
        }
    }
    composite_capsule_to_buf(g_fhand_ring, W, H, f_hx + 2,  f_hy - 4, cap_local + 10 + (crab_splay >> 1), fy_local + 2, 12);
    composite_capsule_to_buf(g_fhand_ring, W, H, f_hx + 10, f_hy + 1, cap_local + 18 + (crab_splay >> 1), fy_local + 8, 12);
    composite_round_box_to_buf(g_fhand_ring, W, H, cap_local - 8, fy_local + 1, 30, 30, 18);
    composite_round_box_to_buf(g_fhand_ring, W, H, cap_local + 6, fy_local - 1, 30, 30, 18);
    composite_round_box_to_buf(g_fhand_ring, W, H, cap_local + 14 + crab_splay, fy_local + 4, 30, 30, 18);
    composite_round_box_to_buf(g_fhand_ring, W, H, cap_local + 20 + (crab_splay >> 1), fy_local + 9, 28, 28, 18);
    g_cached_crab_splay = crab_splay;
}

static void init_gfx_caches() {
    constexpr int R = 94;
    constexpr int span = 191;
    // 1. Sheen (191x191) & Grooves (191x191)
    static const int GROOVE_R[7]  = { 93, 88, 76, 64, 54, 44, 35 };
    static const int GROOVE_LO[7] = { 91*91, 86*86, 74*74, 62*62, 52*52, 42*42, 33*33 };
    static const int GROOVE_HI[7] = { 95*95, 90*90, 78*78, 66*66, 56*56, 46*46, 37*37 };
    for (int ry = 0; ry < span; ++ry) {
        int dy = ry - (R + 1);
        for (int rx = 0; rx < span; ++rx) {
            int dx = rx - (R + 1);
            int r2 = dx * dx + dy * dy;
            int idx = ry * span + rx;

            // Sheen
            u8 sc = 0;
            if (r2 >= 31 * 31 && r2 <= (R - 1) * (R - 1)) {
                int p_perp = iabs_val(dx * 10 - dy * 12);
                int p_par  = iabs_val(dx * 12 + dy * 10);
                int wedge_d = p_perp - ((p_par * 38) >> 7);
                if (wedge_d <= 16) {
                    int c = (wedge_d <= -16) ? 255 : (128 - (wedge_d << 3));
                    if (r2 < 34 * 34 || r2 > (R - 3) * (R - 3)) {
                        int r_q4 = (int)isqrt32((u32)(r2 << 8));
                        int outer_c = cov_from_sd_q4(r_q4 - ((R - 2) << 4));
                        int inner_c = cov_from_sd_q4((33 << 4) - r_q4);
                        c = imin_val(c, imin_val(outer_c, inner_c));
                    }
                    if (c > 0) sc = (u8)c;
                }
            }
            g_mask_sheen[idx] = sc;

            // Grooves
            u8 gc = 0;
            if (r2 >= 33 * 33 && r2 <= (R + 1) * (R + 1)) {
                bool near_g = false;
                for (int g = 0; g < 7; ++g) {
                    if (r2 >= GROOVE_LO[g] && r2 <= GROOVE_HI[g]) { near_g = true; break; }
                }
                if (near_g) {
                    int r_q4 = (int)isqrt32((u32)(r2 << 8));
                    int best_d = 1000;
                    for (int g = 0; g < 7; ++g) {
                        int gd = iabs_val(r_q4 - (GROOVE_R[g] << 4)) - 6;
                        if (gd < best_d) best_d = gd;
                    }
                    gc = cov_from_sd_q4(best_d);
                }
            }
            g_mask_groove[idx] = gc;
        }
    }

    // 2. Gold cue ring (r=82, 171x171)
    constexpr int rspan = 171;
    for (int ry = 0; ry < rspan; ++ry) {
        int dy = ry - 85;
        for (int rx = 0; rx < rspan; ++rx) {
            int dx = rx - 85;
            int r2 = dx * dx + dy * dy;
            u8 rc = 0;
            if (r2 >= 80 * 80 && r2 <= 85 * 85) {
                int r_q4 = (int)isqrt32((u32)(r2 << 8));
                rc = cov_from_sd_q4(iabs_val(r_q4 - (82 << 4)) - 14);
            }
            g_mask_ring[ry * rspan + rx] = rc;
        }
    }

    // 3. Center label radius LUT (63x63)
    constexpr int LR = 30;
    constexpr int lspan = 63;
    for (int ry = 0; ry < lspan; ++ry) {
        int dy = ry - (LR + 1);
        for (int rx = 0; rx < lspan; ++rx) {
            int dx = rx - (LR + 1);
            g_label_r_q4[ry * lspan + rx] = (u16)isqrt32((u32)((dx * dx + dy * dy) << 8));
        }
    }

    // 4. Record Hand (85x115)
    constexpr int HW = 85;
    constexpr int HH = 115;
    constexpr int hx_local = 40;
    constexpr int hy_local = 62;
    int hx_q4 = (hx_local << 4) + 8;
    int hy_q4 = (hy_local << 4) + 8;
    for (int ry = 0; ry < HH; ++ry) {
        int py_q4 = (ry << 4) + 8;
        u8* dfill = &g_hand_fill[ry * HW];
        u8* dring = &g_hand_ring[ry * HW];
        for (int rx = 0; rx < HW; ++rx) {
            int px_q4 = (rx << 4) + 8;
            int d = sd_round_box_q4(px_q4, py_q4, hx_q4 - 24, hy_q4 + 70, 336, 300, 260);
            d = smin64_q4(d, sd_round_box_q4(px_q4, py_q4, hx_q4 - 24, hy_q4 + 425, 250, 190, 160));
            d = smin64_q4(d, sd_capsule_q4(px_q4, py_q4, hx_q4 - 300, hy_q4 - 45,  hx_q4 - 310, hy_q4 - 480, 85));
            d = smin64_q4(d, sd_capsule_q4(px_q4, py_q4, hx_q4 - 120, hy_q4 - 90,  hx_q4 - 125, hy_q4 - 670, 90));
            d = smin64_q4(d, sd_capsule_q4(px_q4, py_q4, hx_q4 + 65,  hy_q4 - 115, hx_q4 + 65,  hy_q4 - 740, 92));
            d = smin64_q4(d, sd_capsule_q4(px_q4, py_q4, hx_q4 + 250, hy_q4 - 90,  hx_q4 + 255, hy_q4 - 645, 90));
            d = smin64_q4(d, sd_capsule_q4(px_q4, py_q4, hx_q4 + 260, hy_q4 + 215, hx_q4 + 465, hy_q4 - 95,  92));
            dfill[rx] = cov_from_sd_q4(d);
            dring[rx] = cov_from_sd_q4(iabs_val(d) - 14);
        }
    }
    composite_capsule_to_buf(g_hand_ring, HW, HH, hx_local - 14, hy_local - 8,  hx_local - 14, hy_local - 28, 13);
    composite_capsule_to_buf(g_hand_ring, HW, HH, hx_local - 1,  hy_local - 9,  hx_local - 1,  hy_local - 39, 13);
    composite_capsule_to_buf(g_hand_ring, HW, HH, hx_local + 10, hy_local - 8,  hx_local + 10, hy_local - 38, 13);
    composite_capsule_to_buf(g_hand_ring, HW, HH, hx_local + 20, hy_local + 6,  hx_local + 20, hy_local - 8,  13);
    composite_round_box_to_buf(g_hand_ring, HW, HH, hx_local - 19, hy_local - 30, 38, 30, 20);
    composite_round_box_to_buf(g_hand_ring, HW, HH, hx_local - 8,  hy_local - 42, 40, 32, 22);
    composite_round_box_to_buf(g_hand_ring, HW, HH, hx_local + 4,  hy_local - 46, 40, 32, 22);
    composite_round_box_to_buf(g_hand_ring, HW, HH, hx_local + 16, hy_local - 40, 40, 32, 22);
    composite_round_box_to_buf(g_hand_ring, HW, HH, hx_local + 29, hy_local - 6,  32, 32, 20);

    // 5. Crossfader Hand (default pose)
    bake_fhand_cache(0);

    g_gfx_inited = 1;
}

static inline u32 scale_col(u32 col, int fade_q8) {
    if (fade_q8 <= 0) return 0u;
    if (fade_q8 >= 255) return col;
    u32 r = (((col >> 11) & 31u) * (u32)fade_q8) >> 8;
    u32 g = (((col >> 5)  & 63u) * (u32)fade_q8) >> 8;
    u32 b = (( col        & 31u) * (u32)fade_q8) >> 8;
    return (r << 11) | (g << 5) | b;
}

static void aa_capsule_line(void* canvas, int x0, int y0, int x1, int y1, int half_w_q4, u32 col) {
    int pad = (half_w_q4 >> 4) + 3;
    int bx0 = imax_val(0, imin_val(x0, x1) - pad);
    int by0 = imax_val(0, imin_val(y0, y1) - pad);
    int bx1 = imin_val(479, imax_val(x0, x1) + pad);
    int by1 = imin_val(223, imax_val(y0, y1) + pad);
    int w = bx1 - bx0 + 1;
    int h = by1 - by0 + 1;
    if (w <= 0 || h <= 0 || w > 160 || h > 144) return;

    int ax_q4 = (x0 << 4) + 8;
    int ay_q4 = (y0 << 4) + 8;
    int bx_q4 = (x1 << 4) + 8;
    int by_q4 = (y1 << 4) + 8;
    for (int ry = 0; ry < h; ++ry) {
        int py_q4 = ((by0 + ry) << 4) + 8;
        u8* dst = &g_sdf_fill[ry * w];
        for (int rx = 0; rx < w; ++rx) {
            int px_q4 = ((bx0 + rx) << 4) + 8;
            dst[rx] = cov_from_sd_q4(sd_capsule_q4(px_q4, py_q4, ax_q4, ay_q4, bx_q4, by_q4, half_w_q4));
        }
    }
    op1f_paint_mask(canvas, bx0, by0, w, h, g_sdf_fill, w, col);
}

static void aa_disc(void* canvas, int cx, int cy, int r_q4, u32 col) {
    int pad = (r_q4 >> 4) + 2;
    int bx0 = imax_val(0, cx - pad);
    int by0 = imax_val(0, cy - pad);
    int bx1 = imin_val(479, cx + pad);
    int by1 = imin_val(223, cy + pad);
    int w = bx1 - bx0 + 1;
    int h = by1 - by0 + 1;
    if (w <= 0 || h <= 0 || w > 160 || h > 144) return;

    int cx_q4 = (cx << 4) + 8;
    int cy_q4 = (cy << 4) + 8;
    for (int ry = 0; ry < h; ++ry) {
        int py_q4 = ((by0 + ry) << 4) + 8;
        u8* dst = &g_sdf_fill[ry * w];
        for (int rx = 0; rx < w; ++rx) {
            int px_q4 = ((bx0 + rx) << 4) + 8;
            dst[rx] = cov_from_sd_q4(sd_circle_q4(px_q4, py_q4, cx_q4, cy_q4, r_q4));
        }
    }
    op1f_paint_mask(canvas, bx0, by0, w, h, g_sdf_fill, w, col);
}

static void aa_round_box(void* canvas, int cx, int cy, int hx_q4, int hy_q4, int r_q4, u32 col) {
    int px_pad = (hx_q4 >> 4) + 2;
    int py_pad = (hy_q4 >> 4) + 2;
    int bx0 = imax_val(0, cx - px_pad);
    int by0 = imax_val(0, cy - py_pad);
    int bx1 = imin_val(479, cx + px_pad);
    int by1 = imin_val(223, cy + py_pad);
    int w = bx1 - bx0 + 1;
    int h = by1 - by0 + 1;
    if (w <= 0 || h <= 0 || w > 160 || h > 144) return;

    int cx_q4 = (cx << 4) + 8;
    int cy_q4 = (cy << 4) + 8;
    for (int ry = 0; ry < h; ++ry) {
        int py_q4 = ((by0 + ry) << 4) + 8;
        u8* dst = &g_sdf_fill[ry * w];
        for (int rx = 0; rx < w; ++rx) {
            int px_q4 = ((bx0 + rx) << 4) + 8;
            dst[rx] = cov_from_sd_q4(sd_round_box_q4(px_q4, py_q4, cx_q4, cy_q4, hx_q4, hy_q4, r_q4));
        }
    }
    op1f_paint_mask(canvas, bx0, by0, w, h, g_sdf_fill, w, col);
}

static void draw_turntable(void* canvas, int cx, int cy, u32 pos_q15, u32 fader_q15, int pat, bool sounding, int hand_fade_q8) {
    if (!g_gfx_inited) init_gfx_caches();

    // Palette tuned to OP-1 Field turntable aesthetic
    constexpr u32 COL_VINYL  = OP1F_COLOUR(0x16, 0x1A, 0x20);
    constexpr u32 COL_SHEEN  = OP1F_COLOUR(0x27, 0x2D, 0x35);
    constexpr u32 COL_GROOVE = OP1F_COLOUR(0x36, 0x3E, 0x48);
    constexpr u32 COL_GOLD   = OP1F_COLOUR(0xD2, 0xA8, 0x5E);
    constexpr u32 COL_ARM_SH = OP1F_COLOUR(0x52, 0x5A, 0x64);

    constexpr int R = 94; // cy=110 -> y=16..204 (matches top & bottom text alignment)
    int x0 = cx - R - 1;
    int y0 = cy - R - 1;
    int span = (R + 1) * 2 + 1; // 191 <= 224
    int cx_q4 = (cx << 4) + 8;
    int cy_q4 = (cy << 4) + 8;

    u32 spin_ang = 0xD8000000u + (pos_q15 * 48000u);
    int sa = scratch_dsp::sin_q15(spin_ang);
    int ca = scratch_dsp::cos_q15(spin_ang);
    u32 cue_ang = 0x70000000u + (pos_q15 * 48000u);
    int cue_c = scratch_dsp::cos_q15(cue_ang);
    int cue_s = scratch_dsp::sin_q15(cue_ang);

    // 1a. Vinyl disc base (solid interior box + 2px AA rim only)
    for (int y = cy - R - 1; y <= cy + R + 1; ++y) {
        if (y < 0 || y >= 224) continue;
        int dy = y - cy;
        int dy2 = dy * dy;
        if (dy2 < (R - 2) * (R - 2)) {
            int half_s = (int)isqrt32((u32)((R - 2) * (R - 2) - dy2));
            op1f_paint_box(canvas, cx - half_s, y, half_s * 2 + 1, 1, COL_VINYL);
            int half_o = (int)isqrt32((u32)((R + 2) * (R + 2) - dy2)) + 1;
            int l_x0 = cx - half_o;
            int l_w  = (cx - half_s) - l_x0;
            if (l_w > 0) {
                for (int i = 0; i < l_w; ++i) {
                    int dx = (l_x0 + i) - cx;
                    int d_q4 = (int)isqrt32((u32)((dx * dx + dy2) << 8)) - (R << 4);
                    g_aa_row[i] = cov_from_sd_q4(d_q4);
                }
                op1f_paint_mask(canvas, l_x0, y, l_w, 1, g_aa_row, l_w, COL_VINYL);
            }
            int r_x0 = cx + half_s + 1;
            int r_w  = (cx + half_o) - r_x0 + 1;
            if (r_w > 0) {
                for (int i = 0; i < r_w; ++i) {
                    int dx = (r_x0 + i) - cx;
                    int d_q4 = (int)isqrt32((u32)((dx * dx + dy2) << 8)) - (R << 4);
                    g_aa_row[i] = cov_from_sd_q4(d_q4);
                }
                op1f_paint_mask(canvas, r_x0, y, r_w, 1, g_aa_row, r_w, COL_VINYL);
            }
        } else {
            bool any_disc = false;
            for (int i = 0; i < span; ++i) {
                int dx = (x0 + i) - cx;
                int r2 = dx * dx + dy2;
                if (r2 > (R + 2) * (R + 2)) {
                    g_aa_row[i] = 0;
                } else {
                    int d_q4 = (int)isqrt32((u32)(r2 << 8)) - (R << 4);
                    u8 c = cov_from_sd_q4(d_q4);
                    g_aa_row[i] = c;
                    if (c) any_disc = true;
                }
            }
            if (any_disc) op1f_paint_mask(canvas, x0, y, span, 1, g_aa_row, span, COL_VINYL);
        }
    }

    // 1b, 1c, 1d-ring: Pre-baked sheen, grooves, and static gold cue ring (3 blits total!)
    op1f_paint_mask(canvas, x0, y0, span, span, g_mask_sheen, span, COL_SHEEN);
    op1f_paint_mask(canvas, x0, y0, span, span, g_mask_groove, span, COL_GROOVE);
    u32 gold_col = sounding ? COL_GOLD : COL_E2;
    op1f_paint_mask(canvas, cx - 85, cy - 85, 171, 171, g_mask_ring, 171, gold_col);

    // 1d-arc: Rotating gold cue arc (r=67..75, zero isqrt32 via Taylor approx around r=71)
    int ax0 = cx - 75;
    int aspan = 151;
    for (int y = cy - 75; y <= cy + 75; ++y) {
        if (y < 0 || y >= 224) continue;
        int dy = y - cy;
        int dy2 = dy * dy;
        int py_q4 = (y << 4) + 8;
        bool any_arc = false;
        for (int i = 0; i < aspan; ++i) {
            int dx = (ax0 + i) - cx;
            int r2 = dx * dx + dy2;
            if (r2 < 67 * 67 || r2 > 75 * 75) {
                g_aa_row[i] = 0;
                continue;
            }
            int px_q4 = ((ax0 + i) << 4) + 8;
            int rx = px_q4 - cx_q4;
            int ry = py_q4 - cy_q4;
            int proj = (rx * cue_c + ry * cue_s) >> 15;
            if (proj <= 0) {
                g_aa_row[i] = 0;
                continue;
            }
            int perp = iabs_val((rx * (-cue_s) + ry * cue_c) >> 15);
            int ang_d = perp - ((proj * 29) >> 7);
            if (ang_d > 16) {
                g_aa_row[i] = 0;
                continue;
            }
            int r_q4 = ((r2 + 5041) * 7384) >> 16;
            int rad_d = iabs_val(r_q4 - (71 << 4)) - 26;
            u8 c = cov_from_sd_q4(imax_val(rad_d, ang_d));
            g_aa_row[i] = c;
            if (c) any_arc = true;
        }
        if (any_arc) op1f_paint_mask(canvas, ax0, y, aspan, 1, g_aa_row, aspan, gold_col);
    }

    // 2. Spinning two-tone center label (r = 30: LUT radius + 2 full-box blits)
    constexpr int LR = 30;
    int lx0 = cx - LR - 1;
    int ly0 = cy - LR - 1;
    constexpr int lspan = 63;
    for (int ry = 0; ry < lspan; ++ry) {
        int dy = ry - (LR + 1);
        for (int rx = 0; rx < lspan; ++rx) {
            int idx = ry * lspan + rx;
            int r_q4 = (int)g_label_r_q4[idx];
            if (r_q4 > ((LR + 2) << 4)) {
                g_sdf_fill[idx] = 0;
                g_sdf_ring[idx] = 0;
                continue;
            }
            int dx = rx - (LR + 1);
            int disc_d = r_q4 - (29 << 4);
            int hole_d = (5 << 4) - r_q4;
            int split_q4 = (dx * (-sa) + dy * ca) >> 11;

            int cream_d = imax_val(disc_d, imax_val(hole_d, split_q4));
            int blue_d  = imax_val(disc_d, imax_val(hole_d, -split_q4));
            int border_d = iabs_val(r_q4 - (29 << 4)) - 10;
            cream_d = imin_val(cream_d, border_d);

            g_sdf_fill[idx] = cov_from_sd_q4(cream_d);
            g_sdf_ring[idx] = cov_from_sd_q4(blue_d);
        }
    }
    op1f_paint_mask(canvas, lx0, ly0, lspan, lspan, g_sdf_fill, lspan, COL_CREAM);
    op1f_paint_mask(canvas, lx0, ly0, lspan, lspan, g_sdf_ring, lspan, sounding ? COL_E1 : COL_SLATE);

    // Cue dot on blue half + center spindle
    int dot_x = cx - ((19 * sa) >> 15);
    int dot_y = cy + ((19 * ca) >> 15);
    aa_disc(canvas, dot_x, dot_y, 36, COL_CREAM);
    aa_disc(canvas, cx, cy, 80, COL_CREAM);
    aa_disc(canvas, cx, cy, 42, COL_BG);

    // 3. Anti-aliased S-shaped Tonearm (styled after OP-1F turntable)
    int piv_x = cx + 82;
    int piv_y = cy - 72;
    int cw_x  = cx + 90;
    int cw_y  = cy - 86;
    int bend1_x = cx + 63;
    int bend1_y = cy - 10;
    int bend2_x = cx + 65;
    int bend2_y = cy + 16;
    int head_x  = cx + 47;
    int head_y  = cy + 44;

    // Pivot outer housing ring + counterweight
    aa_disc(canvas, piv_x, piv_y, 176, COL_ARM_SH);
    aa_capsule_line(canvas, piv_x, piv_y, cw_x, cw_y, 88, COL_SILVER);
    aa_disc(canvas, piv_x, piv_y, 144, COL_BG);
    aa_disc(canvas, piv_x, piv_y, 120, COL_CREAM);
    aa_disc(canvas, piv_x, piv_y, 64, COL_BG);
    aa_capsule_line(canvas, piv_x - 3, piv_y - 2, piv_x + 3, piv_y + 2, 12, COL_SILVER);

    // S-curve arm tube (dark outline + cream core)
    aa_capsule_line(canvas, piv_x - 4, piv_y + 8, bend1_x, bend1_y, 44, COL_BG);
    aa_capsule_line(canvas, bend1_x, bend1_y, bend2_x, bend2_y, 44, COL_BG);
    aa_capsule_line(canvas, bend2_x, bend2_y, head_x, head_y, 44, COL_BG);

    aa_capsule_line(canvas, piv_x - 4, piv_y + 8, bend1_x, bend1_y, 28, COL_CREAM);
    aa_capsule_line(canvas, bend1_x, bend1_y, bend2_x, bend2_y, 28, COL_CREAM);
    aa_capsule_line(canvas, bend2_x, bend2_y, head_x, head_y, 28, COL_CREAM);

    // Headshell + gold collar + stylus needle
    int hs_end_x = head_x - 10;
    int hs_end_y = head_y + 10;
    aa_capsule_line(canvas, head_x, head_y, hs_end_x, hs_end_y, 80, COL_BG);
    aa_capsule_line(canvas, head_x, head_y, hs_end_x, hs_end_y, 56, COL_CREAM);
    aa_capsule_line(canvas, head_x - 4, head_y + 4, head_x - 6, head_y + 6, 56, COL_GOLD);
    aa_capsule_line(canvas, hs_end_x + 2, hs_end_y + 2, hs_end_x + 6, hs_end_y + 6, 16, sounding ? COL_E4 : COL_SILVER);

    // 4. Cached Record Hand (2 blits total, zero per-frame SDF!)
    if (hand_fade_q8 > 0) {
        u32 hand_col = scale_col(COL_E4, hand_fade_q8);
        u32 hand_fill = scale_col(COL_BG, hand_fade_q8);
        u32 hand_ang = 0x62000000u + (pos_q15 * 18000u);
        int hx = cx + ((54 * scratch_dsp::cos_q15(hand_ang)) >> 15);
        int hy = cy + ((54 * scratch_dsp::sin_q15(hand_ang)) >> 15) + 8;
        int bx0 = hx - 40;
        int by0 = hy - 62;
        int cx0 = imax_val(0, bx0);
        int cy0 = imax_val(0, by0);
        int cx1 = imin_val(479, bx0 + 84);
        int cy1 = imin_val(223, by0 + 114);
        int cw = cx1 - cx0 + 1;
        int ch = cy1 - cy0 + 1;
        if (cw > 0 && ch > 0) {
            int off = (cy0 - by0) * 85 + (cx0 - bx0);
            op1f_paint_mask(canvas, cx0, cy0, cw, ch, &g_hand_fill[off], 85, hand_fill);
            op1f_paint_mask(canvas, cx0, cy0, cw, ch, &g_hand_ring[off], 85, hand_col);
        }
    }

    // 5. Compact DJ battle mixer next to turntable (right side, clear of DELAY/TIME text)
    int mx = cx + 118; // 338 when cx=220
    int fy = 108;
    int fx0 = mx - 18;
    int fx1 = mx + 18;
    aa_capsule_line(canvas, mx - 24, 64,  mx + 24, 64,  10, COL_DARK);
    aa_capsule_line(canvas, mx - 24, 120, mx + 24, 120, 10, COL_DARK);
    aa_capsule_line(canvas, mx - 24, 64,  mx - 24, 120, 10, COL_DARK);
    aa_capsule_line(canvas, mx + 24, 64,  mx + 24, 120, 10, COL_DARK);
    aa_capsule_line(canvas, mx - 10, 72,  mx - 10, 94,  10, COL_DARK);
    aa_round_box(canvas, mx - 10, 80, 48, 32, 16, COL_SLATE);
    aa_capsule_line(canvas, mx + 10, 72,  mx + 10, 94,  10, COL_DARK);
    aa_round_box(canvas, mx + 10, 85, 48, 32, 16, COL_SLATE);

    // Compact crossfader track & cap
    aa_capsule_line(canvas, fx0, fy, fx1, fy, 10, COL_SLATE);
    aa_capsule_line(canvas, mx, fy - 3, mx, fy + 3, 10, COL_SLATE);
    u32 ui_fad = sounding ? fader_q15 : 0u;
    int cap_x = fx0 + (int)((ui_fad * 36u) >> 15);
    u32 cap_col = (ui_fad > 16384u && sounding) ? COL_E4 : COL_SILVER;
    aa_round_box(canvas, cap_x, fy, 40, 72, 16, cap_col);

    // 6. Cached Crossfader Hand (2 blits total, zero per-frame SDF!)
    if (hand_fade_q8 > 0) {
        u32 hand_col = scale_col(COL_E4, hand_fade_q8);
        u32 hand_fill = scale_col(COL_BG, hand_fade_q8);
        int crab_splay = (pat == scratch_dsp::PAT_CRAB && ui_fad > 16384u) ? 4 : 0;
        if (crab_splay != g_cached_crab_splay) bake_fhand_cache(crab_splay);
        int bx0 = cap_x - 26;
        int by0 = fy - 18;
        int cx0 = imax_val(0, bx0);
        int cy0 = imax_val(0, by0);
        int cx1 = imin_val(479, bx0 + 72);
        int cy1 = imin_val(223, by0 + 76);
        int cw = cx1 - cx0 + 1;
        int ch = cy1 - cy0 + 1;
        if (cw > 0 && ch > 0) {
            int off = (cy0 - by0) * 73 + (cx0 - bx0);
            op1f_paint_mask(canvas, cx0, cy0, cw, ch, &g_fhand_fill[off], 73, hand_fill);
            op1f_paint_mask(canvas, cx0, cy0, cw, ch, &g_fhand_ring[off], 73, hand_col);
        }
    }
}

static void draw_comic_bubble(void* canvas, int bpat, const char* name, int fade_q8) {
    if (fade_q8 <= 0 || !name) return;
    char label[20];
    int n = 0;
    while (name[n] && n < 18) { label[n] = name[n]; ++n; }
    label[n++] = '!';
    label[n] = 0;

    constexpr int TH = 10;
    constexpr int TGAP = 2;
    int tw = op_font_34::measure(label, TH, TGAP);
    int hx_px = (tw >> 1) + 10;
    int bcx = 202;
    int bcy = 48;

    if (bpat != g_cached_bubble_pat) {
        int bx0 = imax_val(0, bcx - hx_px - 6);
        int by0 = imax_val(0, bcy - 15);
        int bx1 = imin_val(479, bcx + hx_px + 6);
        int by1 = imin_val(223, 92);
        int w = bx1 - bx0 + 1;
        int h = by1 - by0 + 1;
        if (w > 0 && h > 0 && w <= 160 && h <= 64) {
            int bcx_q4 = (bcx << 4) + 8;
            int bcy_q4 = (bcy << 4) + 8;
            int hx_q4 = hx_px << 4;
            int hy_q4 = 11 << 4;
            int r_q4  = 5 << 4;
            int tx0 = (bcx + 2) << 4;
            int ty0 = (bcy + 10) << 4;
            int tx1 = (bcx + 12) << 4;
            int ty1 = (bcy + 22) << 4;
            int tx2 = (bcx + 5) << 4;
            int ty2 = (bcy + 24) << 4;
            int tx3 = (bcx + 16) << 4;
            int ty3 = (bcy + 40) << 4;

            for (int ry = 0; ry < h; ++ry) {
                int py_q4 = ((by0 + ry) << 4) + 8;
                u8* dfill = &g_bubble_mask[ry * w];
                for (int rx = 0; rx < w; ++rx) {
                    int px_q4 = ((bx0 + rx) << 4) + 8;
                    int sx_q4 = px_q4 + ((py_q4 - bcy_q4) >> 2);
                    int d = sd_round_box_q4(sx_q4, py_q4, bcx_q4, bcy_q4, hx_q4, hy_q4, r_q4);
                    d = imin_val(d, sd_capsule_q4(px_q4, py_q4, tx0, ty0, tx1, ty1, 40));
                    d = imin_val(d, sd_capsule_q4(px_q4, py_q4, tx1, ty1, tx2, ty2, 32));
                    d = imin_val(d, sd_capsule_q4(px_q4, py_q4, tx2, ty2, tx3, ty3, 20));
                    dfill[rx] = cov_from_sd_q4(d);
                }
            }
            g_cached_bubble_bx0 = bx0;
            g_cached_bubble_by0 = by0;
            g_cached_bubble_w = w;
            g_cached_bubble_h = h;
            g_cached_bubble_pat = bpat;
        }
    }
    if (g_cached_bubble_w > 0 && g_cached_bubble_h > 0) {
        op1f_paint_mask(canvas, g_cached_bubble_bx0, g_cached_bubble_by0, g_cached_bubble_w, g_cached_bubble_h, g_bubble_mask, g_cached_bubble_w, scale_col(COL_WHITE, fade_q8));
    }
    op_font_34::paint_aa_slanted(canvas, bcx - (tw >> 1), bcy - (TH >> 1), label, COL_BG, TH, TGAP, 1, op1f_paint_mask);
}

static void paint_ui(void* canvas, u32 where, u32 how, u32 shift) {
    op1f_paint_box(canvas, 0, 0, 480, 224, COL_BG);

    int vals[6] = { 0, 0, 0, 50, 0, 3 };
    for (int i = 0; i < 6; ++i) {
        int v = 0;
        if (op1f_param_heard(&op1f_card_scratch, ASK_ENGINE, where, (unsigned)i, &v) == 0) {
            vals[i] = v;
        }
    }

    int src = vals[P_SOURCE];
    if (src < 0) src = 0;
    if (src > scratch_samples::NUM_SOURCES) src = scratch_samples::NUM_SOURCES;

    int sw_idx = vals[P_SWING];
    if (sw_idx < 0) sw_idx = 0;
    if (sw_idx > 10) sw_idx = 10;

    int pitch_st = vals[P_PITCH];
    if (pitch_st < -12) pitch_st = -12;
    if (pitch_st > 12) pitch_st = 12;

    int dly_val = vals[P_DELAY];
    if (dly_val < 0) dly_val = 0;
    if (dly_val > 100) dly_val = 100;

    int cut_mode = 1; // SHARP

    int dly_time = vals[P_DLY_TIME];
    if (dly_time < 0) dly_time = 0;
    if (dly_time > 7) dly_time = 7;

    static const char* SRC_NAMES[12] = {
        "AHHH", "FRESH", "KICK", "SNARE",
        "YEAH", "AIRHORN", "G-FUNK", "OPEN HAT",
        "909 CLAP", "RIMSHOT", "LASER", "REWIND"
    };
    static const char* DLY_DIVS[8] = { "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/2" };
    static const char* PAT_NAMES[12] = {
        "BABY", "STAB", "CHIRP", "TEAR",
        "CHIRP 2X", "FLARE 1", "FLARE 2", "CRAB",
        "REVERSE", "BOOMERANG", "STAB 3", "BRAKE"
    };

    bool sounding = (g_ui_sounding != 0u);
    int pat = (int)g_ui_pattern;
    if (pat < 0 || pat >= 12) pat = 0;

    // Synced 1-second fade out for speech bubble and hands
    int fade_q8 = 0;
    if (g_bubble_active != 0u) {
        u32 elapsed = g_ui_samples_44k - g_bubble_start_sample;
        if (elapsed >= 44100u) {
            g_bubble_active = 0u;
        } else if (elapsed <= 33075u) {
            fade_q8 = 255;
        } else {
            u32 rem = 44100u - elapsed;
            fade_q8 = (int)((rem * 1516u) >> 16);
            if (fade_q8 > 255) fade_q8 = 255;
        }
    }

    constexpr int PAD_X = 20;

    // 1. Larger turntable aligned with top (y=16) and bottom (y=204) text
    draw_turntable(canvas, 220, 110, g_ui_pos_q15, g_ui_fader_q15, pat, sounding, fade_q8);

    // 2. Comic speech bubble for active scratch pattern (synced 1s fade with hands)
    if (fade_q8 > 0) {
        int bpat = (int)g_bubble_pat;
        if (bpat < 0 || bpat >= 12) bpat = 0;
        draw_comic_bubble(canvas, bpat, PAT_NAMES[bpat], fade_q8);
    }

    // 3. 4-Corner Telemetry
    constexpr int RIGHT_X = 480 - PAD_X;
    constexpr int TOP_LBL_Y = 16;
    constexpr int TOP_VAL_Y = 34;
    constexpr int BOT_LBL_Y = 168;
    constexpr int BOT_VAL_Y = 186;
    char buf[24];

    // Top-Left (E1): Source name + index (or CUSTOM Drum capture status)
    if (src == scratch_samples::NUM_SOURCES) {
        draw_txt(canvas, PAD_X, TOP_LBL_Y, "CUSTOM", COL_E1, 18, 3, 1);
        u32 cap_st = g_custom_cap_state;
        if (cap_st == CAP_REC) {
            draw_txt(canvas, PAD_X, TOP_LBL_Y + 24, "CAPTURING...", COL_E4, 12, 3, 1);
        } else if (cap_st == CAP_ARMED || !g_custom_has_data) {
            draw_txt(canvas, PAD_X, 40, "GO TO",        COL_SLATE, 9, 2, 1);
            draw_txt(canvas, PAD_X, 53, "DRUM SAMPLER", COL_SLATE, 9, 2, 1);
            draw_txt(canvas, PAD_X, 66, "HIT A KEY",    COL_SLATE, 9, 2, 1);
            draw_txt(canvas, PAD_X, 79, "& COME BACK",  COL_SLATE, 9, 2, 1);
        } else {
            draw_txt(canvas, PAD_X, TOP_LBL_Y + 24, "DRUM READY", COL_SLATE, 12, 3, 1);
        }
    } else {
        draw_txt(canvas, PAD_X, TOP_LBL_Y, SRC_NAMES[src], COL_E1, 18, 3, 1);
        put_int(buf, src + 1);
        int sl = 0; while (buf[sl]) ++sl;
        buf[sl++] = '/'; buf[sl++] = '1'; buf[sl++] = '2'; buf[sl] = 0;
        draw_txt(canvas, PAD_X, TOP_LBL_Y + 24, buf, COL_SLATE, 12, 3, 1);
    }

    // Bottom-Left (E2): SWING % (FUNK only, no style displayed)
    draw_txt(canvas, PAD_X, BOT_LBL_Y, "SWING", COL_E2, 12, 3, 1);
    put_int(buf, SWING_PCT[sw_idx]);
    int bl = 0;
    while (buf[bl]) ++bl;
    buf[bl++] = '%';
    buf[bl] = 0;
    draw_txt(canvas, PAD_X, BOT_VAL_Y, buf, COL_E2, 18, 3, 1);

    // Top-Right (E3): PITCH
    draw_txt_right(canvas, RIGHT_X, TOP_LBL_Y, "PITCH", COL_E3, 12, 3, 1);
    put_signed_int(buf, pitch_st);
    draw_txt_right(canvas, RIGHT_X, TOP_VAL_Y, buf, COL_E3, 18, 3, 1);

    // Bottom-Right (E4): DELAY bar chart + TIME (Shift+E4)
    u32 e4_prim = shift ? COL_E4_DARK : COL_E4;
    u32 e4_sec  = shift ? COL_E4      : COL_E4_DARK;
    u32 e4_dim  = shift ? COL_DARK    : COL_E4_DARK;
    draw_txt_right(canvas, RIGHT_X, BOT_LBL_Y, "DELAY", e4_prim, 12, 3, 1);

    static const int BAR_H[10] = { 4, 5, 7, 8, 10, 11, 13, 14, 16, 18 };
    constexpr int BAR_W = 4;
    constexpr int BAR_GAP = 2;
    constexpr int BAR_CHART_W = 10 * BAR_W + 9 * BAR_GAP;
    int bar_x0 = RIGHT_X - BAR_CHART_W;
    int bar_bot = BOT_VAL_Y + 18;
    int lit_bars = (dly_val <= 0) ? 0 : (((dly_val + 9) * 6554) >> 16);
    if (lit_bars > 10) lit_bars = 10;
    for (int b = 0; b < 10; ++b) {
        int bh = BAR_H[b];
        int bx = bar_x0 + b * (BAR_W + BAR_GAP);
        op1f_paint_box(canvas, bx, bar_bot - bh, BAR_W, bh, (b < lit_bars) ? e4_prim : e4_dim);
    }

    int time_rx = RIGHT_X - BAR_CHART_W - 14;
    draw_txt_right(canvas, time_rx, BOT_LBL_Y, "TIME", e4_sec, 12, 3, 1);
    draw_txt_right(canvas, time_rx, BOT_VAL_Y, DLY_DIVS[dly_time], e4_sec, 16, 3, 1);

    if (how & (u32)OP1F_SHOWN_OFF) {
        draw_txt_center(canvas, 240, 206, "BYPASSED", COL_E4, 12, 3, 1);
    }

    if (g_help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[5] = {
            { "E1",       COL_E1, "SOURCE / CLICK CUSTOM" },
            { "E2",       COL_E2, "SWING % / CLICK RESET" },
            { "E3",       COL_E3, "PITCH ST / CLICK RESET" },
            { "E4",       COL_E4, "TAPE DELAY % / CLICK RESET" },
            { "SHIFT+E4", COL_E4, "DELAY TIME / CLICK" }
        };
        op_help_overlay::render(
            canvas, "SCRATCH CONTROLS", HELP_ROWS, 5,
            op1f_paint_box, op1f_paint_line, op1f_paint_mask
        );
    }
}

extern "C" int scratch_input(const Op1fInput* ev) OP1F_NAMED("scratch_input");
extern "C" int scratch_input(const Op1fInput* ev) {
    if (!ev || !ev->mine) return 0;

    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 0u) {
        g_help_open = !g_help_open;
        return 1;
    }
    if (g_help_open) {
        return 1;
    }

    if (ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) {
        if (ev->key == 54u) { // E1 click: toggle CUSTOM, Shift+E1: re-arm Drum capture
            g_pending_e1_click = ev->shift ? 2 : 1;
            return 1;
        }
        if (ev->key == 55u) { // E2 click: reset Swing
            g_pending_reset_param = P_SWING;
            return 1;
        }
        if (ev->key == 56u) { // E3 click: reset Pitch
            if (!ev->shift) g_pending_reset_param = P_PITCH;
            return 1;
        }
        if (ev->key == 57u) { // E4 click: reset Delay or cycle Delay Time with Shift
            if (ev->shift) g_pending_cycle_param = P_DLY_TIME;
            else           g_pending_reset_param = P_DELAY;
            return 1;
        }
    }

    if (ev->what == OP1F_TURN && ev->key < 4u) {
        constexpr int STEP_UNIT = 1024;
        int enc = (int)ev->key;
        int acc = g_turn_accum[enc] + ev->turn;
        int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
        if (steps != 0) {
            acc -= steps * STEP_UNIT;
            if (ev->shift) g_pending_turn_shift[enc] += steps;
            else           g_pending_turn[enc] += steps;
        }
        g_turn_accum[enc] = acc;
        return 1;
    }

    return 0;
}

extern "C" void scratch_frame(const Op1fFrame* now) OP1F_NAMED("scratch_frame");
extern "C" void scratch_frame(const Op1fFrame* now) {
    if (!now || now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!g_stood) {
        if (op1f_page_stand_in(&op1f_card_scratch, ASK_ENGINE, 0)) g_stood = 1;
    }
    u32 riding = op1f_riding(&op1f_card_scratch, ASK_ENGINE);
    g_any_riding = (riding != 0u) ? 1u : 0u;

    u32 where = g_shown_where;
    u32 how = g_shown_how;
    if ((how & (u32)OP1F_SHOWN_UP) == 0u) {
        u32 slot = g_active_slot & 7u;
        if (riding & (1u << slot)) {
            where = slot;
        } else if (riding != 0u && ((riding & (1u << (where & 7u))) == 0u)) {
            for (u32 s = 0; s < 8u; ++s) {
                if (riding & (1u << s)) {
                    where = s;
                    break;
                }
            }
        }
    }

    int e1c = g_pending_e1_click;
    if (e1c != 0) {
        g_pending_e1_click = 0;
        int v = 0;
        if (op1f_param_heard(&op1f_card_scratch, ASK_ENGINE, where, P_SOURCE, &v) == 0) {
            if (e1c == 2) {
                if (v >= 0 && v < scratch_samples::NUM_SOURCES) g_last_builtin_src = v;
                g_custom_cap_state = CAP_ARMED;
                op1f_param_set(&op1f_card_scratch, ASK_ENGINE, where, P_SOURCE, scratch_samples::NUM_SOURCES);
            } else {
                if (v == scratch_samples::NUM_SOURCES) {
                    int target = g_last_builtin_src;
                    if (target < 0 || target >= scratch_samples::NUM_SOURCES) target = 0;
                    op1f_param_set(&op1f_card_scratch, ASK_ENGINE, where, P_SOURCE, target);
                } else {
                    if (v >= 0 && v < scratch_samples::NUM_SOURCES) g_last_builtin_src = v;
                    if (!g_custom_has_data) g_custom_cap_state = CAP_ARMED;
                    op1f_param_set(&op1f_card_scratch, ASK_ENGINE, where, P_SOURCE, scratch_samples::NUM_SOURCES);
                }
            }
        }
    }

    int cp = g_pending_cycle_param;
    if (cp >= 0) {
        g_pending_cycle_param = -1;
        int vmax = (cp == P_SOURCE) ? scratch_samples::NUM_SOURCES :
                   ((cp == P_DLY_TIME) ? 7 : 2);
        int v = 0;
        if (op1f_param_heard(&op1f_card_scratch, ASK_ENGINE, where, (unsigned)cp, &v) == 0) {
            ++v;
            if (v > vmax || v < 0) v = 0;
            op1f_param_set(&op1f_card_scratch, ASK_ENGINE, where, (unsigned)cp, v);
        }
    }

    int rp = g_pending_reset_param;
    if (rp >= 0) {
        g_pending_reset_param = -1;
        int def_val = (rp == P_DELAY) ? 50 : 0;
        op1f_param_set(&op1f_card_scratch, ASK_ENGINE, where, (unsigned)rp, def_val);
    }

    for (int enc = 0; enc < 4; ++enc) {
        for (int sh = 0; sh < 2; ++sh) {
            int dt = sh ? g_pending_turn_shift[enc] : g_pending_turn[enc];
            if (dt == 0) continue;
            if (sh) g_pending_turn_shift[enc] = 0;
            else    g_pending_turn[enc] = 0;
            int pid = -1, vmin = 0, vmax = 0;
            bool wrap = false;
            if (enc == 0)      { pid = P_SOURCE; vmin = 0; vmax = scratch_samples::NUM_SOURCES; wrap = true; }
            else if (enc == 1) {
                if (!sh) { pid = P_SWING; vmin = 0; vmax = 10; }
            }
            else if (enc == 2) {
                if (!sh) { pid = P_PITCH;   vmin = -12; vmax = 12; }
            }
            else if (enc == 3) {
                if (sh) { pid = P_DLY_TIME; vmin = 0; vmax = 7; wrap = true; }
                else    { pid = P_DELAY;    vmin = 0; vmax = 100; dt *= 5; }
            }

            if (pid >= 0) {
                int v = 0;
                if (op1f_param_heard(&op1f_card_scratch, ASK_ENGINE, where, (unsigned)pid, &v) == 0) {
                    v += dt;
                    if (wrap) {
                        int span = vmax - vmin + 1;
                        while (v < vmin) v += span;
                        while (v > vmax) v -= span;
                    } else {
                        if (v < vmin) v = vmin;
                        if (v > vmax) v = vmax;
                    }
                    if (pid == P_SOURCE) {
                        if (v >= 0 && v < scratch_samples::NUM_SOURCES) {
                            g_last_builtin_src = v;
                        } else if (v == scratch_samples::NUM_SOURCES && !g_custom_has_data) {
                            g_custom_cap_state = CAP_ARMED;
                        }
                    }
                    op1f_param_set(&op1f_card_scratch, ASK_ENGINE, where, (unsigned)pid, v);
                }
            }
        }
    }

    int fx_dly = 0, fx_time = 3;
    if (op1f_param_heard(&op1f_card_scratch, ASK_ENGINE, where, P_DELAY, &fx_dly) == 0) {
        if (fx_dly < 0) fx_dly = 0;
        if (fx_dly > 100) fx_dly = 100;
        g_fx_delay = fx_dly;
        int fb = (fx_dly <= 0) ? 0 : (15 + ((fx_dly * 45 * 655 + 32768) >> 16));
        if (fb > 65) fb = 65;
        g_fx_fb = fb;
    }
    if (op1f_param_heard(&op1f_card_scratch, ASK_ENGINE, where, P_DLY_TIME, &fx_time) == 0) {
        if (fx_time < 0) fx_time = 0;
        if (fx_time > 7) fx_time = 7;
        g_fx_time = fx_time;
    }

    if ((g_block_counter - g_last_voice_block) > 4u) {
        g_ui_sounding = 0u;
    }

    if (now->page == &op1f_card_scratch && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) {
        paint_ui(now->canvas, where, how, now->shift);
    }
}
