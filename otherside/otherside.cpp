#include "build_r6e_card.h"
#include "otherside_dsp.h"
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
    MAGIC = 0x4258534Fu
};

struct OthersideState {
    u32 magic;
    otherside::OthersideDSP dsp;
};

struct UiPlaceState {
    u32 reset_mask;
    bool toggle_solo;
    int last_solo;
    bool toggle_swap;
    int pending_steps[VALUES];
    int turn_accum[VALUES];
    bool help_open;
    bool initialized;
};

static UiPlaceState g_ui[MAX_PLACES];

static inline int place_idx(u32 place) {
    if (place < 16u) return (int)place;
    if (place == (u32)OP1F_PLACE_MASTER) return 16;
    return 17;
}

static void init_ui_place(int idx) {
    UiPlaceState& u = g_ui[idx];
    if (u.initialized) return;
    u.reset_mask = 0u;
    u.toggle_solo = false;
    u.last_solo = 3; // MID default when toggling from STEREO
    u.toggle_swap = false;
    for (int i = 0; i < VALUES; ++i) {
        u.pending_steps[i] = 0;
        u.turn_accum[i] = 0;
    }
    u.help_open = false;
    u.initialized = true;
}

static_assert(sizeof(OthersideState) <= 65536, "OthersideState fits in state_bytes");

extern "C" const Op1fCard op1f_card_otherside OP1F_NAMED("op1f_card_otherside");

static inline int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline int wrap_mod(int v, int m) {
    if (m <= 0) return 0;
    while (v < 0) v += m;
    while (v >= m) v -= m;
    return v;
}

extern "C" void otherside_reset(unsigned place, void* state) OP1F_NAMED("otherside_reset");
extern "C" void otherside_reset(unsigned place, void* state) {
    init_ui_place(place_idx(place));
    if (!state) return;
    OthersideState* st = (OthersideState*)state;
    st->magic = MAGIC;
    st->dsp.init(44100);
}

extern "C" void otherside_process(const Op1fEffectBlock* now) OP1F_NAMED("otherside_process");
extern "C" void otherside_process(const Op1fEffectBlock* now) {
    if (!now || now->bytes < (u32)BLOCK_LEVEL_8 || !now->state) return;
    OthersideState* st = (OthersideState*)now->state;
    if (st->magic != MAGIC || now->fresh) {
        otherside_reset(now->place, now->state);
    }
    if (!now->on) return;

    u32 frames = now->frames > (u32)MAX_FRAMES ? (u32)MAX_FRAMES : now->frames;
    if (frames == 0) return;

    const int* v = now->values;
    otherside::Params p{};
    p.solo = (otherside::SoloMode)clamp_i(v[0], 0, 4);
    p.swap_lr = (v[1] != 0);
    p.mono_maker_hz = clamp_i(v[2], 0, 500);
    p.width_pct = clamp_i(v[3], 0, 400);
    st->dsp.set_params(p);

    st->dsp.process_block(now->left, now->right, (int)frames);
}

static volatile u32 shown_where, shown_how;

extern "C" void otherside_shown(unsigned where, unsigned how) OP1F_NAMED("otherside_shown");
extern "C" void otherside_shown(unsigned where, unsigned how) {
    shown_where = where;
    shown_how = how;
}

extern "C" int otherside_input(const Op1fInput* ev) OP1F_NAMED("otherside_input");
extern "C" int otherside_input(const Op1fInput* ev) {
    if (!ev || ev->bytes < (u32)INPUT_LEVEL_2 || !ev->mine) return 0;

    int idx = place_idx(shown_where);
    init_ui_place(idx);
    UiPlaceState& u = g_ui[idx];

    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 0u) {
        u.help_open = !u.help_open;
        return 1;
    }
    if (u.help_open) {
        return 1;
    }

    if (ev->what == OP1F_TURN && ev->key < 4) {
        int knob = (int)ev->key;
        int acc = u.turn_accum[knob] + ev->turn;
        int steps = (acc >= 0) ? (acc >> 10) : -(int)(((unsigned)(-acc)) >> 10);
        if (steps != 0) {
            acc -= steps * STEP_UNIT;
            u.pending_steps[knob] += steps;
        }
        u.turn_accum[knob] = acc;
        return 1;
    }

    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key >= 54 && ev->key <= 57) {
        int k = (int)(ev->key - 54);
        if (k == 0) {
            u.toggle_solo = true;
        } else if (k == 1) {
            u.toggle_swap = true;
        } else {
            // E3 (sub) -> 0, E4 (width) -> 0
            u.reset_mask |= (1u << k);
        }
        return 1;
    }
    return 0;
}

// OP-1 Field palette.svg colors
static const unsigned BLACK      = OP1F_COLOUR(0x00, 0x00, 0x00);
static const unsigned CREAM      = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
static const unsigned SILVER     = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
static const unsigned SLATE      = OP1F_COLOUR(0x68, 0x73, 0x7D);
static const unsigned DARK_SLATE = OP1F_COLOUR(0x23, 0x2D, 0x36);
static const unsigned BLUE       = OP1F_COLOUR(0x4A, 0x77, 0x9D);
static const unsigned OCHRE      = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
static const unsigned RED        = OP1F_COLOUR(0xE6, 0x2E, 0x1B);

static int measure_op_text(const char* txt, int cell_h, int gap) {
    return op_font_34::measure(txt, cell_h, gap);
}

static void paint_op_text(void* canvas, int x, int y, const char* txt, unsigned col, int cell_h, int gap) {
    op_font_34::paint_aa(canvas, x, y, txt, col, cell_h, gap, 1, op1f_paint_mask);
}

static void int_to_str(char* out, int val, char suffix) {
    u32 idx = 0;
    if (val < 0) {
        out[idx++] = '-';
        val = -val;
    }
    int h = 0, t = 0;
    while (val >= 100) { val -= 100; ++h; }
    while (val >= 10) { val -= 10; ++t; }
    if (h) out[idx++] = (char)('0' + h);
    if (h || t) out[idx++] = (char)('0' + t);
    out[idx++] = (char)('0' + val);
    if (suffix) {
        if (suffix == 'H') {
            out[idx++] = 'H';
            out[idx++] = 'Z';
        } else {
            out[idx++] = suffix;
        }
    }
    out[idx] = 0;
}

// 64-step sine LUT in Q10 (-1024..+1024) for smooth integer circles, craters, and concentric arcs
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

static void paint_concentric_arc(void* canvas, int cx, int cy, int r, int dir, int span_steps, int w, unsigned col) {
    // Round circular arc centered at (cx, cy) of radius r, facing left (dir=-1) or right (dir=+1)
    int base = (dir > 0) ? 0 : 32;
    int prev_x = 0, prev_y = 0;
    for (int s = -span_steps; s <= span_steps; ++s) {
        int a = base + s;
        int x = cx + ((r * cos64_q10(a)) >> 10);
        int y = cy + ((r * sin64_q10(a)) >> 10);
        if (s > -span_steps) {
            op1f_paint_line(canvas, prev_x, prev_y, x, y, w, col);
        }
        prev_x = x;
        prev_y = y;
    }
}

static void paint_moon_crater_bound(
    void* canvas, int mcx, int mcy, int r_sphere,
    int cx, int cy, int rx, int ry,
    unsigned rim_col, unsigned shadow_col
) {
    if (rx < 2) rx = 2;
    if (ry < 2) ry = 2;
    int r_lim2 = (r_sphere - 2) * (r_sphere - 2);
    int px = 0, py = 0;
    bool prev_in = false;
    for (int s = 0; s <= 64; s += 4) {
        int lx = (rx * cos64_q10(s)) >> 10;
        int ly = (ry * sin64_q10(s)) >> 10;
        // 30-degree axial tilt (cos30 = 887, sin30 = 512 in Q10)
        int tx = (lx * 887 - ly * 512) >> 10;
        int ty = (lx * 512 + ly * 887) >> 10;
        int nx = cx + tx;
        int ny = cy + ty;
        int ddx = nx - mcx;
        int ddy = ny - mcy;
        bool in_sphere = (ddx * ddx + ddy * ddy) <= r_lim2;
        if (s > 0 && in_sphere && prev_in) {
            unsigned c = (s <= 32) ? shadow_col : rim_col;
            op1f_paint_line(canvas, px, py, nx, ny, 1, c);
        }
        px = nx;
        py = ny;
        prev_in = in_sphere;
    }
}

static void project_moon_pt(int cx, int cy, int r, int lat64, int lon64, int* ox, int* oy, int* oz) {
    int c_lat = cos64_q10(lat64);
    int s_lat = sin64_q10(lat64);
    int c_lon = cos64_q10(lon64);
    int s_lon = sin64_q10(lon64);
    int x0 = (c_lat * s_lon) >> 10;
    int y0 = s_lat;
    int z0 = (c_lat * c_lon) >> 10;
    // 30-degree axial tilt in screen plane (cos30 = 887, sin30 = 512 in Q10)
    int x1 = (x0 * 887 - y0 * 512) >> 10;
    int y1 = (x0 * 512 + y0 * 887) >> 10;
    *ox = cx + ((r * x1) >> 10);
    *oy = cy + ((r * y1) >> 10);
    *oz = z0;
}

static void paint_node_dot(void* canvas, int cx, int cy, unsigned col) {
    op1f_paint_box(canvas, cx - 2, cy - 1, 5, 3, col);
    op1f_paint_box(canvas, cx - 1, cy - 2, 3, 5, col);
}

static void paint_otherside_graphic(void* canvas, int solo, int swap, int sub_hz, int width_pct, u32 ms) {
    constexpr int CX = 240;
    constexpr int CY = 112;
    constexpr int R  = 78;

    // Rotation direction flips when switching L<->R to R<->L
    int dir = swap ? -1 : +1;
    int rot64 = ((int)((ms >> 6) & 63u)) * dir;

    bool head_l_on = (solo == 0 || solo == 1 || solo == 3);
    bool head_r_on = (solo == 0 || solo == 2 || solo == 3);
    bool side_l_on = (solo == 0 || solo == 1 || solo == 4);
    bool side_r_on = (solo == 0 || solo == 2 || solo == 4);

    unsigned col_hemi_l = head_l_on ? CREAM : DARK_SLATE;
    unsigned col_hemi_r = head_r_on ? CREAM : DARK_SLATE;
    unsigned col_grid_l = head_l_on ? SLATE : DARK_SLATE;
    unsigned col_grid_r = head_r_on ? SLATE : DARK_SLATE;
    unsigned col_crater_rim = (head_l_on || head_r_on) ? SILVER : DARK_SLATE;
    unsigned col_crater_sh  = (head_l_on || head_r_on) ? SLATE : DARK_SLATE;
    unsigned col_wave_l = side_l_on ? CREAM : DARK_SLATE;
    unsigned col_wave_r = side_r_on ? CREAM : DARK_SLATE;
    unsigned col_wave_dim_l = side_l_on ? SLATE : DARK_SLATE;
    unsigned col_wave_dim_r = side_r_on ? SLATE : DARK_SLATE;
    unsigned col_width_l = (side_l_on && width_pct > 0) ? RED : DARK_SLATE;
    unsigned col_width_r = (side_r_on && width_pct > 0) ? RED : DARK_SLATE;

    // Subtle calibrated crosshair behind the Moon
    op1f_paint_line(canvas, CX - R - 10, CY, CX + R + 10, CY, 1, DARK_SLATE);
    op1f_paint_line(canvas, CX, CY - R - 8, CX, CY + R + 8, 1, DARK_SLATE);

    // 3D Latitude/Longitude grid rotating at 30-degree axial tilt (front hemisphere only)
    static const int LAT_RINGS[5] = { -10, -5, 0, 5, 10 };
    for (int li = 0; li < 5; ++li) {
        int lat = LAT_RINGS[li];
        int px = 0, py = 0, pz = 0;
        for (int s = 0; s <= 64; s += 2) {
            int nx, ny, nz;
            project_moon_pt(CX, CY, R - 1, lat, s + rot64, &nx, &ny, &nz);
            if (s > 0 && nz > 40 && pz > 40) {
                bool on_r = ((px + nx) >= (CX << 1));
                op1f_paint_line(canvas, px, py, nx, ny, 1, on_r ? col_grid_r : col_grid_l);
            }
            px = nx; py = ny; pz = nz;
        }
    }
    for (int m = 0; m < 8; ++m) {
        int lon = (m * 8) + rot64;
        int px = 0, py = 0, pz = 0;
        for (int lat = -16; lat <= 16; lat += 2) {
            int nx, ny, nz;
            project_moon_pt(CX, CY, R - 1, lat, lon, &nx, &ny, &nz);
            if (lat > -16 && nz > 40 && pz > 40) {
                bool on_r = ((px + nx) >= (CX << 1));
                op1f_paint_line(canvas, px, py, nx, ny, 1, on_r ? col_grid_r : col_grid_l);
            }
            px = nx; py = ny; pz = nz;
        }
    }

    // Rotating 3D Moon craters strictly bound inside the sphere (30-degree axial tilt)
    struct Crater { int lat; int lon; int cr; };
    static const Crater CRATERS[11] = {
        { -9,  4, 13 }, {  6, 14, 10 }, { -4, 25,  8 }, { 10, 34, 11 },
        { -10, 44,  9 }, {  3, 53, 12 }, {  8, 60,  6 }, { -6, 18,  5 },
        {  11, 24,  5 }, { -11, 33,  6 }, {  1, 41,  7 }
    };
    for (int c = 0; c < 11; ++c) {
        int px, py, pz;
        project_moon_pt(CX, CY, R, CRATERS[c].lat, CRATERS[c].lon + rot64, &px, &py, &pz);
        if (pz <= 300) continue;
        int rx = (CRATERS[c].cr * pz) >> 10;
        int ry = (CRATERS[c].cr * cos64_q10(CRATERS[c].lat)) >> 10;
        bool on_right = (px >= CX);
        bool side_on = on_right ? head_r_on : head_l_on;
        paint_moon_crater_bound(canvas, CX, CY, R, px, py, rx, ry,
                                side_on ? col_crater_rim : DARK_SLATE,
                                side_on ? col_crater_sh  : DARK_SLATE);
    }

    // Large Moon sphere perimeter (64 segments, L/R hemispheres colored by SOLO)
    for (int i = 0; i < 64; ++i) {
        int x0 = CX + ((R * cos64_q10(i)) >> 10);
        int y0 = CY + ((R * sin64_q10(i)) >> 10);
        int x1 = CX + ((R * cos64_q10(i + 1)) >> 10);
        int y1 = CY + ((R * sin64_q10(i + 1)) >> 10);
        bool is_right = (cos64_q10(i) + cos64_q10(i + 1)) >= 0;
        op1f_paint_line(canvas, x0, y0, x1, y1, 2, is_right ? col_hemi_r : col_hemi_l);
    }

    // Round concentric wave arcs following the circumference of the Moon on both sides
    paint_concentric_arc(canvas, CX, CY, R + 12, -1, 7, 1, col_wave_dim_l);
    paint_concentric_arc(canvas, CX, CY, R + 12, +1, 7, 1, col_wave_dim_r);
    paint_concentric_arc(canvas, CX, CY, R + 24, -1, 8, 2, col_wave_l);
    paint_concentric_arc(canvas, CX, CY, R + 24, +1, 8, 2, col_wave_r);

    // Outer RED SPREAD arcs following the sphere circumference (expand outward with width_pct 0..400%)
    int w_ext = (width_pct * 56) >> 8;
    if (w_ext < 10) w_ext = 10;
    int r_red = R + 32 + (w_ext >> 1);
    paint_concentric_arc(canvas, CX, CY, r_red, -1, 9, 2, col_width_l);
    paint_concentric_arc(canvas, CX, CY, r_red, +1, 9, 2, col_width_r);
    if (width_pct > 0) {
        paint_node_dot(canvas, CX - r_red, CY, col_width_l);
        paint_node_dot(canvas, CX + r_red, CY, col_width_r);
    }

    // MONO cutoff line that rises with sub_hz (0..500), masks lower Moon, and shows dark gray Moon outline
    if (sub_hz > 0) {
        int rise = (sub_hz * 220) >> 10;
        int sub_y = (CY + R) - rise;
        if (sub_y < CY - 24) sub_y = CY - 24;
        op1f_paint_box(canvas, 0, sub_y + 1, 480, 224 - (sub_y + 1), BLACK);
        for (int i = 0; i < 64; ++i) {
            int x0 = CX + ((R * cos64_q10(i)) >> 10);
            int y0 = CY + ((R * sin64_q10(i)) >> 10);
            int x1 = CX + ((R * cos64_q10(i + 1)) >> 10);
            int y1 = CY + ((R * sin64_q10(i + 1)) >> 10);
            if (((y0 + y1) >> 1) > sub_y) {
                op1f_paint_line(canvas, x0, y0, x1, y1, 2, DARK_SLATE);
            }
        }
        op1f_paint_line(canvas, CX - R - 20, sub_y, CX + R + 20, sub_y, 2, SILVER);
        op1f_paint_line(canvas, CX - R - 20, sub_y - 4, CX - R - 20, sub_y + 4, 2, SILVER);
        op1f_paint_line(canvas, CX + R + 20, sub_y - 4, CX + R + 20, sub_y + 4, 2, SILVER);
    }
}

static void paint_ui(void* canvas, u32 where, u32 how, u32 ms) {
    int idx = place_idx(where);
    init_ui_place(idx);
    UiPlaceState& u = g_ui[idx];

    int vals[VALUES] = { 4, 0, 0, 100 };
    for (u32 i = 0; i < (u32)VALUES; ++i) {
        int tmp = 0;
        if (op1f_param_heard(&op1f_card_otherside, ASK, where, i, &tmp) == 0) {
            vals[i] = tmp;
        }
    }

    // Apply pending encoder turns (1 detent per step, wrapping SOLO, toggling SWAP, 10Hz SUB, 10% WIDTH)
    if (u.pending_steps[0] != 0) {
        vals[0] = wrap_mod(vals[0] + u.pending_steps[0], 5);
        (void)op1f_param_set(&op1f_card_otherside, ASK, where, 0, vals[0]);
        u.pending_steps[0] = 0;
    }
    if (u.pending_steps[1] != 0) {
        if ((u.pending_steps[1] & 1) != 0) {
            vals[1] = vals[1] ? 0 : 1;
            (void)op1f_param_set(&op1f_card_otherside, ASK, where, 1, vals[1]);
        }
        u.pending_steps[1] = 0;
    }
    if (u.pending_steps[2] != 0) {
        vals[2] = clamp_i(vals[2] + u.pending_steps[2] * 10, 0, 500);
        (void)op1f_param_set(&op1f_card_otherside, ASK, where, 2, vals[2]);
        u.pending_steps[2] = 0;
    }
    if (u.pending_steps[3] != 0) {
        vals[3] = clamp_i(vals[3] + u.pending_steps[3] * 10, 0, 400);
        (void)op1f_param_set(&op1f_card_otherside, ASK, where, 3, vals[3]);
        u.pending_steps[3] = 0;
    }

    if (u.toggle_solo) {
        u.toggle_solo = false;
        vals[0] = wrap_mod(vals[0] + 1, 5);
        (void)op1f_param_set(&op1f_card_otherside, ASK, where, 0, vals[0]);
    }
    if (u.toggle_swap) {
        u.toggle_swap = false;
        vals[1] = vals[1] ? 0 : 1;
        (void)op1f_param_set(&op1f_card_otherside, ASK, where, 1, vals[1]);
    }
    if (u.reset_mask != 0u) {
        for (u32 i = 2; i < (u32)VALUES; ++i) {
            if (u.reset_mask & (1u << i)) {
                int def_v = (i == 3u) ? 100 : 0;
                vals[i] = def_v;
                (void)op1f_param_set(&op1f_card_otherside, ASK, where, i, def_v);
            }
        }
        u.reset_mask = 0u;
    }

    int solo  = clamp_i(vals[0], 0, 4);
    int swap  = clamp_i(vals[1], 0, 1);
    int sub   = clamp_i(vals[2], 0, 500);
    int width = clamp_i(vals[3], 0, 400);

    op1f_paint_box(canvas, 0, 0, 480, 224, BLACK);

    paint_otherside_graphic(canvas, solo, swap, sub, width, ms);

    if (how & (u32)OP1F_SHOWN_OFF) {
        op1f_paint_box(canvas, 126, 80, 228, 64, CREAM);
        op1f_paint_box(canvas, 130, 84, 56, 56, SILVER);
        op1f_paint_box(canvas, 190, 84, 160, 56, BLACK);
        op1f_paint_box(canvas, 144, 113, 5, 5, DARK_SLATE);
        op1f_paint_box(canvas, 151, 106, 5, 5, DARK_SLATE);
        op1f_paint_box(canvas, 159, 113, 5, 5, DARK_SLATE);
        op1f_paint_box(canvas, 166, 113, 5, 5, DARK_SLATE);
        int ow = measure_op_text("FX OFF", 14, 3);
        paint_op_text(canvas, 270 - (ow >> 1), 105, "FX OFF", CREAM, 14, 3);
    }

    static const char* SOLO_VALS[5] = { "STEREO", "LEFT", "RIGHT", "MID", "SIDES" };
    char num_buf[16];

    // Top-Left: E1 SOLO (BLUE)
    paint_op_text(canvas, 20, 20, SOLO_VALS[solo], BLUE, 18, 4);

    // Bottom-Left: E2 SWAP (OCHRE)
    paint_op_text(canvas, 20, 186, swap ? "R<->L" : "L<->R", OCHRE, 18, 4);

    // Top-Right: E3 MONO label (12px) + "<" before value + smaller HZ
    int tr_lw = measure_op_text("MONO", 12, 3);
    paint_op_text(canvas, 460 - tr_lw, 20, "MONO", SLATE, 12, 3);
    num_buf[0] = '<';
    int_to_str(num_buf + 1, sub, 0);
    int num_w = measure_op_text(num_buf, 18, 4);
    int hz_w  = measure_op_text("HZ", 10, 3);
    paint_op_text(canvas, 460 - hz_w - 4 - num_w, 38, num_buf, SILVER, 18, 4);
    paint_op_text(canvas, 460 - hz_w, 46, "HZ", SILVER, 10, 3);

    // Bottom-Right: E4 SPREAD label (12px, same as Pitch Shifter) + value
    int br_lw = measure_op_text("SPREAD", 12, 3);
    paint_op_text(canvas, 460 - br_lw, 168, "SPREAD", RED, 12, 3);
    int_to_str(num_buf, width, '%');
    int br_w = measure_op_text(num_buf, 18, 4);
    paint_op_text(canvas, 460 - br_w, 186, num_buf, RED, 18, 4);

    if (u.help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[5] = {
            { "E1",       BLUE,   "MODE STEREO / L / R / MID / SIDES" },
            { "E1 CLICK", BLUE,   "TOGGLE STEREO / LAST SOLO" },
            { "E2",       OCHRE,  "SWAP L<->R / CLICK TOGGLE" },
            { "E3",       SILVER, "MONO <0..500 HZ / CLICK 0 HZ" },
            { "E4",       RED,    "SPREAD 0..400% / CLICK 0%" }
        };
        op_help_overlay::render(canvas, "OTHERSIDE CONTROLS", HELP_ROWS, 5, op1f_paint_box, op1f_paint_line, op1f_paint_mask);
    }
}

extern "C" void otherside_frame(const Op1fFrame* now) OP1F_NAMED("otherside_frame");
extern "C" void otherside_frame(const Op1fFrame* now) {
    if (!now || now->bytes < (u32)FRAME_LEVEL_4) return;
    u32 how = shown_how, where = shown_where;
    if (now->page == &op1f_card_otherside && now->canvas != 0 && (how & (u32)OP1F_SHOWN_UP)) {
        paint_ui(now->canvas, where, how, now->ms);
    }
}
