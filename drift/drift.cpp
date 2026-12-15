#include "build_r3_card.h"
#include "../op_font_34.h"
#include "../op_help_overlay.h"

typedef unsigned int u32;

extern "C" const Op1fCard op1f_card_drift OP1F_NAMED("op1f_card_drift");

extern "C" {
void drift_tick(const Op1fTick* now) OP1F_NAMED("drift_tick");
int  drift_key(const Op1fKey* event) OP1F_NAMED("drift_key");
void drift_run(unsigned host, unsigned how) OP1F_NAMED("drift_run");
int  drift_playing(unsigned host) OP1F_NAMED("drift_playing");
void drift_frame(const Op1fFrame* now) OP1F_NAMED("drift_frame");
int  drift_input(const Op1fInput* ev) OP1F_NAMED("drift_input");
void drift_option_changed(unsigned option, unsigned value) OP1F_NAMED("drift_option_changed");
}

#ifdef OP1F_HOST
extern "C" {
int op1f_option(const Op1fCard* card, unsigned option);
int op1f_option_set(const Op1fCard* card, unsigned option, unsigned value);
}
#else
extern "C" {
int op1f_option(const Op1fCard* card, unsigned option) OP1F_NAMED("op1f_option") __attribute__((weak));
int op1f_option_set(const Op1fCard* card, unsigned option, unsigned value) OP1F_NAMED("op1f_option_set") __attribute__((weak));
}
#endif

namespace {

constexpr int NUM_STEPS = 32;
constexpr int NUM_ROWS  = 16;
constexpr int PULSES_PER_STEP = 24; // 1/16 note (96 PPQN / 4)
constexpr int STEP_UNIT = 1024;
constexpr int BASE_NOTE = 53;       // F3 (first 16 keys of OP-1 Field keybed: F3..G#4)

enum PlayDir {
    DIR_FWD = 0,
    DIR_REV = 1,
    DIR_PINGPONG = 2
};


enum SwingMode {
    SWING_FUNK   = 0,
    SWING_JAZZ   = 1,
    SWING_SAMBA  = 2,
    SWING_CUMBIA = 3,
    SWING_BROKEN = 4
};

constexpr int NUM_SWING_MODES = 5;

constexpr int NUM_SWINGS = 11;
constexpr int SWING_PCT[NUM_SWINGS] = {
    0, 10, 20, 33, 40, 50, 60, 67, 75, 85, 100
};

// OP-1 Field palette.svg
constexpr unsigned BLACK      = OP1F_COLOUR(0x00, 0x00, 0x00);
constexpr unsigned CREAM      = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
constexpr unsigned SILVER     = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
constexpr unsigned SLATE      = OP1F_COLOUR(0x68, 0x73, 0x7D);
constexpr unsigned DARK_SLATE = OP1F_COLOUR(0x23, 0x2D, 0x36);
constexpr unsigned GRID_DARK  = OP1F_COLOUR(0x13, 0x19, 0x1F);
constexpr unsigned PLUM       = OP1F_COLOUR(0x47, 0x2D, 0x3C);
constexpr unsigned BLUE       = OP1F_COLOUR(0x4A, 0x77, 0x9D);
constexpr unsigned OCHRE      = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
constexpr unsigned RED        = OP1F_COLOUR(0xE6, 0x2E, 0x1B);
constexpr unsigned DARK_RED   = OP1F_COLOUR(0x5E, 0x15, 0x0D);

struct StepCell {
    bool active;
    unsigned char note;
    signed char nudge; // -12..+12 per-note/step drift
};

struct DriftState {
    bool running;
    bool hold;
    bool erase_mode;
    int pattern_len;     // 1..32
    int cursor_step;     // 0..31
    int cursor_row;      // 0..15
    int play_step;       // 0..31
    int prev_step;       // 0..31
    int play_dir;        // DIR_FWD, DIR_REV, DIR_PINGPONG
    int pingpong_dir;    // +1 or -1
    int row_swing[NUM_ROWS]; // 50..75 (%) per-row swing
    int row_swing_mode[NUM_ROWS]; // SWING_FUNK..SWING_BROKEN
    int row_nudge[NUM_ROWS]; // -12..+12 pulses per-row drift/nudge
    bool row_mute[NUM_ROWS];
    unsigned pulse_accum;
    int held_keys;
    int turn_accum[4];
    unsigned last_mode;
    bool stand_in_set;
    int len_flash_frames;
    int swing_flash_frames;
    bool swing_flash_all;
    bool global_edit;
    bool global_swing_style;
    bool decouple_swing_vel;
    bool options_inited;
    bool swing_style_dirty;
    bool vel_accent_dirty;
    bool preset_open;
    bool help_open;
    int preset_cursor;

    StepCell grid[NUM_STEPS][NUM_ROWS];
    int row_sounding[NUM_ROWS];  // -1 if silent, else 0..127 MIDI note
    bool live_note_on[128];     // true if live MIDI note is currently sounding
};

struct DriftPreset {
    bool used;
    char name[12];
    int pattern_len;
    int row_swing[NUM_ROWS];
    int row_swing_mode[NUM_ROWS];
    int row_nudge[NUM_ROWS];
    bool row_mute[NUM_ROWS];
    StepCell grid[NUM_STEPS][NUM_ROWS];
};

DriftPreset g_presets[8];
bool g_presets_inited = false;

DriftState g_st = {
    false,
    false,
    false,
    16,
    0,
    15,
    0,
    0,
    DIR_FWD,
    1,
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {false,false,false,false,false,false,false,false,false,false,false,false,false,false,false,false},
    0u,
    0,
    {0, 0, 0, 0},
    0u,
    false,
    0,
    0,
    false,
    false,
    false,
    false,
    false,
    false,
    false,
    false,
    false,
    0,
    {},
    {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {}
};

static inline int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int wrap_mod(int v, int m) {
    if (m <= 0) return 0;
    while (v < 0) v += m;
    while (v >= m) v -= m;
    return v;
}

static inline unsigned div100_u32(unsigned x) {
    return (x * 10486u) >> 20;
}

static inline int note_to_row(unsigned note) {
    int r = wrap_mod((int)(note & 0x7Fu) - BASE_NOTE, NUM_ROWS);
    return (NUM_ROWS - 1) - r;
}

static inline unsigned char row_to_note(int row) {
    return (unsigned char)(BASE_NOTE + (NUM_ROWS - 1 - clamp_i(row, 0, NUM_ROWS - 1)));
}

static void stop_row_locked(int r) {
    if (g_st.row_sounding[r] >= 0) {
        (void)op1f_note_off(&op1f_card_drift, (unsigned)g_st.row_sounding[r], 0u);
        g_st.row_sounding[r] = -1;
    }
}

static void stop_all_locked() {
    for (int r = 0; r < NUM_ROWS; ++r) {
        stop_row_locked(r);
    }
}

static void enforce_mix_silence_locked() {
    for (int r = 0; r < NUM_ROWS; ++r) {
        if (g_st.row_mute[r]) {
            stop_row_locked(r);
        }
    }
}

static unsigned row_swing_vel(int step, int r) {
    int sw_pct = SWING_PCT[clamp_i(g_st.row_swing[r], 0, NUM_SWINGS - 1)];
    if (!g_st.decouple_swing_vel && sw_pct <= 0) return 100u;
    int mode = clamp_i(g_st.row_swing_mode[r], 0, NUM_SWING_MODES - 1);
    static const int GROOVE_VEL[NUM_SWING_MODES][4] = {
        { 118, 72, 105,  82 },
        { 112, 76, 122,  80 },
        { 127, 75,  40, 112 },
        { 127, 45, 115,  65 },
        { 118, 65, 108,  78 }
    };
    int depth_pct = g_st.decouple_swing_vel ? 100 : sw_pct;
    int delta = GROOVE_VEL[mode][step & 3] - 100;
    int mag = (delta < 0) ? -delta : delta;
    int adj = (int)div100_u32((unsigned)(mag * depth_pct));
    int vel = 100 + ((delta < 0) ? -adj : adj);
    return (unsigned)clamp_i(vel, 1, 127);
}

static void fire_row_cell_locked(int step, int r) {
    if (step < 0 || step >= g_st.pattern_len) return;
    if (g_st.row_mute[r]) {
        stop_row_locked(r);
        return;
    }
    const StepCell& c = g_st.grid[step][r];
    if (c.active) {
        stop_row_locked(r);
        unsigned n = c.note & 0x7Fu;
        unsigned vel = row_swing_vel(step, r);
        if (op1f_note_on(&op1f_card_drift, n, vel, 0u)) {
            g_st.row_sounding[r] = (int)n;
        }
    } else {
        stop_row_locked(r);
    }
}

static int step_after(int step, int dir, int pp_dir, int len) {
    if (len <= 1) return 0;
    if (dir == DIR_FWD) return wrap_mod(step + 1, len);
    if (dir == DIR_REV) return wrap_mod(step - 1, len);
    int next = step + pp_dir;
    if (next >= len) return len - 2;
    if (next < 0) return 1;
    return clamp_i(next, 0, len - 1);
}

static void advance_play_step_locked() {
    int len = clamp_i(g_st.pattern_len, 1, NUM_STEPS);
    g_st.prev_step = g_st.play_step;
    if (len <= 1) {
        g_st.play_step = 0;
        return;
    }
    if (g_st.play_dir == DIR_FWD) {
        g_st.play_step = wrap_mod(g_st.play_step + 1, len);
    } else if (g_st.play_dir == DIR_REV) {
        g_st.play_step = wrap_mod(g_st.play_step - 1, len);
    } else {
        int next = g_st.play_step + g_st.pingpong_dir;
        if (next >= len) {
            g_st.pingpong_dir = -1;
            next = len - 2;
        } else if (next < 0) {
            g_st.pingpong_dir = 1;
            next = 1;
        }
        g_st.play_step = clamp_i(next, 0, len - 1);
    }
}

static int row_swing_pulses(int step, int r) {
    int sw_pct = SWING_PCT[clamp_i(g_st.row_swing[r], 0, NUM_SWINGS - 1)];
    if (sw_pct <= 0) return 0;
    int mode = clamp_i(g_st.row_swing_mode[r], 0, NUM_SWING_MODES - 1);
    if (mode == SWING_JAZZ) {
        if ((step & 3) != 2) return 0;
        return (int)div100_u32(((unsigned)(PULSES_PER_STEP * 2) * (unsigned)sw_pct + 100u) >> 1);
    }
    if (mode == SWING_SAMBA || mode == SWING_CUMBIA || mode == SWING_BROKEN) {
        static const int GROOVE_PCT[3][4] = {
            { 0, 33, -8, -25 },
            { 0, -8,  8,  14 },
            { 0, 60, 40,  20 }
        };
        int s_pct = GROOVE_PCT[mode - SWING_SAMBA][step & 3];
        if (s_pct == 0) return 0;
        unsigned depth_pct = (unsigned)sw_pct;
        unsigned mag_pct = (unsigned)(s_pct < 0 ? -s_pct : s_pct);
        unsigned scaled_pct = div100_u32(mag_pct * depth_pct);
        int pulses = (int)div100_u32(PULSES_PER_STEP * scaled_pct);
        return (s_pct < 0) ? -pulses : pulses;
    }
    if ((step & 1) == 0) return 0;
    return (int)div100_u32((PULSES_PER_STEP * (unsigned)sw_pct + 100u) >> 1);
}

static void int_to_str(char* out, int val, bool show_plus, char suffix) {
    int idx = 0;
    if (val < 0) {
        out[idx++] = '-';
        val = -val;
    } else if (show_plus && val > 0) {
        out[idx++] = '+';
    }
    int h = 0;
    while (val >= 100) { val -= 100; ++h; }
    int t = 0;
    while (val >= 10) { val -= 10; ++t; }
    if (h > 0) {
        out[idx++] = (char)('0' + h);
        out[idx++] = (char)('0' + t);
    } else if (t > 0) {
        out[idx++] = (char)('0' + t);
    }
    out[idx++] = (char)('0' + val);
    if (suffix) out[idx++] = suffix;
    out[idx] = 0;
}

static void format_swing_str(char* out, int swing_idx, int mode) {
    (void)mode;
    int pct = SWING_PCT[clamp_i(swing_idx, 0, NUM_SWINGS - 1)];
    int_to_str(out, pct, false, '%');
}

static void paint_dot(void* canvas, int cx, int cy, unsigned col) {
    op1f_paint_box(canvas, cx - 2, cy - 3, 5, 7, col);
    op1f_paint_box(canvas, cx - 3, cy - 2, 7, 5, col);
}

static void toggle_cell_at_cursor_locked() {
    StepCell& cell = g_st.grid[g_st.cursor_step][g_st.cursor_row];
    cell.active = !cell.active;
    if (cell.active && cell.note == 0) {
        cell.note = row_to_note(g_st.cursor_row);
    }
}

static void init_presets_once() {
    if (g_presets_inited) return;
    g_presets_inited = true;
    static const char* NAMES[8] = {
        "USER 1", "USER 2", "USER 3", "USER 4",
        "USER 5", "USER 6", "USER 7", "USER 8"
    };
    for (int p = 0; p < 8; ++p) {
        DriftPreset& pr = g_presets[p];
        pr.used = false;
        for (int i = 0; i < 12; ++i) pr.name[i] = NAMES[p][i];
        pr.pattern_len = 16;
        for (int r = 0; r < NUM_ROWS; ++r) {
            pr.row_swing[r] = 0;
            pr.row_swing_mode[r] = SWING_FUNK;
            pr.row_nudge[r] = 0;
            pr.row_mute[r] = false;
            for (int s = 0; s < NUM_STEPS; ++s) {
                pr.grid[s][r].active = false;
                pr.grid[s][r].note = row_to_note(r);
                pr.grid[s][r].nudge = 0;
            }
        }
    }
}

static void save_preset_locked(int slot) {
    init_presets_once();
    slot = clamp_i(slot, 0, 7);
    DriftPreset& pr = g_presets[slot];
    pr.used = true;
    pr.pattern_len = g_st.pattern_len;
    for (int r = 0; r < NUM_ROWS; ++r) {
        pr.row_swing[r] = g_st.row_swing[r];
        pr.row_swing_mode[r] = g_st.row_swing_mode[r];
        pr.row_nudge[r] = g_st.row_nudge[r];
        pr.row_mute[r] = g_st.row_mute[r];
        for (int s = 0; s < NUM_STEPS; ++s) {
            pr.grid[s][r] = g_st.grid[s][r];
        }
    }
}

static void load_preset_locked(int slot) {
    init_presets_once();
    slot = clamp_i(slot, 0, 7);
    const DriftPreset& pr = g_presets[slot];
    if (!pr.used) return;
    stop_all_locked();
    g_st.pattern_len = clamp_i(pr.pattern_len, 1, NUM_STEPS);
    for (int r = 0; r < NUM_ROWS; ++r) {
        g_st.row_swing[r] = clamp_i(pr.row_swing[r], 0, NUM_SWINGS - 1);
        g_st.row_swing_mode[r] = clamp_i(pr.row_swing_mode[r], 0, NUM_SWING_MODES - 1);
        g_st.row_nudge[r] = pr.row_nudge[r];
        g_st.row_mute[r] = pr.row_mute[r];
        for (int s = 0; s < NUM_STEPS; ++s) {
            g_st.grid[s][r] = pr.grid[s][r];
        }
    }
    if (g_st.cursor_step >= g_st.pattern_len) g_st.cursor_step = 0;
    if (g_st.play_step >= g_st.pattern_len) g_st.play_step = 0;
}


static void paint_preset_overlay(void* canvas) {
    init_presets_once();
    constexpr int OX = 56;
    constexpr int OY = 20;
    constexpr int OW = 368;
    constexpr int OH = 184;

    op1f_paint_box(canvas, OX, OY, OW, OH, CREAM);
    op1f_paint_box(canvas, OX + 2, OY + 2, OW - 4, OH - 4, BLACK);

    op_font_34::paint_aa(canvas, OX + 14, OY + 10, "PRESETS", CREAM, 14, 3, 1, op1f_paint_mask);
    op1f_paint_line(canvas, OX + 10, OY + 30, OX + OW - 10, OY + 30, 1, DARK_SLATE);

    char num[8];
    for (int i = 0; i < 8; ++i) {
        int ry = OY + 36 + i * 16;
        bool sel = (i == g_st.preset_cursor);
        if (sel) {
            op1f_paint_box(canvas, OX + 10, ry - 1, OW - 20, 15, BLUE);
        }
        num[0] = (char)('1' + i);
        num[1] = 0;
        unsigned col = sel ? CREAM : (g_presets[i].used ? SILVER : DARK_SLATE);
        op_font_34::paint_aa(canvas, OX + 18, ry + 1, num, col, 12, 3, 1, op1f_paint_mask);
        op_font_34::paint_aa(canvas, OX + 40, ry + 1, g_presets[i].name, col, 12, 3, 1, op1f_paint_mask);
        if (g_presets[i].used) {
            int_to_str(num, g_presets[i].pattern_len, false, 0);
            int lw = op_font_34::measure(num, 12, 3);
            op_font_34::paint_aa(canvas, OX + OW - 20 - lw, ry + 1, num, sel ? CREAM : SLATE, 12, 3, 1, op1f_paint_mask);
        } else {
            int lw = op_font_34::measure("EMPTY", 12, 3);
            op_font_34::paint_aa(canvas, OX + OW - 20 - lw, ry + 1, "EMPTY", sel ? CREAM : DARK_SLATE, 12, 3, 1, op1f_paint_mask);
        }
    }

    op1f_paint_line(canvas, OX + 10, OY + OH - 24, OX + OW - 10, OY + OH - 24, 1, DARK_SLATE);
    op_font_34::paint_aa(canvas, OX + 14, OY + OH - 17, "E1 LOAD   E4 SAVE   E3 EXIT", SLATE, 10, 3, 1, op1f_paint_mask);
}

static void paint_outline_box(void* canvas, int x, int y, int w, int h, unsigned col) {
    op1f_paint_line(canvas, x, y, x + w - 1, y, 1, col);
    op1f_paint_line(canvas, x, y + h - 1, x + w - 1, y + h - 1, 1, col);
    op1f_paint_line(canvas, x, y, x, y + h - 1, 1, col);
    op1f_paint_line(canvas, x + w - 1, y, x + w - 1, y + h - 1, 1, col);
}

static void render_ui(void* canvas, unsigned shift_held) {
    op1f_paint_box(canvas, 0, 0, 480, 224, BLACK);

    char buf[20];
    int row = g_st.cursor_row;

    // Top header bar (y = 4..24, h = 20 — native pill height)
    constexpr int HDR_Y = 4;
    constexpr int HDR_H = 20;
    constexpr int GX = 10;
    constexpr int GY = 32;
    constexpr int ROW_H = 12;
    constexpr int GH = (NUM_ROWS - 1) * ROW_H; // 180 px (y = 32..212)
    constexpr int vis_steps = 16;
    constexpr int col_w = 23;
    constexpr int gw = vis_steps * col_w; // 368 px
    constexpr int px_scale = 981;
    constexpr int SX = 406;
    constexpr int COL_DIV_X = 430;
    constexpr int DX = 454;

    // Top-left [PLAY] (20px native pill: hollow bright red when stopped, filled red + black text when triggered)
    int play_tw = op_font_34::measure("PLAY", 12, 3);
    int play_bw = play_tw + 14;
    if (g_st.hold) {
        op1f_paint_box(canvas, GX, HDR_Y, play_bw, HDR_H, RED);
        op_font_34::paint_aa(canvas, GX + 7, HDR_Y + 4, "PLAY", BLACK, 12, 3, 1, op1f_paint_mask);
    } else {
        paint_outline_box(canvas, GX, HDR_Y, play_bw, HDR_H, RED);
        op_font_34::paint_aa(canvas, GX + 7, HDR_Y + 4, "PLAY", RED, 12, 3, 1, op1f_paint_mask);
    }

    int_to_str(buf, g_st.pattern_len, false, 0);
    int len_i = 0;
    while (buf[len_i]) ++len_i;
    static const char STEPS_SFX[] = " STEPS";
    for (int k = 0; STEPS_SFX[k]; ++k) buf[len_i++] = STEPS_SFX[k];
    buf[len_i] = 0;
    unsigned len_col = (g_st.len_flash_frames > 0) ? RED : SLATE;
    int len_bx = GX + play_bw + 10;
    op_font_34::paint_aa(canvas, len_bx, HDR_Y + 4, buf, len_col, 12, 3, 1, op1f_paint_mask);

    // Vertical divider between Swing and Drift columns
    op1f_paint_line(canvas, COL_DIV_X, GY, COL_DIV_X, GY + GH, 1, DARK_SLATE);

    // Top-right Drift column: full-column SILVER filled box (x = 431..477) with bold BLACK stacked arrows
    constexpr int col_bw = 47;
    constexpr int dr_bx = 431;
    op1f_paint_box(canvas, dr_bx, HDR_Y, col_bw, HDR_H, SILVER);
    int ay_top = HDR_Y + 5;
    int ay_bot = HDR_Y + 14;
    op1f_paint_line(canvas, DX - 10, ay_top, DX + 10, ay_top, 2, BLACK);
    op1f_paint_line(canvas, DX - 10, ay_top, DX - 5, ay_top - 4, 2, BLACK);
    op1f_paint_line(canvas, DX - 10, ay_top, DX - 5, ay_top + 4, 2, BLACK);
    op1f_paint_line(canvas, DX - 10, ay_bot, DX + 10, ay_bot, 2, BLACK);
    op1f_paint_line(canvas, DX + 10, ay_bot, DX + 5, ay_bot - 4, 2, BLACK);
    op1f_paint_line(canvas, DX + 10, ay_bot, DX + 5, ay_bot + 4, 2, BLACK);

    // Top-right Swing column: full-column OCHRE filled box (x = 383..429) with bold BLACK "SW", unboxed style to its left
    static const char* SWING_HDR_MODES[NUM_SWING_MODES] = { "FUNK", "JAZZ", "SAMBA", "CUMBIA", "BROKEN" };
    const char* mode_txt = SWING_HDR_MODES[clamp_i(g_st.row_swing_mode[row], 0, NUM_SWING_MODES - 1)];
    int sw_lbl_tw = op_font_34::measure("SW", 12, 3);
    constexpr int sw_box_x = 383;
    op1f_paint_box(canvas, sw_box_x, HDR_Y, col_bw, HDR_H, OCHRE);
    op_font_34::paint_aa(canvas, SX - (sw_lbl_tw >> 1), HDR_Y + 4, "SW", BLACK, 12, 3, 2, op1f_paint_mask);

    int mode_tw = op_font_34::measure(mode_txt, 12, 3);
    op_font_34::paint_aa(canvas, sw_box_x - 8 - mode_tw, HDR_Y + 4, mode_txt, OCHRE, 12, 3, 1, op1f_paint_mask);

    // 16-step paged view when pattern_len > 16 (fixed at horizontal center 240)
    int page = 0;
    if (g_st.pattern_len > 16) {
        int follow_step = (g_st.running && g_st.hold) ? g_st.play_step : g_st.cursor_step;
        if (follow_step >= 16) page = 1;
        const char* pg_txt = (page == 0) ? "1/2" : "2/2";
        int pg_tw = op_font_34::measure(pg_txt, 12, 3);
        int pg_bx = 240 - (pg_tw >> 1);
        op_font_34::paint_aa(canvas, pg_bx, HDR_Y + 4, pg_txt, SILVER, 12, 3, 1, op1f_paint_mask);
    }
    int step_base = page * 16;
    int page_active_steps = clamp_i(g_st.pattern_len - step_base, 0, vis_steps);
    (void)gw;

    bool show_brackets = (shift_held != 0u) && g_st.global_edit;

    for (int r = 0; r < NUM_ROWS; ++r) {
        int y = GY + r * ROW_H;
        int split_x = GX + page_active_steps * col_w;
        bool muted = g_st.row_mute[r];
        bool row_hi = (!show_brackets && r == g_st.cursor_row);
        // Brighter horizontal lines at rows 1, 5, 9, 13 from bottom up (r = 15, 11, 7, 3)
        unsigned base_col = (((15 - r) & 3) == 0) ? DARK_SLATE : GRID_DARK;
        unsigned line_col = muted ? BLACK : (row_hi ? BLUE : base_col);
        if (page_active_steps > 0) {
            op1f_paint_line(canvas, GX, y, split_x, y, 1, line_col);
        }
    }

    for (int s = 0; s <= vis_steps; ++s) {
        int abs_s = step_base + s;
        int x = GX + s * col_w;
        if (abs_s > g_st.pattern_len) {
            if ((s & 3) == 0 && s > 0) {
                op1f_paint_line(canvas, x, GY, x, GY + GH, 1, DARK_SLATE);
            }
            continue;
        }
        unsigned col = GRID_DARK;
        if (s < vis_steps && abs_s == g_st.play_step) col = RED;
        else if (s < vis_steps && show_brackets && abs_s == g_st.cursor_step) col = BLUE;
        else if ((s & 3) == 0 && s > 0) col = DARK_SLATE;
        op1f_paint_line(canvas, x, GY, x, GY + GH, 1, col);
    }

    // Blue cursor crosshair box at (cursor_step, cursor_row) if on current page
    int cur_y = GY + g_st.cursor_row * ROW_H;
    if (g_st.cursor_step >= step_base && g_st.cursor_step < step_base + vis_steps) {
        int cur_x = GX + (g_st.cursor_step - step_base) * col_w;
        op1f_paint_line(canvas, cur_x - 5, cur_y - 5, cur_x + 5, cur_y - 5, 1, BLUE);
        op1f_paint_line(canvas, cur_x - 5, cur_y + 5, cur_x + 5, cur_y + 5, 1, BLUE);
        op1f_paint_line(canvas, cur_x - 5, cur_y - 5, cur_x - 5, cur_y + 5, 1, BLUE);
        op1f_paint_line(canvas, cur_x + 5, cur_y - 5, cur_x + 5, cur_y + 5, 1, BLUE);
    }

    // Active step dots (ochre while SWING is being edited, dark slate if muted or outside pattern)
    for (int s = 0; s < vis_steps; ++s) {
        int abs_s = step_base + s;
        for (int r = 0; r < NUM_ROWS; ++r) {
            if (g_st.grid[abs_s][r].active) {
                bool muted = g_st.row_mute[r];
                bool swing_hi = (g_st.swing_flash_frames > 0) && (g_st.swing_flash_all || r == g_st.cursor_row);
                unsigned dot_col = (abs_s >= g_st.pattern_len || muted)
                    ? DARK_SLATE
                    : (swing_hi ? OCHRE : CREAM);
                int total_off = clamp_i(row_swing_pulses(abs_s, r) + g_st.row_nudge[r] + (int)g_st.grid[abs_s][r].nudge, -23, 47);
                int off_px = (total_off >= 0) ? ((total_off * px_scale) >> 10) : -(((-total_off) * px_scale) >> 10);
                int cx = GX + s * col_w + off_px;
                paint_dot(canvas, cx, GY + r * ROW_H, dot_col);
            }
        }
    }

    // Right-hand SWING (OCHRE, centered at SX) & DRIFT (SILVER, centered at DX) columns
    if (show_brackets) {
        op1f_paint_line(canvas, SX - 8, GY, SX + 8, GY, 1, OCHRE);
        op1f_paint_line(canvas, SX, GY, SX, GY + GH, 1, OCHRE);
        op1f_paint_line(canvas, SX - 8, GY + GH, SX + 8, GY + GH, 1, OCHRE);

        int cy = GY + (GH >> 1);
        op1f_paint_box(canvas, SX - 22, cy - 12, 44, 24, OCHRE);
        op1f_paint_box(canvas, SX - 21, cy - 11, 42, 22, BLACK);
        format_swing_str(buf, g_st.row_swing[row], g_st.row_swing_mode[row]);
        int sw = op_font_34::measure(buf, 12, 3);
        op_font_34::paint_aa(canvas, SX - (sw >> 1), cy - 6, buf, OCHRE, 12, 3, 1, op1f_paint_mask);

        op1f_paint_line(canvas, DX - 8, GY, DX + 8, GY, 1, SILVER);
        op1f_paint_line(canvas, DX, GY, DX, GY + GH, 1, SILVER);
        op1f_paint_line(canvas, DX - 8, GY + GH, DX + 8, GY + GH, 1, SILVER);

        op1f_paint_box(canvas, DX - 20, cy - 12, 40, 24, SILVER);
        op1f_paint_box(canvas, DX - 19, cy - 11, 38, 22, BLACK);
        int_to_str(buf, g_st.row_nudge[row], true, 0);
        int dw = op_font_34::measure(buf, 12, 3);
        op_font_34::paint_aa(canvas, DX - (dw >> 1), cy - 6, buf, SILVER, 12, 3, 1, op1f_paint_mask);
    } else {
        int val_y = clamp_i(cur_y - 6, GY, GY + GH - 12);
        format_swing_str(buf, g_st.row_swing[row], g_st.row_swing_mode[row]);
        int sw = op_font_34::measure(buf, 12, 3);
        op_font_34::paint_aa(canvas, SX - (sw >> 1), val_y, buf, OCHRE, 12, 3, 1, op1f_paint_mask);

        int_to_str(buf, g_st.row_nudge[row], true, 0);
        int dw = op_font_34::measure(buf, 12, 3);
        op_font_34::paint_aa(canvas, DX - (dw >> 1), val_y, buf, SILVER, 12, 3, 1, op1f_paint_mask);
    }

    if (g_st.preset_open) {
        paint_preset_overlay(canvas);
    }

    if (g_st.help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[5] = {
            { "E1",        BLUE,   "STEP / CLICK NOTE / SHIFT ROW" },
            { "E2",        OCHRE,  "SWING / SHIFT+E2 ALL & STYLE" },
            { "E3",        SILVER, "DRIFT / SHIFT ALL / CLICK 0" },
            { "E4",        RED,    "LENGTH / CLICK PLAY HOLD" },
            { "SHIFT+KEY", CREAM,  "REC NOTE / SHIFT+HELP BANK" }
        };
        op_help_overlay::render(
            canvas, "DRIFT CONTROLS", HELP_ROWS, 5,
            op1f_paint_box, op1f_paint_line, op1f_paint_mask
        );

        // Two-row footer settings inside Help overlay (y = 165..214)
        op1f_paint_line(canvas, 20, 165, 460, 165, 1, DARK_SLATE);
        op_font_34::paint_aa(canvas, 22, 174, "E2 CLICK", OCHRE, 10, 2, 1, op1f_paint_mask);
        op_font_34::paint_aa(canvas, 126, 174, "SWING STYLE", SILVER, 10, 2, 1, op1f_paint_mask);

        bool glob = g_st.global_swing_style;
        int p1_w = op_font_34::measure("PER-ROW", 10, 2) + 12;
        int p2_w = op_font_34::measure("GLOBAL", 10, 2) + 12;
        int p2_x = 458 - p2_w;
        int p1_x = p2_x - 8 - p1_w;
        if (!glob) {
            op1f_paint_box(canvas, p1_x, 171, p1_w, 16, OCHRE);
            op_font_34::paint_aa(canvas, p1_x + 6, 174, "PER-ROW", BLACK, 10, 2, 1, op1f_paint_mask);
            paint_outline_box(canvas, p2_x, 171, p2_w, 16, DARK_SLATE);
            op_font_34::paint_aa(canvas, p2_x + 6, 174, "GLOBAL", SLATE, 10, 2, 1, op1f_paint_mask);
        } else {
            paint_outline_box(canvas, p1_x, 171, p1_w, 16, DARK_SLATE);
            op_font_34::paint_aa(canvas, p1_x + 6, 174, "PER-ROW", SLATE, 10, 2, 1, op1f_paint_mask);
            op1f_paint_box(canvas, p2_x, 171, p2_w, 16, OCHRE);
            op_font_34::paint_aa(canvas, p2_x + 6, 174, "GLOBAL", BLACK, 10, 2, 1, op1f_paint_mask);
        }

        op_font_34::paint_aa(canvas, 22, 196, "E3 CLICK", SILVER, 10, 2, 1, op1f_paint_mask);
        op_font_34::paint_aa(canvas, 126, 196, "VEL ACCENTS", SILVER, 10, 2, 1, op1f_paint_mask);

        bool dec = g_st.decouple_swing_vel;
        int v1_w = op_font_34::measure("COUPLED", 10, 2) + 12;
        int v2_w = op_font_34::measure("DECOUPLED", 10, 2) + 12;
        int v2_x = 458 - v2_w;
        int v1_x = v2_x - 8 - v1_w;
        if (!dec) {
            op1f_paint_box(canvas, v1_x, 193, v1_w, 16, SILVER);
            op_font_34::paint_aa(canvas, v1_x + 6, 196, "COUPLED", BLACK, 10, 2, 1, op1f_paint_mask);
            paint_outline_box(canvas, v2_x, 193, v2_w, 16, DARK_SLATE);
            op_font_34::paint_aa(canvas, v2_x + 6, 196, "DECOUPLED", SLATE, 10, 2, 1, op1f_paint_mask);
        } else {
            paint_outline_box(canvas, v1_x, 193, v1_w, 16, DARK_SLATE);
            op_font_34::paint_aa(canvas, v1_x + 6, 196, "COUPLED", SLATE, 10, 2, 1, op1f_paint_mask);
            op1f_paint_box(canvas, v2_x, 193, v2_w, 16, SILVER);
            op_font_34::paint_aa(canvas, v2_x + 6, 196, "DECOUPLED", BLACK, 10, 2, 1, op1f_paint_mask);
        }
    }
}

} // namespace

extern "C" void drift_run(unsigned host, unsigned how) {
    (void)host;
    unsigned m = op1f_mask();
    if (how == OP1F_RUN_STOP) {
        g_st.running = false;
        g_st.help_open = false;
        g_st.preset_open = false;
        stop_all_locked();
        for (int n = 0; n < 128; ++n) {
            if (g_st.live_note_on[n]) {
                (void)op1f_note_off(&op1f_card_drift, (unsigned)n, 0u);
                g_st.live_note_on[n] = false;
            }
        }
    } else if (how == OP1F_RUN_ON) {
        g_st.running = true;
        g_st.play_step = (g_st.play_dir == DIR_REV) ? (g_st.pattern_len - 1) : 0;
        g_st.prev_step = g_st.play_step;
        g_st.pingpong_dir = 1;
        g_st.pulse_accum = 0u;
    }
    op1f_unmask(m);
}

extern "C" int drift_playing(unsigned host) {
    (void)host;
    return (g_st.running && g_st.hold) ? 1 : 0;
}

extern "C" int drift_key(const Op1fKey* event) {
    if (!event || event->bytes < 32) return 0;
    unsigned m = op1f_mask();
    int row = note_to_row(event->note);
    unsigned n = event->note & 0x7Fu;
    if (event->what == OP1F_DOWN && event->velocity > 0) {
        g_st.cursor_row = row;
        if (event->shift != 0u) {
            bool is_playing = (g_st.running && g_st.hold);
            int len = clamp_i(g_st.pattern_len, 1, NUM_STEPS);
            int target_step = g_st.cursor_step;
            if (is_playing) {
                target_step = (g_st.pulse_accum >= (unsigned)(PULSES_PER_STEP >> 1))
                    ? step_after(g_st.play_step, g_st.play_dir, g_st.pingpong_dir, len)
                    : g_st.play_step;
            }
            if (g_st.erase_mode) {
                g_st.grid[target_step][row].active = false;
            } else {
                StepCell& cell = g_st.grid[target_step][row];
                cell.active = is_playing ? true : !cell.active;
                cell.note = (unsigned char)n;
                if (!is_playing) {
                    g_st.cursor_step = wrap_mod(g_st.cursor_step + 1, len);
                }
            }
        }
        if (!g_st.running) {
            op1f_unmask(m);
            return 0;
        }
        if (g_st.live_note_on[n]) {
            (void)op1f_note_off(&op1f_card_drift, n, 0u);
            g_st.live_note_on[n] = false;
        }
        if (op1f_note_on(&op1f_card_drift, n, event->velocity, 0u)) {
            g_st.live_note_on[n] = true;
        }
        op1f_unmask(m);
        return 1;
    } else if (event->what == OP1F_UP || (event->what == OP1F_DOWN && event->velocity == 0)) {
        if (g_st.live_note_on[n]) {
            (void)op1f_note_off(&op1f_card_drift, n, 0u);
            g_st.live_note_on[n] = false;
        }
        if (!g_st.running) {
            op1f_unmask(m);
            return 0;
        }
        op1f_unmask(m);
        return 1;
    }
    op1f_unmask(m);
    return 0;
}

extern "C" void drift_tick(const Op1fTick* now) {
    if (!now || now->bytes < 32) return;
    unsigned m = op1f_mask();
    if (!g_st.running || !g_st.hold) {
        op1f_unmask(m);
        return;
    }
    if (now->jumped) {
        g_st.pulse_accum = 0u;
    }

    int len = clamp_i(g_st.pattern_len, 1, NUM_STEPS);
    int cur_s = g_st.play_step;
    int prev_s = g_st.prev_step;
    int next_s = step_after(cur_s, g_st.play_dir, g_st.pingpong_dir, len);
    int pa = (int)g_st.pulse_accum;

    for (int r = 0; r < NUM_ROWS; ++r) {
        int cur_off  = clamp_i(row_swing_pulses(cur_s, r)  + g_st.row_nudge[r] + (int)g_st.grid[cur_s][r].nudge,  -23, 47);
        int next_off = clamp_i(row_swing_pulses(next_s, r) + g_st.row_nudge[r] + (int)g_st.grid[next_s][r].nudge, -23, 47);
        int prev_off = clamp_i(row_swing_pulses(prev_s, r) + g_st.row_nudge[r] + (int)g_st.grid[prev_s][r].nudge, -23, 47);

        if (cur_off >= 0 && cur_off < PULSES_PER_STEP && pa == cur_off) {
            fire_row_cell_locked(cur_s, r);
        } else if (next_off < 0 && pa == (PULSES_PER_STEP + next_off)) {
            fire_row_cell_locked(next_s, r);
        } else if (prev_off >= PULSES_PER_STEP && pa == (prev_off - PULSES_PER_STEP)) {
            fire_row_cell_locked(prev_s, r);
        }
    }

    ++g_st.pulse_accum;
    if (g_st.pulse_accum >= (unsigned)PULSES_PER_STEP) {
        g_st.pulse_accum = 0u;
        advance_play_step_locked();
    }
    op1f_unmask(m);
}

extern "C" int drift_input(const Op1fInput* ev) {
    if (!ev || ev->bytes < 36 || !ev->mine) return 0;
    unsigned m = op1f_mask();

    // Help key toggles Help overlay; Shift+Help toggles Preset Bank
    if (ev->what == OP1F_DOWN && ev->key == 0) {
        g_st.help_open = !g_st.help_open;
        g_st.preset_open = false;
        op1f_unmask(m);
        return 1;
    }
    if (ev->what == OP1F_DOWN_SHIFT && ev->key == 0) {
        init_presets_once();
        g_st.preset_open = !g_st.preset_open;
        g_st.help_open = false;
        op1f_unmask(m);
        return 1;
    }

    if (g_st.help_open) {
        if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 55) {
            g_st.global_swing_style = !g_st.global_swing_style;
            g_st.swing_style_dirty = true;
            if (g_st.global_swing_style) {
                int mode = clamp_i(g_st.row_swing_mode[g_st.cursor_row], 0, NUM_SWING_MODES - 1);
                for (int r = 0; r < NUM_ROWS; ++r) {
                    g_st.row_swing_mode[r] = mode;
                }
            }
            op1f_unmask(m);
            return 1;
        }
        if (ev->what == OP1F_TURN && ev->key == 1) {
            int acc = g_st.turn_accum[1] + ev->turn;
            int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
            if (steps != 0) {
                acc -= steps * STEP_UNIT;
                g_st.global_swing_style = (steps > 0);
                g_st.swing_style_dirty = true;
                if (g_st.global_swing_style) {
                    int mode = clamp_i(g_st.row_swing_mode[g_st.cursor_row], 0, NUM_SWING_MODES - 1);
                    for (int r = 0; r < NUM_ROWS; ++r) {
                        g_st.row_swing_mode[r] = mode;
                    }
                }
            }
            g_st.turn_accum[1] = acc;
            op1f_unmask(m);
            return 1;
        }
        if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 56) {
            g_st.decouple_swing_vel = !g_st.decouple_swing_vel;
            g_st.vel_accent_dirty = true;
            op1f_unmask(m);
            return 1;
        }
        if (ev->what == OP1F_TURN && ev->key == 2) {
            int acc = g_st.turn_accum[2] + ev->turn;
            int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
            if (steps != 0) {
                acc -= steps * STEP_UNIT;
                g_st.decouple_swing_vel = (steps > 0);
                g_st.vel_accent_dirty = true;
            }
            g_st.turn_accum[2] = acc;
            op1f_unmask(m);
            return 1;
        }
        op1f_unmask(m);
        return 1;
    }

    if (g_st.preset_open) {
        if (ev->what == OP1F_TURN && ev->key < 4) {
            int knob = (int)ev->key;
            int acc = g_st.turn_accum[knob] + ev->turn;
            int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
            if (steps != 0) {
                acc -= steps * STEP_UNIT;
                if (knob == 0 || knob == 1) {
                    g_st.preset_cursor = wrap_mod(g_st.preset_cursor + steps, 8);
                }
            }
            g_st.turn_accum[knob] = acc;
            op1f_unmask(m);
            return 1;
        }
        if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key >= 54 && ev->key <= 57) {
            int k = (int)(ev->key - 54);
            if (k == 0) {
                load_preset_locked(g_st.preset_cursor);
                g_st.preset_open = false;
            } else if (k == 3) {
                save_preset_locked(g_st.preset_cursor);
            } else if (k == 2) {
                g_st.preset_open = false;
            }
            op1f_unmask(m);
            return 1;
        }
        op1f_unmask(m);
        return 1;
    }

    int row = g_st.cursor_row;
    int vis_steps = (g_st.pattern_len > 16) ? 32 : 16;

    if (ev->what == OP1F_TURN && ev->key < 4) {
        int knob = (int)ev->key;
        int acc = g_st.turn_accum[knob] + ev->turn;
        int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
        if (steps != 0) {
            acc -= steps * STEP_UNIT;
            if (knob == 0) {
                if (ev->shift) {
                    g_st.global_edit = false;
                    g_st.cursor_row = wrap_mod(g_st.cursor_row + steps, NUM_ROWS);
                } else {
                    g_st.cursor_step = wrap_mod(g_st.cursor_step + steps, vis_steps);
                }
            } else if (knob == 1) {
                if (ev->shift) {
                    g_st.global_edit = true;
                    for (int r = 0; r < NUM_ROWS; ++r) {
                        g_st.row_swing[r] = clamp_i(g_st.row_swing[r] + steps, 0, NUM_SWINGS - 1);
                    }
                    g_st.swing_flash_all = true;
                } else {
                    g_st.row_swing[row] = clamp_i(g_st.row_swing[row] + steps, 0, NUM_SWINGS - 1);
                    g_st.swing_flash_all = false;
                }
                g_st.swing_flash_frames = 45;
            } else if (knob == 2) {
                if (ev->shift) {
                    g_st.global_edit = true;
                    for (int r = 0; r < NUM_ROWS; ++r) {
                        g_st.row_nudge[r] = clamp_i(g_st.row_nudge[r] + steps, -12, 12);
                    }
                } else {
                    g_st.row_nudge[row] = clamp_i(g_st.row_nudge[row] + steps, -12, 12);
                }
            } else if (knob == 3) {
                static const int LENGTH_STEPS[11] = { 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 32 };
                int cur_idx = 9;
                for (int i = 0; i < 11; ++i) {
                    if (LENGTH_STEPS[i] >= g_st.pattern_len) { cur_idx = i; break; }
                }
                int new_idx = clamp_i(cur_idx + steps, 0, 10);
                int old_len = clamp_i(g_st.pattern_len, 1, NUM_STEPS);
                int new_len = LENGTH_STEPS[new_idx];
                if (ev->shift && new_len > old_len) {
                    for (int s = old_len; s < new_len; ++s) {
                        int src = wrap_mod(s, old_len);
                        for (int r = 0; r < NUM_ROWS; ++r) {
                            g_st.grid[s][r] = g_st.grid[src][r];
                        }
                    }
                }
                g_st.pattern_len = new_len;
                if (g_st.cursor_step >= g_st.pattern_len) {
                    g_st.cursor_step = g_st.pattern_len - 1;
                }
                if (g_st.play_step >= g_st.pattern_len) {
                    g_st.play_step = wrap_mod(g_st.play_step, g_st.pattern_len);
                }
                g_st.len_flash_frames = 45;
            }
        }
        g_st.turn_accum[knob] = acc;
        op1f_unmask(m);
        return 1;
    }

    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key >= 54 && ev->key <= 57) {
        int k = (int)(ev->key - 54);
        if (k == 0) {
            toggle_cell_at_cursor_locked();
        } else if (k == 1) {
            if (ev->shift) {
                int next_mode = wrap_mod(g_st.row_swing_mode[row] + 1, NUM_SWING_MODES);
                if (g_st.global_swing_style) {
                    g_st.global_edit = true;
                    for (int r = 0; r < NUM_ROWS; ++r) {
                        g_st.row_swing_mode[r] = next_mode;
                    }
                    g_st.swing_flash_all = true;
                } else {
                    g_st.row_swing_mode[row] = next_mode;
                    g_st.swing_flash_all = false;
                }
            } else {
                g_st.row_swing[row] = 0;
                g_st.swing_flash_all = false;
            }
            g_st.swing_flash_frames = 45;
        } else if (k == 2) {
            if (ev->shift) {
                g_st.global_edit = true;
                for (int r = 0; r < NUM_ROWS; ++r) g_st.row_nudge[r] = 0;
            } else {
                g_st.row_nudge[row] = 0;
            }
        } else if (k == 3) {
            if (ev->shift) {
                g_st.row_mute[row] = !g_st.row_mute[row];
                enforce_mix_silence_locked();
            } else {
                g_st.hold = !g_st.hold;
                if (!g_st.hold) {
                    stop_all_locked();
                } else {
                    g_st.pulse_accum = 0u;
                    g_st.prev_step = g_st.play_step;
                }
            }
        }
        op1f_unmask(m);
        return 1;
    }
    op1f_unmask(m);
    return 0;
}

extern "C" void drift_option_changed(unsigned option, unsigned value) {
    unsigned m = op1f_mask();
    if (option == 0u) {
        g_st.global_swing_style = (value != 0u);
        g_st.swing_style_dirty = false;
        if (g_st.global_swing_style) {
            int mode = clamp_i(g_st.row_swing_mode[g_st.cursor_row], 0, NUM_SWING_MODES - 1);
            for (int r = 0; r < NUM_ROWS; ++r) {
                g_st.row_swing_mode[r] = mode;
            }
        }
    } else if (option == 1u) {
        g_st.decouple_swing_vel = (value != 0u);
        g_st.vel_accent_dirty = false;
    }
    op1f_unmask(m);
}

extern "C" void drift_frame(const Op1fFrame* now) {
    if (!now || now->bytes < 40) return;

    unsigned m = op1f_mask();
    bool need_opt_init = !g_st.options_inited;
    if (need_opt_init) {
        g_st.options_inited = true;
    }
    bool sync_style = g_st.swing_style_dirty;
    unsigned style_val = g_st.global_swing_style ? 1u : 0u;
    if (sync_style) {
        g_st.swing_style_dirty = false;
    }
    bool sync_vel = g_st.vel_accent_dirty;
    unsigned vel_val = g_st.decouple_swing_vel ? 1u : 0u;
    if (sync_vel) {
        g_st.vel_accent_dirty = false;
    }
    op1f_unmask(m);

    if (need_opt_init && (&op1f_option)) {
        if (!sync_style) {
            int v0 = op1f_option(&op1f_card_drift, 0u);
            if (v0 >= 0) {
                unsigned m2 = op1f_mask();
                if (!g_st.swing_style_dirty) {
                    g_st.global_swing_style = (v0 != 0);
                    if (g_st.global_swing_style) {
                        int mode = clamp_i(g_st.row_swing_mode[g_st.cursor_row], 0, NUM_SWING_MODES - 1);
                        for (int r = 0; r < NUM_ROWS; ++r) {
                            g_st.row_swing_mode[r] = mode;
                        }
                    }
                }
                op1f_unmask(m2);
            }
        }
        if (!sync_vel) {
            int v1 = op1f_option(&op1f_card_drift, 1u);
            if (v1 >= 0) {
                unsigned m2 = op1f_mask();
                if (!g_st.vel_accent_dirty) {
                    g_st.decouple_swing_vel = (v1 != 0);
                }
                op1f_unmask(m2);
            }
        }
    }
    if (sync_style && (&op1f_option_set)) {
        (void)op1f_option_set(&op1f_card_drift, 0u, style_val);
    }
    if (sync_vel && (&op1f_option_set)) {
        (void)op1f_option_set(&op1f_card_drift, 1u, vel_val);
    }

    if (now->mode != g_st.last_mode) {
        g_st.last_mode = now->mode;
        if (now->mode != 7u) g_st.stand_in_set = false;
    }
    if (now->canvas && now->mode == 7u && now->page != &op1f_card_drift && !g_st.stand_in_set) {
        g_st.stand_in_set = true;
        (void)op1f_page_stand_in(&op1f_card_drift, 0u, nullptr);
    }
    if (now->canvas && now->page == &op1f_card_drift) {
        if (!now->shift) g_st.global_edit = false;
        if (g_st.len_flash_frames > 0) --g_st.len_flash_frames;
        if (g_st.swing_flash_frames > 0) --g_st.swing_flash_frames;
        render_ui(now->canvas, now->shift);
    }
}
