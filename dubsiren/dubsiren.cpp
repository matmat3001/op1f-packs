#include "build_r6e_card.h"
#include "dubsiren_dsp.h"
#include "../op_font_34.h"
#include "../op_help_overlay.h"

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

extern "C" const Op1fCard op1f_card_dubsiren OP1F_NAMED("op1f_card_dubsiren");

enum {
    ASK_MEM    = 0,
    ASK_ENGINE = 1,
    ASK_STAGE  = 2,
    FRAME_LEVEL_4 = 40,
    BLOCK_LEVEL_9 = 52
};

enum {
    P_PRESET = 0, // E1: Preset (0..4)
    P_RATE   = 1, // E2: BPM-synced LFO Rate (0..9)
    P_TIME   = 2, // E3: BPM-synced Delay Time (0..7)
    P_DELAY  = 3, // E4: Delay Volume (0..100)
    P_SPARE  = 4, // Shift+E1: unused
    P_DEPTH  = 5, // Shift+E2: LFO Depth (0..100)
    P_SPRING = 6, // Shift+E3: Spring Reverb (0..100)
    P_FB     = 7  // Shift+E4: Delay Feedback (0..100)
};

// OP-1 Field OLED palette (RGB565)
static const u32 COL_BG        = OP1F_COLOUR(0x00, 0x00, 0x00);
static const u32 COL_CREAM     = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
static const u32 COL_SILVER    = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
static const u32 COL_SLATE     = OP1F_COLOUR(0x68, 0x73, 0x7D);
static const u32 COL_DARK      = OP1F_COLOUR(0x23, 0x2D, 0x36);
static const u32 COL_HUD       = OP1F_COLOUR(0x32, 0x3C, 0x46);

static const u32 COL_E1        = OP1F_COLOUR(0x4A, 0x77, 0x9D);
static const u32 COL_E2        = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
static const u32 COL_E2_DARK   = OP1F_COLOUR(0x28, 0x1E, 0x12);
static const u32 COL_E3        = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
static const u32 COL_E4        = OP1F_COLOUR(0xE6, 0x2E, 0x1B);
static const u32 COL_E4_DARK   = OP1F_COLOUR(0x36, 0x0A, 0x06);

// Shared lock-free words between audio thread and display/key threads
static volatile u32 g_shown_where = 0;
static volatile u32 g_shown_how = 0;
static volatile int g_lfo_shape = 1;
static volatile int g_lfo_reset = 1;
static volatile int g_env_mod = 70;
static volatile int g_trem_50 = 0;
static volatile int g_stereo_spread = 0;
static volatile u32 g_ui_lfo_phase = 0;
static volatile u32 g_ui_dly_phase = 0;
static volatile u32 g_ui_osc_on = 0;
static volatile u32 g_ui_osc_amp = 0;
static volatile u32 g_ui_dly_amp = 0;
static volatile u32 g_ui_dly_ms = 320;
static volatile bool g_help_open = false;
static u32 g_prev_frame_ms = 0;
static u32 g_prev_osc_on = 0;
static u32 g_dly_wait_ms = 0;
static u32 g_peak_wet_energy = 256;

// Latest heard FX parameters from engine -> stage
static volatile int g_fx_delay = 50;
static volatile int g_fx_spring = 40;
static volatile int g_fx_fb = 72;
static volatile int g_fx_time = 5;
static volatile u32 g_last_voice_block = 0;
static volatile u32 g_block_counter = 0;
static volatile u32 g_any_riding = 0;
static volatile u32 g_active_slot = 0;
static u32 g_stage_dirty = 0;
static u32 g_clear_pos = 0;

static u32 g_stood = 0;
static dubsiren_dsp::StageState* g_stage_mem = nullptr;
static int g_stage_inited = 0;
static int g_last_preset = -1;

// Pending click & turn actions (handled on display thread in frame())
static volatile int g_pending_reset_param = -1;
static volatile int g_pending_preset_next = 0;
static int g_turn_accum[4] = { 0, 0, 0, 0 };
static volatile int g_pending_turn[4] = { 0, 0, 0, 0 };
static volatile int g_pending_turn_shift[4] = { 0, 0, 0, 0 };

struct SirenPreset {
    const char* name;
    int rate;
    int dly_time;
    int delay;
    int depth;
    int spring;
    int fb;
    int shape;     // 0=Sine, 1=Tri, 2=Sqr, 3=UpRamp, 4=DownSaw, 5=DownRamp
    int env_mod;
    int lfo_reset;
    int trem_spread; // 1 = 1/16 50% tremolo + slight stereo spread
};

static const SirenPreset PRESETS[6] = {
    { "PULL IT UP", 7, 5, 60, 75, 60,  85, 1,  70, 1, 0 }, // Classic dancehall tri siren burst
    { "RISER",      1, 6, 60, 82, 60,  88, 3,  45, 1, 1 }, // 2-beat upward rise + 1/16 trem + spread
    { "DOWNER",     1, 6, 60, 82, 60,  88, 5, -45, 1, 1 }, // 2-beat downward drop + 1/16 trem + spread
    { "SWARM",      5, 4, 75, 55, 75, 100, 0,  20, 1, 0 }, // Sine tape dub swarm (100% max feedback)
    { "LASER",      7, 3, 55, 85, 55,  75, 4, -90, 1, 0 }, // Fast downward saw zap
    { "AIR KING",   1, 0, 100, 95, 100, 100, 6,   0, 1, 0 }  // 2-bar Mantronix air-raid spin-up + wash
};

// ---- Audio callbacks ----

extern "C" void dubsiren_render(const Op1fVoiceBlock* now) OP1F_NAMED("dubsiren_render");
extern "C" void dubsiren_render(const Op1fVoiceBlock* now) {
    int* out = now->out;
    dubsiren_dsp::VoiceState* v = (dubsiren_dsp::VoiceState*)now->state;
    if (now->bytes < (u32)BLOCK_LEVEL_9 || !v) {
        for (u32 k = 0; k < now->frames; ++k) out[k] = 0;
        return;
    }
    const int* vals = now->values;
    int dly = vals[P_DELAY];
    if (dly < 0) dly = 0;
    if (dly > 100) dly = 100;
    g_fx_time   = vals[P_TIME];
    g_fx_delay  = dly;
    int spr = (g_lfo_shape == 6) ? (dly == 0 ? 0 : dly * 2 + 15) : dly;
    if (spr > 100) spr = 100;
    g_fx_spring = spr;
    int fb = (dly <= 0) ? 0 : (30 + ((dly * 70 * 655 + 32768) >> 16));
    if (fb > 100) fb = 100;
    g_fx_fb     = fb;  // Feedback chained to Delay
    g_last_voice_block = g_block_counter;
    g_any_riding = 1u;
    g_active_slot = now->slot & 7u;

    dubsiren_dsp::render_voice(
        v, out, now->frames, now->step, now->events, now->period,
        vals[P_RATE], vals[P_DEPTH], g_lfo_shape, g_env_mod, g_lfo_reset, g_trem_50
    );
    g_ui_osc_on = v->sounding ? 1u : 0u;
    if (v->sounding) {
        g_ui_lfo_phase = v->lfo_phase;
        u32 pk = 0u;
        for (u32 k = 0; k < now->frames; k += 4u) {
            int s = out[k] >> 16;
            u32 a = (u32)(s < 0 ? -s : s);
            if (a > pk) pk = a;
        }
        g_ui_osc_amp = pk;
    } else {
        g_ui_osc_amp = 0u;
    }
}

extern "C" void dubsiren_reset(unsigned slot, unsigned voice, void* state) OP1F_NAMED("dubsiren_reset");
extern "C" void dubsiren_reset(unsigned slot, unsigned voice, void* state) {
    (void)slot;
    (void)voice;
    if (!state) return;
    u32* words = (u32*)state;
    for (u32 i = 0; i < sizeof(dubsiren_dsp::VoiceState) / 4u; ++i) words[i] = 0;
}

static void clear_stage_step(dubsiren_dsp::StageState* s) {
    if (!s) return;
    if (g_clear_pos == 0u) {
        s->fb_lp_l = 0; s->fb_lp_r = 0;
        s->fb_hp_l = 0; s->fb_hp_r = 0;
        s->fb_prev_l = 0; s->fb_prev_r = 0;
        s->spr_lp0 = 0; s->spr_lp1 = 0; s->spr_lp2 = 0; s->spr_lp3 = 0;
        for (u32 i = 0; i < 1687u; ++i) s->comb0[i] = 0;
        for (u32 i = 0; i < 1931u; ++i) s->comb1[i] = 0;
        for (u32 i = 0; i < 2153u; ++i) s->comb2[i] = 0;
        for (u32 i = 0; i < 2411u; ++i) s->comb3[i] = 0;
        for (u32 i = 0; i < 347u; ++i)  s->ap0[i] = 0;
        for (u32 i = 0; i < 113u; ++i)  s->ap1[i] = 0;
        for (u32 i = 0; i < 64u; ++i)   s->spread_buf[i] = 0;
    }
    u32 end = g_clear_pos + 2048u;
    if (end > dubsiren_dsp::DLY_LEN) end = dubsiren_dsp::DLY_LEN;
    for (u32 i = g_clear_pos; i < end; ++i) {
        s->dly_l[i] = 0;
        s->dly_r[i] = 0;
    }
    g_clear_pos = end;
    if (g_clear_pos >= dubsiren_dsp::DLY_LEN) {
        g_clear_pos = 0u;
        g_stage_dirty = 0u;
    }
}

extern "C" void dubsiren_stage(const Op1fBlock* now) OP1F_NAMED("dubsiren_stage");
extern "C" void dubsiren_stage(const Op1fBlock* now) {
    if (!now || now->host != 0u) return; // Synth instrument only
    ++g_block_counter;

    if (!g_stage_mem) {
        g_stage_mem = (dubsiren_dsp::StageState*)op1f_memory(&op1f_card_dubsiren, ASK_MEM);
        if (!g_stage_mem) return;
    }
    if (!g_stage_inited) {
        dubsiren_dsp::reset_stage(g_stage_mem);
        g_stage_inited = 1;
    }

    u32 age = g_block_counter - g_last_voice_block;
    u32 dry_energy = 0u;
    for (u32 i = 0; i < now->frames; i += 4u) {
        int sl = now->left[i] >> 16;
        int sr = now->right[i] >> 16;
        dry_energy += (u32)(sl < 0 ? -sl : sl) + (u32)(sr < 0 ? -sr : sr);
    }
    if ((!g_any_riding && age > 4u) || (age > 16u && dry_energy > 128u)) {
        g_stage_mem->wet_energy = 0u;
        g_stage_mem->wet_peak = 0u;
        g_stage_mem->tail_energy = 0u;
        g_ui_dly_amp = 0u;
        if (g_stage_dirty) {
            clear_stage_step(g_stage_mem);
        }
        return;
    }
    g_stage_dirty = 1u;
    g_clear_pos = 0u;

    dubsiren_dsp::process_stage(
        g_stage_mem, now->left, now->right, now->frames, now->period,
        g_fx_delay, g_fx_spring, g_fx_fb, g_fx_time, g_stereo_spread
    );
    g_ui_dly_amp = g_stage_mem->wet_peak;
    u32 dly_samp = g_stage_mem->cur_dly_q12 >> 12;
    g_ui_dly_ms = (dly_samp * 1486u) >> 16; // dly_samp / 44.1
}

// ---- UI & Input ----

extern "C" void dubsiren_shown(unsigned where, unsigned how) OP1F_NAMED("dubsiren_shown");
extern "C" void dubsiren_shown(unsigned where, unsigned how) {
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

// ---- 4x4 Subpixel Anti-Aliased Vector Canvas (Zero Float, Zero Division) ----
enum {
    AA_X0 = 16,
    AA_Y0 = 14,
    AA_W  = 448,
    AA_H  = 196
};

static u16 g_aa_sub[AA_W * AA_H];
static u8  g_aa_cov[AA_W * AA_H];
static int g_aa_minx, g_aa_miny, g_aa_maxx, g_aa_maxy;

static void aa_begin() {
    g_aa_minx = AA_W;
    g_aa_miny = AA_H;
    g_aa_maxx = -1;
    g_aa_maxy = -1;
}

static inline void aa_brush(int sx, int sy, int r) {
    int min_x = (sx - r) >> 2;
    int max_x = (sx + r) >> 2;
    int min_y = (sy - r) >> 2;
    int max_y = (sy + r) >> 2;
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= AA_W) max_x = AA_W - 1;
    if (max_y >= AA_H) max_y = AA_H - 1;
    if (min_x > max_x || min_y > max_y) return;

    if (min_x < g_aa_minx) g_aa_minx = min_x;
    if (min_y < g_aa_miny) g_aa_miny = min_y;
    if (max_x > g_aa_maxx) g_aa_maxx = max_x;
    if (max_y > g_aa_maxy) g_aa_maxy = max_y;

    int r2 = r * r + 1;
    for (int dy = -r; dy <= r; ++dy) {
        int y = sy + dy;
        if (y < 0 || y >= (AA_H << 2)) continue;
        int py = y >> 2;
        int sy4 = (y & 3) << 2;
        u16* row = &g_aa_sub[py * AA_W];
        for (int dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy > r2) continue;
            int x = sx + dx;
            if (x < 0 || x >= (AA_W << 2)) continue;
            row[x >> 2] |= (u16)(1u << (sy4 + (x & 3)));
        }
    }
}

static void aa_line_scr(int x0, int y0, int x1, int y1, int r) {
    int sx0 = (x0 - AA_X0) << 2;
    int sy0 = (y0 - AA_Y0) << 2;
    int sx1 = (x1 - AA_X0) << 2;
    int sy1 = (y1 - AA_Y0) << 2;
    int dx = (sx1 > sx0) ? (sx1 - sx0) : (sx0 - sx1);
    int dy = (sy1 > sy0) ? (sy1 - sy0) : (sy0 - sy1);
    int stepx = (sx0 < sx1) ? 1 : -1;
    int stepy = (sy0 < sy1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        aa_brush(sx0, sy0, r);
        if (sx0 == sx1 && sy0 == sy1) break;
        int e2 = err << 1;
        if (e2 > -dy) { err -= dy; sx0 += stepx; }
        if (e2 < dx)  { err += dx; sy0 += stepy; }
    }
}


static void aa_flush(void* canvas, u32 col) {
    if (g_aa_maxx < g_aa_minx || g_aa_maxy < g_aa_miny) return;
    static const u8 POP4[16] = { 0,1,1,2, 1,2,2,3, 1,2,2,3, 2,3,3,4 };
    int x0 = g_aa_minx, y0 = g_aa_miny;
    int w = g_aa_maxx - x0 + 1;
    int h = g_aa_maxy - y0 + 1;
    for (int r = y0; r <= g_aa_maxy; ++r) {
        u16* sr = &g_aa_sub[r * AA_W];
        u8*  cr = &g_aa_cov[r * AA_W];
        for (int c = x0; c <= g_aa_maxx; ++c) {
            u16 m = sr[c];
            if (m == 0u) {
                cr[c] = 0;
            } else {
                u32 cnt = POP4[m & 15u] + POP4[(m >> 4) & 15u] + POP4[(m >> 8) & 15u] + POP4[m >> 12];
                u32 v = cnt << 4;
                cr[c] = (u8)(v >= 255u ? 255u : v);
                sr[c] = 0;
            }
        }
    }
    op1f_paint_mask(canvas, AA_X0 + x0, AA_Y0 + y0, w, h, &g_aa_cov[y0 * AA_W + x0], AA_W, col);
}

// ---- 3D Wireframe / Monoline Air Raid Siren (Otherside-style Q10 projection) ----
static int sin64_q10(int idx64) {
    static const short SIN16[17] = {
        0, 100, 200, 297, 392, 483, 569, 649,
        724, 792, 851, 903, 946, 980, 1004, 1019, 1024
    };
    int a = idx64 & 63;
    int q = a >> 4;
    int i = a & 15;
    int v = (q & 1) ? SIN16[16 - i] : SIN16[i];
    return (q >= 2) ? -v : v;
}

static inline int cos64_q10(int idx64) {
    return sin64_q10(idx64 + 16);
}

static void proj_siren_pt(int cx, int cy, int x, int y, int z, int rot64, int* ox, int* oy, int* oz) {
    int cr = cos64_q10(rot64);
    int sr = sin64_q10(rot64);
    int rx = (x * cr + z * sr) >> 10;
    int rz = (-x * sr + z * cr) >> 10;
    // ~18-degree downward camera tilt (cos18=974, sin18=316 in Q10)
    int py = (y * 974 - rz * 316) >> 10;
    int pz = (y * 316 + rz * 974) >> 10;
    int sc = 512 + pz;
    *ox = cx + ((rx * sc) >> 9);
    *oy = cy + ((py * sc) >> 9);
    *oz = pz;
}

static void draw_siren_seg3d(void* canvas, int cx, int cy, int rot64,
                             int x0, int y0, int z0, int x1, int y1, int z1,
                             int w_front, u32 col_front, u32 col_mid, u32 col_back) {
    int sx0, sy0, sz0, sx1, sy1, sz1;
    proj_siren_pt(cx, cy, x0, y0, z0, rot64, &sx0, &sy0, &sz0);
    proj_siren_pt(cx, cy, x1, y1, z1, rot64, &sx1, &sy1, &sz1);
    int zm = (sz0 + sz1) >> 1;
    u32 col = (zm >= 6) ? col_front : ((zm >= -8) ? col_mid : col_back);
    int w = (zm >= 6) ? w_front : 1;
    op1f_paint_line(canvas, sx0, sy0, sx1, sy1, w, col);
}

static void draw_siren_ring3d(void* canvas, int cx, int cy, int rot64, int r, int y, int w_front, u32 col_front, u32 col_back) {
    for (int i = 0; i < 8; ++i) {
        int a0 = i << 3;
        int a1 = (i + 1) << 3;
        int x0 = (r * cos64_q10(a0)) >> 10;
        int z0 = (r * sin64_q10(a0)) >> 10;
        int x1 = (r * cos64_q10(a1)) >> 10;
        int z1 = (r * sin64_q10(a1)) >> 10;
        draw_siren_seg3d(canvas, cx, cy, rot64, x0, y, z0, x1, y, z1, w_front, col_front, COL_SILVER, col_back);
    }
}

static void draw_siren_horn3d(void* canvas, int cx, int cy, int rot64, int dir, int yt_top, int yt_bot, int ym_top, int ym_bot) {
    int tx = dir * 12;
    int mx = dir * 44;
    int bx = dir * 35;
    int tz = 7;
    int mz = 13;
    int bz = 10;
    int by_top = yt_top + (((ym_top - yt_top) * 43691) >> 16);
    int by_bot = yt_bot + (((ym_bot - yt_bot) * 43691) >> 16);

    // 4 flared corner ribs (throat -> mouth)
    draw_siren_seg3d(canvas, cx, cy, rot64, tx, yt_top, -tz, mx, ym_top, -mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    draw_siren_seg3d(canvas, cx, cy, rot64, tx, yt_top,  tz, mx, ym_top,  mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    draw_siren_seg3d(canvas, cx, cy, rot64, tx, yt_bot, -tz, mx, ym_bot, -mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    draw_siren_seg3d(canvas, cx, cy, rot64, tx, yt_bot,  tz, mx, ym_bot,  mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);

    // Rectangular mouth frame
    draw_siren_seg3d(canvas, cx, cy, rot64, mx, ym_top, -mz, mx, ym_top,  mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    draw_siren_seg3d(canvas, cx, cy, rot64, mx, ym_bot, -mz, mx, ym_bot,  mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    draw_siren_seg3d(canvas, cx, cy, rot64, mx, ym_top, -mz, mx, ym_bot, -mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    draw_siren_seg3d(canvas, cx, cy, rot64, mx, ym_top,  mz, mx, ym_bot,  mz, 2, COL_CREAM, COL_SILVER, COL_SLATE);

    // Inner rectangular baffle frame
    draw_siren_seg3d(canvas, cx, cy, rot64, bx, by_top, -bz, bx, by_top,  bz, 1, COL_SILVER, COL_SLATE, COL_DARK);
    draw_siren_seg3d(canvas, cx, cy, rot64, bx, by_bot, -bz, bx, by_bot,  bz, 1, COL_SILVER, COL_SLATE, COL_DARK);
    draw_siren_seg3d(canvas, cx, cy, rot64, bx, by_top, -bz, bx, by_bot, -bz, 1, COL_SILVER, COL_SLATE, COL_DARK);
    draw_siren_seg3d(canvas, cx, cy, rot64, bx, by_top,  bz, bx, by_bot,  bz, 1, COL_SILVER, COL_SLATE, COL_DARK);
}

static void draw_air_raid_siren_3d(void* canvas, int cx, int cy, u32 ms) {
    // Subtle calibrated crosshair behind the siren (matching Otherside)
    op1f_paint_line(canvas, cx - 88, cy, cx + 88, cy, 1, COL_DARK);
    op1f_paint_line(canvas, cx, cy - 68, cx, cy + 72, 1, COL_DARK);

    // Clean black mask behind rotor core & pole so thunderbolts emerge from horn mouths
    op1f_paint_box(canvas, cx - 14, cy - 26, 28, 88, COL_BG);

    int rot64 = (int)((ms >> 6) & 63u);

    // 1. 3D stepped octagonal pedestal & central pole
    draw_siren_ring3d(canvas, cx, cy, rot64, 16, 62, 2, COL_CREAM, COL_SLATE);
    draw_siren_ring3d(canvas, cx, cy, rot64, 11, 57, 2, COL_CREAM, COL_SLATE);
    for (int i = 0; i < 4; ++i) {
        int a = i << 4;
        int px = (4 * cos64_q10(a)) >> 10;
        int pz = (4 * sin64_q10(a)) >> 10;
        draw_siren_seg3d(canvas, cx, cy, rot64, px, 14, pz, px, 57, pz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    }
    draw_siren_ring3d(canvas, cx, cy, rot64, 6, 24, 1, COL_SILVER, COL_SLATE);
    draw_siren_ring3d(canvas, cx, cy, rot64, 6, 40, 1, COL_SILVER, COL_SLATE);

    // 2. 3D central rotor cylinder & louver rings
    draw_siren_ring3d(canvas, cx, cy, rot64, 12, -22, 2, COL_CREAM, COL_SLATE);
    draw_siren_ring3d(canvas, cx, cy, rot64, 12,  14, 2, COL_CREAM, COL_SLATE);
    draw_siren_ring3d(canvas, cx, cy, rot64, 12, -13, 1, COL_SILVER, COL_SLATE);
    draw_siren_ring3d(canvas, cx, cy, rot64, 12,  -4, 1, COL_SILVER, COL_SLATE);
    draw_siren_ring3d(canvas, cx, cy, rot64, 12,   5, 1, COL_SILVER, COL_SLATE);
    for (int i = 0; i < 8; ++i) {
        int a = i << 3;
        int rx = (12 * cos64_q10(a)) >> 10;
        int rz = (12 * sin64_q10(a)) >> 10;
        draw_siren_seg3d(canvas, cx, cy, rot64, rx, -22, rz, rx, 14, rz, 2, COL_CREAM, COL_SILVER, COL_SLATE);
    }

    // 3. 4x 3D rectangular megaphone horns (upper-L, lower-L, upper-R, lower-R)
    draw_siren_horn3d(canvas, cx, cy, rot64, -1, -20, -8, -32, -5);
    draw_siren_horn3d(canvas, cx, cy, rot64, -1,  -1, 11,  -3, 23);
    draw_siren_horn3d(canvas, cx, cy, rot64,  1, -20, -8, -32, -5);
    draw_siren_horn3d(canvas, cx, cy, rot64,  1,  -1, 11,  -3, 23);

    // 4. Red top beacon stem & node dot (matching Otherside node dot)
    int bx0, by0, bz0, bx1, by1, bz1;
    proj_siren_pt(cx, cy, 0, -22, 0, rot64, &bx0, &by0, &bz0);
    proj_siren_pt(cx, cy, 0, -29, 0, rot64, &bx1, &by1, &bz1);
    op1f_paint_line(canvas, bx0, by0, bx1, by1, 2, COL_E4);
    op1f_paint_box(canvas, bx1 - 2, by1 - 1, 5, 3, COL_E4);
    op1f_paint_box(canvas, bx1 - 1, by1 - 2, 3, 5, COL_E4);
}

static u32 fade_delay_color(u32 wet_energy, bool osc_on) {
    if (osc_on) return COL_E4;
    u32 peak = g_peak_wet_energy;
    if (peak < 256u) peak = 256u;
    if (wet_energy >= (peak >> 1)) return COL_E4;
    if (wet_energy >= (peak >> 2)) return OP1F_COLOUR(0x98, 0x1D, 0x12);
    if (wet_energy >= (peak >> 4)) return COL_E4_DARK;
    return COL_DARK;
}

// ---- Audio-Reactive Thunderbolt Waves radiating from Air Raid Siren to Screen Edges ----
static void draw_thunderbolt_side(
    void* canvas, int cx, int mid_y, int dir, int max_dist,
    u32 ph_base, int shp, int amp_base, u32 col, int base_r
) {
    constexpr int SEGS = 10;
    int px = cx + dir * 42;
    int py = mid_y;
    for (int s = 1; s <= SEGS; ++s) {
        int dist = 42 + (((max_dist - 42) * s * 6554) >> 16);
        int nx = cx + dir * dist;
        u32 ph = ph_base + (u32)(s * 0x19999999u);
        int32_t lfo = dubsiren_dsp::eval_lfo(ph, shp);
        int zig = (s & 1) ? 1 : -1;
        int scale_q8 = 44 + s * 42;
        int amp = (amp_base * scale_q8) >> 8;
        int ny = mid_y + zig * (amp >> 1) - ((lfo * amp) >> 16);
        int r = base_r + ((s * 3) >> 2);
        aa_begin();
        aa_line_scr(px, py, nx, ny, r);
        aa_flush(canvas, col);
        px = nx;
        py = ny;
    }
}

static void draw_lfo_ribbon_aa(void* canvas, int mid_y, int shp, int depth, int delay, int dly_time, bool tail_active, bool dly_arrived, u32 wet_energy) {
    u32 osc_a = g_ui_osc_amp;
    if (osc_a > 12000u) osc_a = 12000u;
    int osc_amp = 10 + (int)((osc_a * (u32)(24 + (depth >> 1))) >> 13);

    u32 dly_a = g_ui_dly_amp;
    if (dly_a > 12000u) dly_a = 12000u;
    int dly_amp = 8 + (int)((dly_a * (u32)(22 + (delay >> 1))) >> 13);

    bool show_osc = (g_ui_osc_on != 0u) && (g_ui_osc_amp > 16u);
    bool show_dly = (delay > 0) && dly_arrived && tail_active && (g_ui_dly_amp > 16u);

    // 1. Red DELAY thunderbolts: only while wet delay audio is audible
    if (show_dly) {
        u32 lag = (u32)(1 + dly_time) * 0x14000000u;
        u32 dly_ph = g_ui_dly_phase - lag;
        u32 dly_col = fade_delay_color(wet_energy, show_osc);
        draw_thunderbolt_side(canvas, 240, mid_y, -1, 224, dly_ph, shp, dly_amp, dly_col, 1);
        draw_thunderbolt_side(canvas, 240, mid_y,  1, 224, dly_ph, shp, dly_amp, dly_col, 1);
    }

    // 2. Ochre OSC thunderbolts: only while note is ON and sounding
    if (show_osc) {
        draw_thunderbolt_side(canvas, 240, mid_y, -1, 224, g_ui_lfo_phase, shp, osc_amp, COL_E2, 2);
        draw_thunderbolt_side(canvas, 240, mid_y,  1, 224, g_ui_lfo_phase, shp, osc_amp, COL_E2, 2);
    }
}

static void paint_ui(void* canvas, u32 where, u32 how, u32 shift, u32 ms, bool tail_active, bool dly_arrived, u32 tail_energy) {
    op1f_paint_box(canvas, 0, 0, 480, 224, COL_BG);

    int vals[8] = { 0, 4, 5, 50, 0, 62, 40, 72 };
    for (int i = 0; i < 8; ++i) {
        int v = 0;
        if (op1f_param_heard(&op1f_card_dubsiren, ASK_ENGINE, where, (unsigned)i, &v) == 0) {
            vals[i] = v;
        }
    }

    static const char* RATE_DIVS[10]  = { "1/1", "1/2", "1/4.", "1/4", "1/8.", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    static const char* DLY_DIVS[8]    = { "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/2" };
    char buf[24];

    int p_idx = vals[P_PRESET];
    if (p_idx < 0) p_idx = 0;
    if (p_idx > 5) p_idx = 5;

    int r_idx = vals[P_RATE];
    if (r_idx < 0) r_idx = 0;
    if (r_idx > 9) r_idx = 9;

    int d_idx = vals[P_TIME];
    if (d_idx < 0) d_idx = 0;
    if (d_idx > 7) d_idx = 7;

    int dly_val = vals[P_DELAY];
    if (dly_val < 0) dly_val = 0;
    if (dly_val > 100) dly_val = 100;

    int shp = g_lfo_shape;

    // 1. Thunderbolt OSC (ochre) & DELAY (red) lines radiating from air raid siren to screen edges
    draw_lfo_ribbon_aa(canvas, 100, shp, vals[P_DEPTH], dly_val, d_idx, tail_active, dly_arrived, tail_energy);

    // 2. Centered OP-1 Field 4-Horn Air Raid Siren
    draw_air_raid_siren_3d(canvas, 240, 112, ms);

    // 3. Clean 4-Corner Telemetry (20px uniform padding; E2/E3/E4 Quantizer-style: small caption on top, big value at bottom)
    constexpr int PAD_X = 20;
    constexpr int RIGHT_X = 480 - PAD_X;
    constexpr int TOP_Y = 20;
    constexpr int BOT_LBL_Y = 168;
    constexpr int BOT_VAL_Y = 186;

    // Top-Left (E1): Preset name
    draw_txt(canvas, PAD_X, TOP_Y, PRESETS[p_idx].name, COL_E1, 16, 3, 1);

    // Top-Right (E3): TIME caption on top, division value at bottom
    draw_txt_right(canvas, RIGHT_X, TOP_Y, "TIME", COL_E3, 12, 3, 1);
    draw_txt_right(canvas, RIGHT_X, TOP_Y + 16, DLY_DIVS[d_idx], COL_E3, 18, 3, 1);

    // Bottom-Left (E2): OSC RATE (primary) & DEPTH (Shift), small caption on top, big value at bottom
    u32 e2_prim = shift ? COL_E2_DARK : COL_E2;
    u32 e2_sec  = shift ? COL_E2      : COL_E2_DARK;
    int rate_lw = op_font_34::measure("OSC RATE", 12, 3);
    int rate_vw = op_font_34::measure(RATE_DIVS[r_idx], 18, 3);
    int rate_bw = (rate_lw > rate_vw) ? rate_lw : rate_vw;
    draw_txt(canvas, PAD_X, BOT_LBL_Y, "OSC RATE", e2_prim, 12, 3, 1);
    draw_txt(canvas, PAD_X, BOT_VAL_Y, RATE_DIVS[r_idx], e2_prim, 18, 3, 1);

    int depth_x = PAD_X + rate_bw + 18;
    draw_txt(canvas, depth_x, BOT_LBL_Y, "DEPTH", e2_sec, 12, 3, 1);
    put_int(buf, vals[P_DEPTH]);
    draw_txt(canvas, depth_x, BOT_VAL_Y, buf, e2_sec, 18, 3, 1);

    // Bottom-Right (E4): Single chained DELAY encoder (caption on top, big value at bottom)
    draw_txt_right(canvas, RIGHT_X, BOT_LBL_Y, "DELAY", COL_E4, 12, 3, 1);
    put_int(buf, dly_val);
    int b_len = 0;
    while (buf[b_len]) ++b_len;
    buf[b_len++] = '%';
    buf[b_len] = 0;
    draw_txt_right(canvas, RIGHT_X, BOT_VAL_Y, buf, COL_E4, 18, 3, 1);

    if (how & (u32)OP1F_SHOWN_OFF) {
        draw_txt_center(canvas, 240, BOT_VAL_Y, "BYPASSED", COL_E4, 12, 3, 1);
    }

    if (g_help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[6] = {
            { "E1",       COL_E1,    "PRESET / CLICK NEXT" },
            { "E2",       COL_E2,    "LFO RATE / CLICK RESET" },
            { "SHIFT+E2", COL_E2,    "LFO DEPTH / CLICK RESET" },
            { "E3",       COL_E3,    "DELAY TIME / CLICK RESET" },
            { "E4",       COL_E4,    "DELAY + SPRING + FB / RESET" },
            { "KEYS",     COL_CREAM, "TRIGGER SIREN" }
        };
        op_help_overlay::render(
            canvas, "DUB SIREN CONTROLS", HELP_ROWS, 6,
            op1f_paint_box, op1f_paint_line, op1f_paint_mask
        );
    }
}

extern "C" int dubsiren_input(const Op1fInput* ev) OP1F_NAMED("dubsiren_input");
extern "C" int dubsiren_input(const Op1fInput* ev) {
    if (!ev || !ev->mine) return 0;

    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 0u) {
        g_help_open = !g_help_open;
        return 1;
    }

    // Encoder clicks (54..57)
    if (ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) {
        if (ev->key == 54u) { // E1 click: cycle through presets
            g_pending_preset_next = 1;
            return 1;
        }
        if (ev->key == 55u) { // E2 click: reset Rate (or Depth with Shift)
            g_pending_reset_param = ev->shift ? P_DEPTH : P_RATE;
            return 1;
        }
        if (ev->key == 56u) { // E3 click: reset Delay Time
            g_pending_reset_param = P_TIME;
            return 1;
        }
        if (ev->key == 57u) { // E4 click: reset chained Delay
            g_pending_reset_param = P_DELAY;
            return 1;
        }
    }

    // Encoder turns: 1 detent = 1 single value step
    if (ev->what == OP1F_TURN && ev->key < 4u) {
        constexpr int STEP_UNIT = 1024;
        int enc = (int)ev->key;
        int acc = g_turn_accum[enc] + ev->turn;
        int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
        if (steps != 0) {
            acc -= steps * STEP_UNIT;
            g_pending_turn[enc] += steps;
            g_pending_turn_shift[enc] = ev->shift ? 1 : 0;
        }
        g_turn_accum[enc] = acc;
        return 1;
    }

    return 0;
}

extern "C" void dubsiren_frame(const Op1fFrame* now) OP1F_NAMED("dubsiren_frame");
extern "C" void dubsiren_frame(const Op1fFrame* now) {
    if (!now || now->bytes < (u32)FRAME_LEVEL_4) return;
    if (!g_stood) {
        if (op1f_page_stand_in(&op1f_card_dubsiren, ASK_ENGINE, 0)) g_stood = 1;
    }
    u32 riding = op1f_riding(&op1f_card_dubsiren, ASK_ENGINE);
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

    if (g_pending_preset_next) {
        g_pending_preset_next = 0;
        int cp = 0;
        if (op1f_param_heard(&op1f_card_dubsiren, ASK_ENGINE, where, P_PRESET, &cp) == 0) {
            ++cp;
            if (cp > 5 || cp < 0) cp = 0;
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_PRESET, cp);
        }
    }

    for (int enc = 0; enc < 4; ++enc) {
        int dt = g_pending_turn[enc];
        if (dt != 0) {
            g_pending_turn[enc] = 0;
            int sh = g_pending_turn_shift[enc];
            int pid = -1, vmin = 0, vmax = 100;
            bool wrap = false;
            if (enc == 0)      { pid = P_PRESET; vmin = 0; vmax = 5; wrap = true; }
            else if (enc == 1) { pid = sh ? P_DEPTH : P_RATE; vmin = 0; vmax = sh ? 100 : 9; }
            else if (enc == 2) { pid = P_TIME;   vmin = 0; vmax = 7; }
            else if (enc == 3) { pid = P_DELAY;  vmin = 0; vmax = 100; }
            if (pid >= 0) {
                int v = 0;
                if (op1f_param_heard(&op1f_card_dubsiren, ASK_ENGINE, where, (unsigned)pid, &v) == 0) {
                    v += dt;
                    if (wrap) {
                        int span = vmax - vmin + 1;
                        while (v < vmin) v += span;
                        while (v > vmax) v -= span;
                    } else {
                        if (v < vmin) v = vmin;
                        if (v > vmax) v = vmax;
                    }
                    op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, (unsigned)pid, v);
                }
            }
        }
    }

    int cur_preset = 0;
    if (op1f_param_heard(&op1f_card_dubsiren, ASK_ENGINE, where, P_PRESET, &cur_preset) == 0) {
        if (cur_preset < 0) cur_preset = 0;
        if (cur_preset > 5) cur_preset = 5;
        if (g_last_preset < 0) {
            g_last_preset = cur_preset;
            g_lfo_shape     = PRESETS[cur_preset].shape;
            g_env_mod       = PRESETS[cur_preset].env_mod;
            g_lfo_reset     = PRESETS[cur_preset].lfo_reset;
            g_trem_50       = PRESETS[cur_preset].trem_spread;
            g_stereo_spread = PRESETS[cur_preset].trem_spread;
        } else if (cur_preset != g_last_preset) {
            g_last_preset = cur_preset;
            const SirenPreset& p = PRESETS[cur_preset];
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_RATE,   p.rate);
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_TIME,   p.dly_time);
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_DELAY,  p.delay);
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_DEPTH,  p.depth);
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_SPRING, p.delay);
            op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, P_FB,     p.fb);
            g_lfo_shape     = p.shape;
            g_env_mod       = p.env_mod;
            g_lfo_reset     = p.lfo_reset;
            g_trem_50       = p.trem_spread;
            g_stereo_spread = p.trem_spread;
        }
    }

    int rp = g_pending_reset_param;
    if (rp >= 0) {
        g_pending_reset_param = -1;
        int def_val = 0;
        if (rp == P_RATE) def_val = 4;      // 1/8.
        else if (rp == P_TIME) def_val = 5; // 1/8.
        else if (rp == P_DELAY) def_val = 50; // 50%
        else if (rp == P_DEPTH) def_val = 62; // 62
        op1f_param_set(&op1f_card_dubsiren, ASK_ENGINE, where, (unsigned)rp, def_val);
    }

    int fx_dly = 0, fx_time = 0;
    if (op1f_param_heard(&op1f_card_dubsiren, ASK_ENGINE, where, P_DELAY, &fx_dly) == 0) {
        if (fx_dly < 0) fx_dly = 0;
        if (fx_dly > 100) fx_dly = 100;
        g_fx_delay = fx_dly;
        int spr = (g_lfo_shape == 6) ? (fx_dly == 0 ? 0 : fx_dly * 2 + 15) : fx_dly;
        if (spr > 100) spr = 100;
        g_fx_spring = spr;
        int fb = (fx_dly <= 0) ? 0 : (30 + ((fx_dly * 70 * 655 + 32768) >> 16));
        if (fb > 100) fb = 100;
        g_fx_fb = fb;
    }
    if (op1f_param_heard(&op1f_card_dubsiren, ASK_ENGINE, where, P_TIME, &fx_time) == 0) {
        g_fx_time = fx_time;
    }

    if ((g_block_counter - g_last_voice_block) > 4u) {
        g_ui_osc_on = 0u;
        g_ui_osc_amp = 0u;
    }

    u32 dms = now->ms - g_prev_frame_ms;
    g_prev_frame_ms = now->ms;
    if (dms > 100u) dms = 16u;
    u32 wet_energy = (g_stage_mem != nullptr) ? g_stage_mem->wet_energy : 0u;
    bool tail_active = (wet_energy >= 64u);
    u32 osc_on = g_ui_osc_on;
    if (osc_on && !g_prev_osc_on && !tail_active) {
        g_dly_wait_ms = 0u;
        g_peak_wet_energy = 64u;
    }
    g_prev_osc_on = osc_on;
    if (osc_on || tail_active) {
        g_dly_wait_ms += dms;
        if (wet_energy > g_peak_wet_energy) g_peak_wet_energy = wet_energy;
    } else {
        g_dly_wait_ms = 0u;
    }
    bool dly_arrived = tail_active || (osc_on && g_dly_wait_ms >= g_ui_dly_ms);

    if (osc_on) {
        g_ui_dly_phase = g_ui_lfo_phase;
    } else if (tail_active) {
        g_ui_dly_phase += dms * 5368709u; // keep delay thunderbolts moving during tail
    }

    if (now->page == &op1f_card_dubsiren && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) {
        paint_ui(now->canvas, where, how, now->shift, now->ms, tail_active, dly_arrived, wet_energy);
    }
}
