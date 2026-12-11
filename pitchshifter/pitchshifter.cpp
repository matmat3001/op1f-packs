#include "build_r6e_card.h"
#include "pitchshifter_dsp.h"
#include "../op_font_34.h"
#include "../op_help_overlay.h"

typedef unsigned int u32;

enum {
    ASK = 0,
    MAX_FRAMES = 64,
    BLOCK_LEVEL_8 = 44,
    FRAME_LEVEL_4 = 40,
    INPUT_LEVEL_2 = 36,
    VALUES = 4,
    MAX_PLACES = 20,
    STEP_UNIT = 1024,
    MAGIC = 0x50534846u
};

struct PitchShifterState {
    u32 magic;
    pitchshifter::PitchShifterDSP dsp;
};

struct ShiftParams {
    int fine_ct;        // -100..100
    int link_formant;   // 0 or 1 (default 1 = ON)
    int classic_mode;   // 0 = MODERN, 1 = VINTAGE
    int last_pitch;
    int last_formant;
    int turn_accum[4];
    u32 reset_mask;
    bool help_open;
    bool initialized;
};

static ShiftParams g_shift[MAX_PLACES];

static inline int place_idx(u32 place) {
    if (place < 16u) return (int)place;
    if (place == (u32)OP1F_PLACE_MASTER) return 16;
    return 17;
}

static void init_shift_place(int idx) {
    ShiftParams& s = g_shift[idx];
    if (s.initialized) return;
    s.fine_ct = 0;
    s.link_formant = 1;
    s.classic_mode = 0;
    s.last_pitch = 0;
    s.last_formant = 0;
    for (int i = 0; i < 4; ++i) s.turn_accum[i] = 0;
    s.reset_mask = 0u;
    s.help_open = false;
    s.initialized = true;
}

static_assert(sizeof(PitchShifterState) <= 131072, "PitchShifterState fits in state_bytes");

extern "C" const Op1fCard op1f_card_pitchshifter OP1F_NAMED("op1f_card_pitchshifter");

static inline int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

extern "C" void pitchshifter_reset(unsigned place, void* state) OP1F_NAMED("pitchshifter_reset");
extern "C" void pitchshifter_reset(unsigned place, void* state) {
    init_shift_place(place_idx(place));
    if (!state) return;
    PitchShifterState* st = (PitchShifterState*)state;
    st->magic = MAGIC;
    st->dsp.init(44100);
}

extern "C" void pitchshifter_process(const Op1fEffectBlock* now) OP1F_NAMED("pitchshifter_process");
extern "C" void pitchshifter_process(const Op1fEffectBlock* now) {
    if (!now || now->bytes < (u32)BLOCK_LEVEL_8 || !now->state) return;
    PitchShifterState* st = (PitchShifterState*)now->state;
    if (st->magic != MAGIC || now->fresh) {
        pitchshifter_reset(now->place, now->state);
    }
    if (!now->on) return;

    u32 frames = now->frames > (u32)MAX_FRAMES ? (u32)MAX_FRAMES : now->frames;
    if (frames == 0) return;

    int idx = place_idx(now->place);
    init_shift_place(idx);
    const ShiftParams& sp = g_shift[idx];

    const int* v = now->values;
    pitchshifter::Params p{};
    p.pitch_st = clamp_i(v[0], -12, 12);
    p.fine_ct = clamp_i(sp.fine_ct, -100, 100);
    p.formant_st = clamp_i(v[1], -12, 12);
    p.link_formant = (sp.link_formant != 0);
    p.detune_ct = clamp_i(v[2], 0, 50);
    p.mix_pct = clamp_i(v[3], 0, 100);
    p.mode = (sp.classic_mode != 0) ? pitchshifter::EngineMode::Vintage : pitchshifter::EngineMode::Modern;
    st->dsp.set_params(p);

    st->dsp.process_block(now->left, now->right, (int)frames);
}

static volatile u32 shown_where, shown_how;

extern "C" void pitchshifter_shown(unsigned where, unsigned how) OP1F_NAMED("pitchshifter_shown");
extern "C" void pitchshifter_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

extern "C" int pitchshifter_input(const Op1fInput* ev) OP1F_NAMED("pitchshifter_input");
extern "C" int pitchshifter_input(const Op1fInput* ev) {
    if (!ev || ev->bytes < (u32)INPUT_LEVEL_2 || !ev->mine) return 0;

    int idx = place_idx(shown_where);
    init_shift_place(idx);
    ShiftParams& sp = g_shift[idx];

    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 0u) {
        sp.help_open = !sp.help_open;
        return 1;
    }
    if (sp.help_open) {
        return 1;
    }

    if (ev->shift) {
        if (ev->what == OP1F_TURN && ev->key < 4) {
            int knob = (int)ev->key;
            int acc = sp.turn_accum[knob] + ev->turn;
            int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
            if (steps != 0) {
                acc -= steps * STEP_UNIT;
                if (knob == 0) {
                    sp.fine_ct = clamp_i(sp.fine_ct + steps * 5, -100, 100);
                } else if (knob == 1) {
                    sp.link_formant = (steps > 0) ? 1 : 0;
                }
            }
            sp.turn_accum[knob] = acc;
            return 1;
        }
        if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key >= 54 && ev->key <= 57) {
            int k = (int)(ev->key - 54);
            if (k == 0) sp.fine_ct = 0;
            else if (k == 1) sp.link_formant = 1;
            return 1;
        }
    } else {
        if (ev->what == OP1F_DOWN && ev->key >= 54 && ev->key <= 57) {
            int k = (int)(ev->key - 54);
            if (k == 3) {
                sp.classic_mode = sp.classic_mode ? 0 : 1;
            } else {
                sp.reset_mask |= (1u << k);
            }
            return 1;
        }
    }
    return 0;
}

// OP-1 Field palette.svg tokens
static const unsigned BLACK      = OP1F_COLOUR(0x00, 0x00, 0x00);
static const unsigned CREAM      = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
static const unsigned SILVER     = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
static const unsigned SLATE      = OP1F_COLOUR(0x68, 0x73, 0x7D);
static const unsigned DARK_SLATE = OP1F_COLOUR(0x23, 0x2D, 0x36);
static const unsigned PLUM       = OP1F_COLOUR(0x47, 0x2D, 0x3C);
static const unsigned BLUE       = OP1F_COLOUR(0x4A, 0x77, 0x9D);
static const unsigned OCHRE      = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
static const unsigned RED        = OP1F_COLOUR(0xE6, 0x2E, 0x1B);

static int measure_op_text(const char* txt, int cell_h, int gap) {
    return op_font_34::measure(txt, cell_h, gap);
}

static void paint_op_text(void* canvas, int x, int y, const char* txt, unsigned col, int cell_w, int cell_h, int gap, int stroke_w) {
    (void)cell_w;
    op_font_34::paint_aa(canvas, x, y, txt, col, cell_h, gap, stroke_w, op1f_paint_mask);
}

static void int_to_str(char* out, int val, bool show_plus) {
    u32 idx = 0;
    if (val < 0) {
        out[idx++] = '-';
        val = -val;
    } else if (show_plus && val > 0) {
        out[idx++] = '+';
    }
    int h = 0, t = 0;
    while (val >= 100) { val -= 100; ++h; }
    while (val >= 10) { val -= 10; ++t; }
    if (h) out[idx++] = (char)('0' + h);
    if (h || t) out[idx++] = (char)('0' + t);
    out[idx++] = (char)('0' + val);
    out[idx] = 0;
}

static void split_cents_str(char* whole_out, char* frac_out, int total_cents) {
    u32 widx = 0;
    if (total_cents < 0) {
        whole_out[widx++] = '-';
        total_cents = -total_cents;
    } else if (total_cents > 0) {
        whole_out[widx++] = '+';
    }
    int whole = 0;
    while (total_cents >= 100) {
        total_cents -= 100;
        ++whole;
    }
    int wt = 0;
    while (whole >= 10) {
        whole -= 10;
        ++wt;
    }
    if (wt > 0) whole_out[widx++] = (char)('0' + wt);
    whole_out[widx++] = (char)('0' + whole);
    whole_out[widx] = 0;

    frac_out[0] = '.';
    int ct = 0;
    while (total_cents >= 10) {
        total_cents -= 10;
        ++ct;
    }
    frac_out[1] = (char)('0' + ct);
    frac_out[2] = (char)('0' + total_cents);
    frac_out[3] = 0;
}

static void paint_dashed_hv(void* canvas, int x0, int y0, int x1, int y1, unsigned col) {
    if (x0 == x1) {
        for (int y = y0; y < y1; y += 6) {
            int ye = (y + 3 <= y1) ? (y + 3) : y1;
            op1f_paint_line(canvas, x0, y, x0, ye, 1, col);
        }
    } else {
        for (int x = x0; x < x1; x += 6) {
            int xe = (x + 3 <= x1) ? (x + 3) : x1;
            op1f_paint_line(canvas, x, y0, xe, y0, 1, col);
        }
    }
}

static void paint_ui(void* canvas, u32 where, u32 how, u32 shift_held) {
    int idx = place_idx(where);
    init_shift_place(idx);
    ShiftParams& sp = g_shift[idx];

    if (sp.reset_mask != 0u) {
        static const int DEFAULTS[VALUES] = { 0, 0, 0, 100 };
        for (u32 i = 0; i < (u32)VALUES; ++i) {
            if (sp.reset_mask & (1u << i)) {
                (void)op1f_param_set(&op1f_card_pitchshifter, ASK, where, i, DEFAULTS[i]);
                if (i == 1) sp.link_formant = 1;
            }
        }
        sp.reset_mask = 0u;
    }

    int vals[VALUES] = { 0, 0, 0, 100 };
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        int tmp = 0;
        if (op1f_param_heard(&op1f_card_pitchshifter, ASK, where, i, &tmp) == 0) {
            vals[i] = tmp;
        }
    }

    int pitch = clamp_i(vals[0], -12, 12);
    int formant = clamp_i(vals[1], -12, 12);
    int detune = clamp_i(vals[2], 0, 50);
    int mix = clamp_i(vals[3], 0, 100);

    if (formant != sp.last_formant && pitch == sp.last_pitch) {
        sp.link_formant = 0;
    }
    sp.last_pitch = pitch;
    sp.last_formant = formant;

    int eff_formant = sp.link_formant ? pitch : formant;

    op1f_paint_box(canvas, 0, 0, 480, 224, BLACK);

    // Top-center mode indicator in an outlined box aligned vertically with PITCH & DETUNE (20px uniform padding)
    const char* mode_txt = sp.classic_mode ? "VINTAGE" : "MODERN";
    unsigned mode_col = sp.classic_mode ? RED : CREAM;
    int mw = measure_op_text(mode_txt, 12, 3);
    int box_w = mw + 16;
    int box_h = 20;
    int box_x = 240 - (box_w >> 1);
    int box_y = 10;
    op1f_paint_line(canvas, box_x, box_y, box_x + box_w - 1, box_y, 1, mode_col);
    op1f_paint_line(canvas, box_x, box_y + box_h - 1, box_x + box_w - 1, box_y + box_h - 1, 1, mode_col);
    op1f_paint_line(canvas, box_x, box_y, box_x, box_y + box_h - 1, 1, mode_col);
    op1f_paint_line(canvas, box_x + box_w - 1, box_y, box_x + box_w - 1, box_y + box_h - 1, 1, mode_col);
    paint_op_text(canvas, box_x + 8, box_y + 4, mode_txt, mode_col, 8, 12, 3, 1);

    constexpr int XY_CX = 240;
    constexpr int XY_CY = 114;
    constexpr int XY_HW = 84;
    constexpr int XY_HH = 68;
    constexpr int XY_L = XY_CX - XY_HW;
    constexpr int XY_R = XY_CX + XY_HW;
    constexpr int XY_T = XY_CY - XY_HH;
    constexpr int XY_B = XY_CY + XY_HH;

    unsigned grid_col = sp.classic_mode ? PLUM : DARK_SLATE;
    op1f_paint_line(canvas, XY_L, XY_T, XY_R, XY_T, 1, grid_col);
    op1f_paint_line(canvas, XY_R, XY_T, XY_R, XY_B, 1, grid_col);
    op1f_paint_line(canvas, XY_R, XY_B, XY_L, XY_B, 1, grid_col);
    op1f_paint_line(canvas, XY_L, XY_B, XY_L, XY_T, 1, grid_col);

    if (sp.link_formant) {
        op1f_paint_line(canvas, XY_L, XY_B, XY_R, XY_T, 1, grid_col);
    }
    paint_dashed_hv(canvas, XY_L, XY_CY, XY_R, XY_CY, grid_col);
    paint_dashed_hv(canvas, XY_CX, XY_T, XY_CX, XY_B, grid_col);

    paint_op_text(canvas, XY_L - 8, XY_B + 6, "-12", SLATE, 7, 10, 3, 1);
    paint_op_text(canvas, XY_CX - 3, XY_B + 6, "0", SLATE, 7, 10, 3, 1);
    paint_op_text(canvas, XY_R - 12, XY_B + 6, "+12", SLATE, 7, 10, 3, 1);

    int dx = (pitch >= 0) ? ((pitch * 405) >> 6) : -((-pitch * 405) >> 6);
    int dy = (eff_formant >= 0) ? -((eff_formant * 362) >> 6) : ((-eff_formant * 362) >> 6);
    int px = XY_CX + dx;
    int py = XY_CY + dy;

    op1f_paint_line(canvas, XY_CX, py, px, py, 1, BLUE);
    op1f_paint_line(canvas, px, XY_CY, px, py, 1, OCHRE);

    if (detune > 0) {
        int spread = (detune * 3) >> 3;
        op1f_paint_box(canvas, px - spread - 2, py - 2, 4, 4, SLATE);
        op1f_paint_box(canvas, px + spread - 2, py - 2, 4, 4, SLATE);
    }

    unsigned node_col = sp.classic_mode ? RED : CREAM;
    op1f_paint_line(canvas, px - 5, py, px, py - 5, 1, node_col);
    op1f_paint_line(canvas, px, py - 5, px + 5, py, 1, node_col);
    op1f_paint_line(canvas, px + 5, py, px, py + 5, 1, node_col);
    op1f_paint_line(canvas, px, py + 5, px - 5, py, 1, node_col);
    op1f_paint_box(canvas, px - 1, py - 1, 3, 3, node_col);

    if (how & (u32)OP1F_SHOWN_OFF) {
        op1f_paint_box(canvas, 126, 80, 228, 64, CREAM);
        op1f_paint_box(canvas, 130, 84, 56, 56, SILVER);
        op1f_paint_box(canvas, 190, 84, 160, 56, BLACK);
        op1f_paint_box(canvas, 144, 113, 5, 5, DARK_SLATE);
        op1f_paint_box(canvas, 151, 106, 5, 5, DARK_SLATE);
        op1f_paint_box(canvas, 159, 113, 5, 5, DARK_SLATE);
        op1f_paint_box(canvas, 166, 113, 5, 5, DARK_SLATE);
        int ow = measure_op_text("FX OFF", 14, 3);
        paint_op_text(canvas, 270 - (ow >> 1), 105, "FX OFF", CREAM, 8, 14, 3, 1);
    }

    char buf[16];

    // Top-Left: Blue PITCH (28px whole number; hide .00 when fine_ct == 0, 20px decimals when non-zero)
    paint_op_text(canvas, 20, 20, "PITCH", BLUE, 8, 12, 3, 1);
    if (sp.fine_ct == 0) {
        int_to_str(buf, pitch, true);
        paint_op_text(canvas, 20, 40, buf, BLUE, 16, 28, 4, 1);
    } else {
        char frac_buf[8];
        split_cents_str(buf, frac_buf, pitch * 100 + sp.fine_ct);
        paint_op_text(canvas, 20, 40, buf, BLUE, 16, 28, 4, 1);
        int whole_w = measure_op_text(buf, 28, 4);
        paint_op_text(canvas, 20 + whole_w + 2, 48, frac_buf, BLUE, 12, 20, 4, 1);
    }

    // Bottom-Left: Ochre FORMANT aligned to 20px bottom padding (176 + 28 = 204)
    const char* bl_lbl = shift_held ? "LINK" : "FORMANT";
    paint_op_text(canvas, 20, 158, bl_lbl, OCHRE, 8, 12, 3, 1);
    if (shift_held) {
        paint_op_text(canvas, 20, 176, sp.link_formant ? "ON" : "OFF", OCHRE, 16, 28, 4, 1);
    } else {
        int_to_str(buf, eff_formant, true);
        paint_op_text(canvas, 20, 176, buf, OCHRE, 16, 28, 4, 1);
    }

    // Top-Right: Silver DETUNE (20px uniform padding)
    int tr_lw = measure_op_text("DETUNE", 12, 3);
    paint_op_text(canvas, 460 - tr_lw, 20, "DETUNE", SILVER, 8, 12, 3, 1);
    int_to_str(buf, detune, false);
    int tr_vw = measure_op_text(buf, 28, 4);
    paint_op_text(canvas, 460 - tr_vw, 40, buf, SILVER, 16, 28, 4, 1);

    // Bottom-Right: Red MIX with vertical tick-bar meter (bottom at y = 204)
    int br_lw = measure_op_text("MIX", 12, 3);
    paint_op_text(canvas, 460 - br_lw, 138, "MIX", RED, 8, 12, 3, 1);

    int active_ticks = ((mix * 102) + 512) >> 10;
    if (active_ticks < 0) active_ticks = 0;
    if (active_ticks > 10) active_ticks = 10;
    for (int t = 0; t < 10; ++t) {
        int ty = 202 - t * 5;
        unsigned tcol = (t < active_ticks) ? RED : DARK_SLATE;
        op1f_paint_box(canvas, 444, ty, 16, 2, tcol);
    }
    int_to_str(buf, mix, false);
    int br_vw = measure_op_text(buf, 20, 4);
    paint_op_text(canvas, 436 - br_vw, 184, buf, SILVER, 12, 20, 4, 1);

    if (sp.help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[6] = {
            { "E1",       BLUE,   "PITCH -12..+12 ST / CLICK 0" },
            { "SHIFT+E1", BLUE,   "FINE PITCH CENTS / CLICK 0" },
            { "E2",       OCHRE,  "FORMANT / CLICK LINK ON" },
            { "SHIFT+E2", OCHRE,  "FORMANT LINK ON / OFF" },
            { "E3",       SILVER, "DETUNE 0..50 CT / CLICK 0" },
            { "E4",       RED,    "MIX 0..100% / CLICK MODERN-VINTAGE" }
        };
        op_help_overlay::render(canvas, "PITCH SHIFTER CONTROLS", HELP_ROWS, 6, op1f_paint_box, op1f_paint_line, op1f_paint_mask);
    }
}

extern "C" void pitchshifter_frame(const Op1fFrame* now) OP1F_NAMED("pitchshifter_frame");
extern "C" void pitchshifter_frame(const Op1fFrame* now) {
    if (!now || now->bytes < (u32)FRAME_LEVEL_4) return;
    u32 how = shown_how, where = shown_where;
    if (now->page == &op1f_card_pitchshifter && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) {
        paint_ui(now->canvas, where, how, now->shift);
    }
}
