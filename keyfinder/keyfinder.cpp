#include "build_r6e_card.h"
#include "../op_font_34.h"
#include "../op_help_overlay.h"
#include "keyfinder_dsp.h"

extern "C" const Op1fCard op1f_card_keyfinder OP1F_NAMED("op1f_card_keyfinder");

extern "C" {
void keyfinder_frame(const Op1fFrame* now) OP1F_NAMED("keyfinder_frame");
int keyfinder_input(const Op1fInput* ev) OP1F_NAMED("keyfinder_input");
void keyfinder_process(const Op1fBlock* now) OP1F_NAMED("keyfinder_process");
void keyfinder_kept_changed(unsigned where, unsigned which, unsigned how) OP1F_NAMED("keyfinder_kept_changed");
}

namespace {

constexpr int STEP_UNIT = 1024;

// 16-bit RGB565 OP-1 Field palette (aligned with palette.svg)
constexpr unsigned COL_BLACK      = OP1F_COLOUR(0x00, 0x00, 0x00);
constexpr unsigned COL_CREAM      = OP1F_COLOUR(0xCD, 0xD0, 0xC2);
constexpr unsigned COL_BLUE       = OP1F_COLOUR(0x4C, 0x7D, 0xA8);
constexpr unsigned COL_BLUE_DIM   = OP1F_COLOUR(0x3C, 0x60, 0x87);
constexpr unsigned COL_OCHRE      = OP1F_COLOUR(0xAD, 0x89, 0x59);
constexpr unsigned COL_OCHRE_DIM  = OP1F_COLOUR(0x6E, 0x52, 0x32);
constexpr unsigned COL_SILVER     = OP1F_COLOUR(0xA2, 0xA4, 0xA6);
constexpr unsigned COL_SLATE      = OP1F_COLOUR(0x5B, 0x66, 0x70);
constexpr unsigned COL_RED        = OP1F_COLOUR(0xE5, 0x28, 0x17);
constexpr unsigned COL_GRID       = OP1F_COLOUR(0x1E, 0x25, 0x2B);

constexpr int MAX_WIN_FRAMES = 86;
constexpr int CHORD_HIST_LEN = 4;

struct KeyfinderState {
    // Left half: Project / Tape Scale (saved via OP1F_KEEP_TAPE)
    bool scale_on;
    int proj_root;      // 0..11 (C..B)
    int proj_scale;     // 0..9 (maj..blues)
    bool tape_ready;
    bool tape_needs_load;
    bool tape_dirty;

    // Right half: Live Detection controls & state
    int gate_sens;      // 0..4 (percussion/flatness gate)
    bool hold_on;
    bool has_detected;
    int cand_sel;       // 0=#1, 1=#2
    unsigned apply_flash_frames;
    bool help_open;

    // Encoder turn accumulators
    int turn_accum[4];

    // Audio shared memory cache
    kf_dsp::KfSharedMem* shared_mem;
    unsigned last_seq;

    // Chromagram & ring buffer (display thread only)
    unsigned char cur_chroma[12];
    unsigned char win_ring[MAX_WIN_FRAMES][12];
    int ring_head;
    int ring_count;

    // Detection results
    char live_chord[10];
    int cand_root[2];
    int cand_scale[2];
    int cand_score[2];
    bool cand2_likely;
    int certainty_bars; // 0..4
    int certainty_kind; // 0=WEAK, 1=NOISY, 2=FAIR, 3=CLEAR

    // Chord history (4 tiles, [3] is newest)
    char chord_hist[CHORD_HIST_LEN][10];
    char pending_chord[10];
    int pending_count;
};

static KeyfinderState g_kf = {
    false,  // scale_on (OFF by default)
    0,      // proj_root = C
    1,      // proj_scale = min
    false,  // tape_ready
    false,  // tape_needs_load
    false,  // tape_dirty
    2,      // gate_sens = 2
    true,   // hold_on (listening OFF by default)
    false,  // has_detected
    0,      // cand_sel = #1
    0u,     // apply_flash_frames
    false,  // help_open
    {0, 0, 0, 0},
    nullptr,
    0u,
    {0,0,0,0,0,0,0,0,0,0,0,0},
    {{0}},
    0,
    0,
    "---",
    {0, 0},
    {1, 0},
    {0, 0},
    false,
    0,
    0,
    {"---", "---", "---", "---"},
    "---",
    0
};

static inline int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static int wrap_mod(int val, int mod) {
    if (mod <= 0) return 0;
    while (val < 0) val += mod;
    while (val >= mod) val -= mod;
    return val;
}

static void str_copy(char* dst, const char* src, int max_len) {
    int i = 0;
    while (i < max_len - 1 && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

static bool str_eq(const char* a, const char* b) {
    int i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) return false;
        ++i;
    }
    return a[i] == b[i];
}

static void format_chord_name(char* out, int root, int chord_idx) {
    const char* r = kf_dsp::NOTE_SHORT[wrap_mod(root, 12)];
    const char* s = kf_dsp::CHORDS[chord_idx].suffix;
    int i = 0;
    while (r[i] != '\0' && i < 4) {
        out[i] = r[i];
        ++i;
    }
    int j = 0;
    while (s[j] != '\0' && i < 9) {
        out[i++] = s[j++];
    }
    out[i] = '\0';
}

static void format_key_name(char* out, int root, int scale_idx) {
    const char* r = kf_dsp::NOTE_SHORT[wrap_mod(root, 12)];
    const char* s = kf_dsp::SCALES[clamp_i(scale_idx, 0, kf_dsp::NUM_SCALE_TYPES - 1)].name;
    int i = 0;
    while (r[i] != '\0' && i < 4) {
        out[i] = r[i];
        ++i;
    }
    out[i++] = ' ';
    int j = 0;
    while (s[j] != '\0' && i < 11) {
        out[i++] = s[j++];
    }
    out[i] = '\0';
}

// Parse {"on":1,"root":0,"scale":1} without libc
static bool parse_tape_json(const char* txt, bool& out_on, int& out_root, int& out_scale) {
    if (!txt) return false;
    bool got_on = false, got_root = false, got_scale = false;
    int on_val = 1, root_val = 0, scale_val = 1;
    for (int i = 0; txt[i] != '\0'; ++i) {
        if (txt[i] == '"' && txt[i+1] == 'o' && txt[i+2] == 'n' && txt[i+3] == '"') {
            int k = i + 4;
            while (txt[k] == ' ' || txt[k] == ':') ++k;
            if (txt[k] >= '0' && txt[k] <= '9') {
                on_val = txt[k] - '0';
                got_on = true;
            }
        } else if (txt[i] == '"' && txt[i+1] == 'r' && txt[i+2] == 'o' && txt[i+3] == 'o' && txt[i+4] == 't' && txt[i+5] == '"') {
            int k = i + 6;
            while (txt[k] == ' ' || txt[k] == ':') ++k;
            int v = 0;
            bool any = false;
            while (txt[k] >= '0' && txt[k] <= '9') {
                v = v * 10 + (txt[k] - '0');
                any = true;
                ++k;
            }
            if (any) { root_val = v; got_root = true; }
        } else if (txt[i] == '"' && txt[i+1] == 's' && txt[i+2] == 'c' && txt[i+3] == 'a' && txt[i+4] == 'l' && txt[i+5] == 'e' && txt[i+6] == '"') {
            int k = i + 7;
            while (txt[k] == ' ' || txt[k] == ':') ++k;
            int v = 0;
            bool any = false;
            while (txt[k] >= '0' && txt[k] <= '9') {
                v = v * 10 + (txt[k] - '0');
                any = true;
                ++k;
            }
            if (any) { scale_val = v; got_scale = true; }
        }
    }
    if (got_on && got_root && got_scale) {
        out_on = (on_val != 0);
        out_root = wrap_mod(root_val, 12);
        out_scale = clamp_i(scale_val, 0, kf_dsp::NUM_SCALE_TYPES - 1);
        return true;
    }
    return false;
}

static void format_tape_json(char* out, bool on, int root, int scale) {
    // {"on":1,"root":11,"scale":7}
    int i = 0;
    const char* p1 = "{\"on\":";
    while (*p1) out[i++] = *p1++;
    out[i++] = on ? '1' : '0';
    const char* p2 = ",\"root\":";
    while (*p2) out[i++] = *p2++;
    if (root >= 10) {
        out[i++] = '1';
        out[i++] = static_cast<char>('0' + (root - 10));
    } else {
        out[i++] = static_cast<char>('0' + root);
    }
    const char* p3 = ",\"scale\":";
    while (*p3) out[i++] = *p3++;
    out[i++] = static_cast<char>('0' + clamp_i(scale, 0, 9));
    out[i++] = '}';
    out[i] = '\0';
}

static void reset_detection_history() {
    g_kf.ring_head = 0;
    g_kf.ring_count = 0;
    for (int i = 0; i < 12; ++i) g_kf.cur_chroma[i] = 0;
    str_copy(g_kf.live_chord, "---", 10);
    str_copy(g_kf.pending_chord, "---", 10);
    g_kf.pending_count = 0;
    for (int i = 0; i < CHORD_HIST_LEN; ++i) {
        str_copy(g_kf.chord_hist[i], "---", 10);
    }
    g_kf.certainty_bars = 0;
    g_kf.certainty_kind = 0;
    g_kf.has_detected = false;
}

// Fast integer square root for 32-bit unsigned
static unsigned isqrt_u32(unsigned n) {
    unsigned x = n;
    unsigned c = 0u;
    unsigned d = 1u << 30;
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

static void analyze_new_audio_frame(const kf_dsp::KfSharedMem* mem) {
    // Fold 3 octaves into 12 chroma bins
    unsigned raw_c[12];
    unsigned max_c = 1u;
    unsigned sum_c = 0u;
    for (int c = 0; c < 12; ++c) {
        int p0 = mem->bin_power[c];
        int p1 = mem->bin_power[c + 12];
        int p2 = mem->bin_power[c + 24];
        unsigned v = static_cast<unsigned>((p0 > 0 ? p0 : 0) + (p1 > 0 ? p1 : 0) + (p2 > 0 ? p2 : 0));
        // Compress dynamic range with integer sqrt
        unsigned mag = isqrt_u32(v);
        raw_c[c] = mag;
        sum_c += mag;
        if (mag > max_c) max_c = mag;
    }

    // Silence / weak input check
    unsigned energy = mem->total_energy;
    if (energy < 16u || max_c < 4u) {
        for (int i = 0; i < 12; ++i) g_kf.cur_chroma[i] = 0;
        str_copy(g_kf.live_chord, "---", 10);
        g_kf.certainty_bars = 0;
        g_kf.certainty_kind = 0; // WEAK
        return;
    }

    // Normalize cur_chroma to 0..255 with light temporal smoothing (1/2 prev + 1/2 new)
    for (int c = 0; c < 12; ++c) {
        unsigned num = raw_c[c] * 255u;
        unsigned val = 0u;
        for (int b = 7; b >= 0; --b) {
            unsigned trial = max_c << b;
            if (num >= trial) {
                num -= trial;
                val |= (1u << b);
            }
        }
        if (val > 255u) val = 255u;
        unsigned smoothed = (static_cast<unsigned>(g_kf.cur_chroma[c]) + val) >> 1;
        g_kf.cur_chroma[c] = static_cast<unsigned char>(smoothed);
    }

    // Spectral peakiness & percussion gate
    // mean_c * 12 == sum_c. Compare max_c * 12 vs sum_c * threshold.
    unsigned peak_score = max_c * 12u; // relative to sum_c
    unsigned hf = mem->hf_ratio;
    // Gate sensitivity 0..4: higher = stricter rejection of percussive/flat audio
    static const unsigned HF_LIMITS[5] = { 240u, 200u, 165u, 130u, 100u };
    static const unsigned FLAT_MULTS[5] = { 1u, 2u, 2u, 3u, 3u };
    bool is_noisy = (hf > HF_LIMITS[g_kf.gate_sens]) || (peak_score < sum_c * FLAT_MULTS[g_kf.gate_sens]);

    if (is_noisy) {
        str_copy(g_kf.live_chord, "---", 10);
        g_kf.certainty_bars = 1;
        g_kf.certainty_kind = 1; // NOISY
        return;
    }

    // Push into sliding window ring buffer
    for (int c = 0; c < 12; ++c) {
        g_kf.win_ring[g_kf.ring_head][c] = g_kf.cur_chroma[c];
    }
    g_kf.ring_head += 1;
    if (g_kf.ring_head >= MAX_WIN_FRAMES) g_kf.ring_head = 0;
    if (g_kf.ring_count < MAX_WIN_FRAMES) g_kf.ring_count += 1;

    // Instant chord detection on cur_chroma
    int best_chord_root = 0;
    int best_chord_type = 0;
    int best_chord_score = -999999;
    for (int r = 0; r < 12; ++r) {
        for (int t = 0; t < kf_dsp::NUM_CHORD_TYPES; ++t) {
            const kf_dsp::ChordDef& cd = kf_dsp::CHORDS[t];
            unsigned mask = 0u;
            int score = 0;
            for (int k = 0; k < cd.len; ++k) {
                int pc = kf_dsp::wrap12(r + cd.intervals[k]);
                mask |= (1u << pc);
                int w = (k == 0) ? 3 : 2;
                score += static_cast<int>(g_kf.cur_chroma[pc]) * w;
            }
            for (int pc = 0; pc < 12; ++pc) {
                if (((mask >> pc) & 1u) == 0u) {
                    score -= static_cast<int>(g_kf.cur_chroma[pc]) * 2;
                }
            }
            // Slight preference for triads over 4-note chords unless 7th is strong
            if (cd.len == 3) score += 80;
            if (score > best_chord_score) {
                best_chord_score = score;
                best_chord_root = r;
                best_chord_type = t;
            }
        }
    }

    if (best_chord_score > 200) {
        char cname[10];
        format_chord_name(cname, best_chord_root, best_chord_type);
        str_copy(g_kf.live_chord, cname, 10);
        if (str_eq(cname, g_kf.pending_chord)) {
            g_kf.pending_count += 1;
        } else {
            str_copy(g_kf.pending_chord, cname, 10);
            g_kf.pending_count = 1;
        }
        // Push to chord history after 2 consistent frames and if different from newest
        if (g_kf.pending_count == 2 && !str_eq(cname, g_kf.chord_hist[CHORD_HIST_LEN - 1])) {
            for (int i = 0; i < CHORD_HIST_LEN - 1; ++i) {
                str_copy(g_kf.chord_hist[i], g_kf.chord_hist[i + 1], 10);
            }
            str_copy(g_kf.chord_hist[CHORD_HIST_LEN - 1], cname, 10);
        }
    } else {
        str_copy(g_kf.live_chord, "---", 10);
    }

    // Key / scale detection over fixed 8-second window
    int win_len = MAX_WIN_FRAMES;
    if (win_len > g_kf.ring_count) win_len = g_kf.ring_count;
    unsigned win_chroma[12] = {0};
    int idx = g_kf.ring_head - 1;
    for (int f = 0; f < win_len; ++f) {
        if (idx < 0) idx += MAX_WIN_FRAMES;
        for (int c = 0; c < 12; ++c) {
            win_chroma[c] += g_kf.win_ring[idx][c];
        }
        --idx;
    }

    int top1_r = 0, top1_s = 0, top1_sc = -99999999;
    int top2_r = 0, top2_s = 1, top2_sc = -99999999;

    for (int r = 0; r < 12; ++r) {
        for (int s = 0; s < kf_dsp::NUM_SCALE_TYPES; ++s) {
            const kf_dsp::ScaleDef& sd = kf_dsp::SCALES[s];
            unsigned mask = 0u;
            int sc = 0;
            for (int k = 0; k < sd.len; ++k) {
                int pc = kf_dsp::wrap12(r + sd.intervals[k]);
                mask |= (1u << pc);
                int w = (k == 0) ? 3 : ((sd.intervals[k] == 7) ? 2 : 1);
                sc += static_cast<int>(win_chroma[pc]) * w;
            }
            for (int pc = 0; pc < 12; ++pc) {
                if (((mask >> pc) & 1u) == 0u) {
                    sc -= static_cast<int>(win_chroma[pc]) * 2;
                }
            }
            // Slight tie-breaker for MAJ/MIN over modes
            if (s <= 1) sc += win_len * 20;

            if (sc > top1_sc) {
                top2_sc = top1_sc; top2_r = top1_r; top2_s = top1_s;
                top1_sc = sc; top1_r = r; top1_s = s;
            } else if (sc > top2_sc) {
                top2_sc = sc; top2_r = r; top2_s = s;
            }
        }
    }

    g_kf.cand_root[0] = top1_r;
    g_kf.cand_scale[0] = top1_s;
    g_kf.cand_score[0] = top1_sc;
    g_kf.cand_root[1] = top2_r;
    g_kf.cand_scale[1] = top2_s;
    g_kf.cand_score[1] = top2_sc;
    int s1 = top1_sc > 0 ? top1_sc : 0;
    int s2 = top2_sc > 0 ? top2_sc : 0;
    g_kf.cand2_likely = (s1 > 0 && s2 * 7 > s1 * 3);
    if (!g_kf.cand2_likely) g_kf.cand_sel = 0;
    g_kf.has_detected = true;

    // Source Readability / Certainty (4 bars)
    int margin = top1_sc - top2_sc;
    int min_clear_margin = win_len * 45;
    if (peak_score >= sum_c * 3u && hf < 110u && margin >= min_clear_margin) {
        g_kf.certainty_bars = 4;
        g_kf.certainty_kind = 3; // CLEAR
    } else if (peak_score >= sum_c * 2u && margin >= (min_clear_margin >> 1)) {
        g_kf.certainty_bars = 3;
        g_kf.certainty_kind = 2; // FAIR
    } else {
        g_kf.certainty_bars = 2;
        g_kf.certainty_kind = 1; // NOISY
    }
}

// --- Isometric Keyboard Buffer (Left Half: x = 20..219, y = 98..161) ---
constexpr int KB_X = 20;
constexpr int KB_Y = 98;
constexpr int KB_W = 200;
constexpr int KB_H = 64;
static unsigned short s_kb_buf[KB_W * KB_H];
static bool s_kb_valid = false;
static bool s_kb_on = false;
static int s_kb_root = -1;
static int s_kb_scale = -1;

static inline void kb_put(int sx, int sy, unsigned short col) {
    int lx = sx - KB_X;
    int ly = sy - KB_Y;
    if (lx >= 0 && lx < KB_W && ly >= 0 && ly < KB_H) {
        s_kb_buf[ly * KB_W + lx] = col;
    }
}

static void kb_hline(int x0, int x1, int y, unsigned short col) {
    if (y < KB_Y || y >= KB_Y + KB_H) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < KB_X) x0 = KB_X;
    if (x1 >= KB_X + KB_W) x1 = KB_X + KB_W - 1;
    if (x0 > x1) return;
    unsigned short* row = &s_kb_buf[(y - KB_Y) * KB_W - KB_X];
    for (int x = x0; x <= x1; ++x) row[x] = col;
}

static void kb_fill_rect(int x0, int y0, int w, int h, unsigned short col) {
    for (int r = 0; r <= h; ++r) kb_hline(x0, x0 + w, y0 + r, col);
}

static void kb_line(int x0, int y0, int x1, int y1, unsigned short col) {
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        kb_put(x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err << 1;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

static void draw_iso_box_buf(
    int x0, int y0, int w, int h, int dx, int dy,
    unsigned short top_fill, unsigned short front_fill, unsigned short side_fill, unsigned short outline
) {
    int x1 = x0 + w;
    int y1 = y0 + h;
    int tx0 = x0 + dx;
    int ty0 = y0 + dy;
    int tx1 = x1 + dx;
    int ty1 = y0 + dy;
    int bx0 = x0 + dx;
    int by0 = y1 + dy;

    int adx = (x0 > tx0) ? (x0 - tx0) : (tx0 - x0);
    int ady = (y0 > ty0) ? (y0 - ty0) : (ty0 - y0);
    int sx = (tx0 < x0) ? 1 : -1;
    int sy = (ty0 < y0) ? 1 : -1;

    {
        int px = tx0, py = ty0, err = adx - ady;
        for (;;) {
            for (int r = 0; r <= h; ++r) kb_put(px, py + r, side_fill);
            if (px == x0 && py == y0) break;
            int e2 = err << 1;
            if (e2 > -ady) { err -= ady; px += sx; }
            if (e2 < adx)  { err += adx; py += sy; }
        }
    }
    {
        int px = tx0, py = ty0, err = adx - ady;
        for (;;) {
            kb_hline(px, px + w, py, top_fill);
            if (px == x0 && py == y0) break;
            int e2 = err << 1;
            if (e2 > -ady) { err -= ady; px += sx; }
            if (e2 < adx)  { err += adx; py += sy; }
        }
    }
    kb_fill_rect(x0, y0, w, h, front_fill);

    kb_line(tx0, ty0, x0, y0, outline);
    kb_line(x0, y0, x0, y1, outline);
    kb_line(x0, y1, bx0, by0, outline);
    kb_line(bx0, by0, tx0, ty0, outline);
    kb_line(tx0, ty0, tx1, ty1, outline);
    kb_line(tx1, ty1, x1, y0, outline);
    kb_line(x1, y0, x0, y0, outline);
    kb_line(x0, y0, tx0, ty0, outline);
    kb_line(x0, y0, x1, y0, outline);
    kb_line(x1, y0, x1, y1, outline);
    kb_line(x1, y1, x0, y1, outline);
    kb_line(x0, y1, x0, y0, outline);
}

static void render_iso_keyboard_buf(bool scale_on, int root, int scale_idx) {
    static const int WHITE_NOTES[7] = { 5, 7, 9, 11, 0, 2, 4 }; // F..E
    static const int BLACK_NOTES[5] = { 6, 8, 10, 1, 3 };
    static const int BLACK_AFTER[5] = { 0, 1, 2, 4, 5 };

    unsigned mask = scale_on ? kf_dsp::scale_mask(root, scale_idx) : 0u;

    const unsigned short off_top = OP1F_COLOUR(0x0E, 0x12, 0x16);
    const unsigned short off_fr  = OP1F_COLOUR(0x09, 0x0C, 0x0F);
    const unsigned short off_sd  = OP1F_COLOUR(0x06, 0x08, 0x0A);
    const unsigned short off_out = OP1F_COLOUR(0x3A, 0x44, 0x4E);
    const unsigned short blk_out = OP1F_COLOUR(0x00, 0x00, 0x00);

    const unsigned short root_top = OP1F_COLOUR(0x4C, 0x7D, 0xA8);
    const unsigned short root_fr  = OP1F_COLOUR(0x32, 0x54, 0x72);
    const unsigned short root_sd  = OP1F_COLOUR(0x1E, 0x35, 0x4A);

    const unsigned short w_scl_top = OP1F_COLOUR(0xCD, 0xD0, 0xC2);
    const unsigned short w_scl_fr  = OP1F_COLOUR(0x8A, 0x8E, 0x90);
    const unsigned short w_scl_sd  = OP1F_COLOUR(0x4A, 0x52, 0x5A);
    const unsigned short w_scl_out = OP1F_COLOUR(0x11, 0x14, 0x18);

    const unsigned short b_scl_top = OP1F_COLOUR(0xA2, 0xA4, 0xA6);
    const unsigned short b_scl_fr  = OP1F_COLOUR(0x68, 0x73, 0x7D);
    const unsigned short b_scl_sd  = OP1F_COLOUR(0x36, 0x3E, 0x46);

    constexpr int w_dx = -11;
    constexpr int w_dy = -22;
    constexpr int white_front_y = 136;
    constexpr int white_w = 26;
    constexpr int white_h = 22;
    constexpr int white_front_x = 31;

    for (int w = 6; w >= 0; --w) {
        int note = WHITE_NOTES[w];
        int kx = white_front_x + w * white_w;
        bool is_root = scale_on && (note == root);
        bool in_scl = scale_on && (((mask >> note) & 1u) != 0u);
        unsigned short top_f = off_top, fr_f = off_fr, sd_f = off_sd, out_c = off_out;
        if (is_root) {
            top_f = root_top; fr_f = root_fr; sd_f = root_sd; out_c = blk_out;
        } else if (in_scl) {
            top_f = w_scl_top; fr_f = w_scl_fr; sd_f = w_scl_sd; out_c = w_scl_out;
        }
        draw_iso_box_buf(kx, white_front_y, white_w, white_h, w_dx, w_dy, top_f, fr_f, sd_f, out_c);
    }

    constexpr int b_dx = -7;
    constexpr int b_dy = -13;
    constexpr int black_w = 14;
    constexpr int black_h = 13;
    constexpr int black_front_y = white_front_y + w_dy;

    for (int b = 4; b >= 0; --b) {
        int note = BLACK_NOTES[b];
        int a = BLACK_AFTER[b];
        int bx = white_front_x + a * white_w + white_w + w_dx - (black_w >> 1);
        bool is_root = scale_on && (note == root);
        bool in_scl = scale_on && (((mask >> note) & 1u) != 0u);
        unsigned short top_f = off_top, fr_f = off_fr, sd_f = off_sd, out_c = off_out;
        if (is_root) {
            top_f = root_top; fr_f = root_fr; sd_f = root_sd; out_c = blk_out;
        } else if (in_scl) {
            top_f = b_scl_top; fr_f = b_scl_fr; sd_f = b_scl_sd; out_c = blk_out;
        }
        draw_iso_box_buf(bx, black_front_y, black_w, black_h, b_dx, b_dy, top_f, fr_f, sd_f, out_c);
    }
}

static void paint_text(void* canvas, int x, int y, const char* txt, unsigned col, int cell_h, int gap) {
    op_font_34::paint_aa(canvas, x, y, txt, col, cell_h, gap, 1, op1f_paint_mask);
}

static void paint_outline_box(void* canvas, int x, int y, int w, int h, unsigned col) {
    op1f_paint_line(canvas, x, y, x + w - 1, y, 1, col);
    op1f_paint_line(canvas, x, y + h - 1, x + w - 1, y + h - 1, 1, col);
    op1f_paint_line(canvas, x, y, x, y + h - 1, 1, col);
    op1f_paint_line(canvas, x + w - 1, y, x + w - 1, y + h - 1, 1, col);
}

static void render_page(void* canvas, bool shift_held) {
    constexpr int W = 480;
    constexpr int H = 224;
    op1f_paint_box(canvas, 0, 0, W, H, COL_BLACK);

    // Center divider: Project Scale (left) | Live Detect (right)
    op1f_paint_line(canvas, 239, 14, 239, 210, 1, COL_GRID);

    // ==================== LEFT HALF: PROJECT / TAPE SCALE ====================
    constexpr int lx = 20;

    // "TAPE SCALE" label (blue)
    paint_text(canvas, lx, 14, "TAPE SCALE", COL_BLUE, 10, 2);

    // E1 Root & E2 Scale
    if (g_kf.scale_on) {
        const char* root_str = kf_dsp::NOTE_SHORT[g_kf.proj_root];
        paint_text(canvas, lx, 38, root_str, COL_BLUE, 28, 3);
        int root_w = op_font_34::measure(root_str, 28, 3);
        const char* scl_str = kf_dsp::SCALES[g_kf.proj_scale].name;
        paint_text(canvas, lx + root_w + 10, 38, scl_str, COL_OCHRE, 28, 3);
    } else {
        paint_text(canvas, lx, 38, "OFF", COL_SLATE, 28, 3);
    }

    // Cached 1-octave isometric keyboard
    if (!s_kb_valid || s_kb_on != g_kf.scale_on || s_kb_root != g_kf.proj_root || s_kb_scale != g_kf.proj_scale) {
        for (int i = 0; i < KB_W * KB_H; ++i) s_kb_buf[i] = static_cast<unsigned short>(COL_BLACK);
        render_iso_keyboard_buf(g_kf.scale_on, g_kf.proj_root, g_kf.proj_scale);
        s_kb_on = g_kf.scale_on;
        s_kb_root = g_kf.proj_root;
        s_kb_scale = g_kf.proj_scale;
        s_kb_valid = true;
    }
    op1f_paint_block(canvas, KB_X, KB_Y, KB_W, KB_H, s_kb_buf, KB_W, -1);

    // Scale notes below the keyboard (root highlighted in blue)
    if (g_kf.scale_on) {
        int nx = lx;
        const kf_dsp::ScaleDef& sd = kf_dsp::SCALES[g_kf.proj_scale];
        for (int k = 0; k < sd.len; ++k) {
            const char* n = kf_dsp::NOTE_SHORT[kf_dsp::wrap12(g_kf.proj_root + sd.intervals[k])];
            unsigned ncol = (k == 0) ? COL_BLUE : COL_CREAM;
            paint_text(canvas, nx, 180, n, ncol, 12, 2);
            nx += op_font_34::measure(n, 12, 2) + 8;
        }
    }

    // ==================== RIGHT HALF: LIVE AUDIO DETECTION ====================
    constexpr int rx = 252;

    // Top label (grey)
    paint_text(canvas, rx, 14, "SCALE DETECTIVE", COL_SILVER, 10, 3);

    // Listening state: OFF / ... / Detected Scale #1 (grey)
    if (g_kf.hold_on) {
        paint_text(canvas, rx, 36, "OFF", COL_SLATE, 28, 3);
    } else if (!g_kf.has_detected) {
        paint_text(canvas, rx, 36, "...", COL_SILVER, 28, 3);
    } else {
        char k1_txt[16];
        format_key_name(k1_txt, g_kf.cand_root[0], g_kf.cand_scale[0]);
        unsigned k1_col = (g_kf.cand_sel == 0) ? COL_SILVER : COL_SLATE;
        paint_text(canvas, rx, 36, k1_txt, k1_col, 28, 3);
    }

    // 4-Bar Vertical Reliability / Certainty Meter (top-right)
    unsigned bar_col = COL_SLATE;
    const char* cert_word = "WEAK";
    if (g_kf.certainty_kind == 3) {
        bar_col = COL_BLUE;
        cert_word = "CLEAR";
    } else if (g_kf.certainty_kind == 2) {
        bar_col = COL_CREAM;
        cert_word = "FAIR";
    } else if (g_kf.certainty_kind == 1) {
        bar_col = COL_OCHRE;
        cert_word = "NOISY";
    } else {
        bar_col = COL_RED;
        cert_word = "WEAK";
    }
    for (int b = 0; b < 4; ++b) {
        int bx = 420 + b * 10;
        int bh = 7 + b * 5;
        int by = 64 - bh;
        unsigned col = (b < g_kf.certainty_bars) ? bar_col : COL_GRID;
        op1f_paint_box(canvas, bx, by, 7, bh, col);
    }
    int cw = op_font_34::measure(cert_word, 10, 2);
    paint_text(canvas, 457 - cw, 72, cert_word, bar_col, 10, 2);

    // Option #2 only when > 30% likely
    if (!g_kf.hold_on && g_kf.has_detected && g_kf.cand2_likely) {
        char k2_txt[20];
        k2_txt[0] = 'O'; k2_txt[1] = 'R'; k2_txt[2] = ':'; k2_txt[3] = ' ';
        format_key_name(k2_txt + 4, g_kf.cand_root[1], g_kf.cand_scale[1]);
        unsigned k2_col = (g_kf.cand_sel == 1) ? COL_SILVER : COL_SLATE;
        paint_text(canvas, rx, 72, k2_txt, k2_col, 10, 2);
    }

    // CHORDS DETECTED label above the 4 chord tiles (grey)
    paint_text(canvas, rx, 98, "CHORDS DETECTED", COL_SILVER, 10, 2);
    for (int i = 0; i < CHORD_HIST_LEN; ++i) {
        int tx = rx + i * 53;
        bool newest = (i == CHORD_HIST_LEN - 1);
        paint_outline_box(canvas, tx, 114, 49, 24, newest ? COL_SLATE : COL_GRID);
        int tw = op_font_34::measure(g_kf.chord_hist[i], 10, 2);
        int text_x = tx + ((49 - tw) >> 1);
        if (text_x < tx + 2) text_x = tx + 2;
        paint_text(canvas, text_x, 121, g_kf.chord_hist[i], newest ? COL_SILVER : COL_SLATE, 10, 2);
    }

    // NOISE/PERC GATE label (red) + 5-bar vertical chart on right (E4 turn)
    paint_text(canvas, rx, 158, "NOISE/PERC GATE", COL_RED, 10, 2);
    for (int b = 0; b < 5; ++b) {
        int bx = 410 + b * 10;
        int bh = 6 + b * 3;
        int by = 172 - bh;
        unsigned col = (b <= g_kf.gate_sens) ? COL_RED : COL_GRID;
        op1f_paint_box(canvas, bx, by, 7, bh, col);
    }

    // Left-pointing arrow + APPLY TO TAPE SCALE at bottom (greyed out by default; SHIFT reveals; SHIFT+E4 applies)
    constexpr unsigned COL_DIM_GREY = OP1F_COLOUR(0x36, 0x3E, 0x46);
    unsigned apply_col = (g_kf.apply_flash_frames > 0u) ? COL_BLUE : (shift_held ? COL_CREAM : COL_DIM_GREY);
    op1f_paint_line(canvas, rx, 196, rx + 10, 196, 1, apply_col);
    op1f_paint_line(canvas, rx, 196, rx + 4, 192, 1, apply_col);
    op1f_paint_line(canvas, rx, 196, rx + 4, 200, 1, apply_col);
    paint_text(canvas, rx + 15, 192, "APPLY TO TAPE SCALE", apply_col, 10, 2);

    // Help overlay (when Help key is pressed)
    if (g_kf.help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[6] = {
            { "SHIFT+MET", COL_CREAM,  "OPEN OR CLOSE KEYFINDER" },
            { "E1",        COL_BLUE,   "TAPE ROOT / CLICK ON-OFF" },
            { "E2",        COL_OCHRE,  "TAPE SCALE / CLICK #1-#2" },
            { "E3",        COL_SILVER, "CLICK LISTENING ON-OFF" },
            { "E4",        COL_RED,    "NOISE GATE / CLICK RESET" },
            { "SHIFT+E4",  COL_RED,    "APPLY TO TAPE SCALE" }
        };
        op_help_overlay::render(
            canvas, "KEYFINDER CONTROLS", HELP_ROWS, 6,
            op1f_paint_box, op1f_paint_line, op1f_paint_mask
        );
    }
}

} // namespace

extern "C" void keyfinder_process(const Op1fBlock* now) {
    if (!now || now->bytes < 36 || !now->left || !now->right) return;
    if (!g_kf.shared_mem) {
        void* raw = op1f_memory(&op1f_card_keyfinder, 0u);
        if (!raw) return;
        g_kf.shared_mem = static_cast<kf_dsp::KfSharedMem*>(raw);
    }
    kf_dsp::KfSharedMem* mem = g_kf.shared_mem;
    const int* L = now->left;
    const int* R = now->right;
    // 64 frames -> 16 decimated stereo samples (4x boxcar decimation)
    for (int i = 0; i < 64; i += 4) {
        int l0 = L[i] >> 16, l1 = L[i + 1] >> 16, l2 = L[i + 2] >> 16, l3 = L[i + 3] >> 16;
        int r0 = R[i] >> 16, r1 = R[i + 1] >> 16, r2 = R[i + 2] >> 16, r3 = R[i + 3] >> 16;
        int dec_l = (l0 + l1 + l2 + l3) >> 2;
        int dec_r = (r0 + r1 + r2 + r3) >> 2;
        kf_dsp::process_decimated_stereo(mem, dec_l, dec_r);
    }
}

extern "C" void keyfinder_kept_changed(unsigned where, unsigned which, unsigned how) {
    (void)which;
    (void)how;
    if (where == OP1F_KEEP_TAPE) {
        g_kf.tape_ready = true;
        g_kf.tape_needs_load = true;
    }
}

extern "C" void keyfinder_frame(const Op1fFrame* now) {
    if (!now || now->bytes < 40) return;

    if (!g_kf.shared_mem) {
        void* raw = op1f_memory(&op1f_card_keyfinder, 0u);
        if (raw) g_kf.shared_mem = static_cast<kf_dsp::KfSharedMem*>(raw);
    }

    // Handle per-Tape load & save on display thread
    if (g_kf.tape_needs_load) {
        g_kf.tape_needs_load = false;
        char buf[64];
        int n = op1f_value_get(&op1f_card_keyfinder, OP1F_KEEP_TAPE, 0u, "kf_scale", buf, sizeof(buf));
        if (n > 0) {
            bool on = false;
            int r = 0, s = 1;
            if (parse_tape_json(buf, on, r, s)) {
                unsigned m = op1f_mask();
                g_kf.scale_on = on;
                g_kf.proj_root = r;
                g_kf.proj_scale = s;
                g_kf.tape_dirty = false;
                op1f_unmask(m);
            }
        }
    }

    if (g_kf.tape_dirty && g_kf.tape_ready) {
        char buf[64];
        format_tape_json(buf, g_kf.scale_on, g_kf.proj_root, g_kf.proj_scale);
        int rc = op1f_value_set(&op1f_card_keyfinder, OP1F_KEEP_TAPE, 0u, "kf_scale", buf);
        if (rc == 0) {
            g_kf.tape_dirty = false;
        }
    }

    // Poll audio stage snapshot
    if (g_kf.shared_mem) {
        unsigned seq = g_kf.shared_mem->frame_seq;
        if (seq != g_kf.last_seq) {
            g_kf.last_seq = seq;
            if (!g_kf.hold_on) {
                analyze_new_audio_frame(g_kf.shared_mem);
            }
        }
    }

    if (g_kf.apply_flash_frames > 0u) {
        --g_kf.apply_flash_frames;
    }

    if (now->canvas != nullptr && now->page == &op1f_card_keyfinder) {
        render_page(now->canvas, now->shift != 0u);
    }
}

extern "C" int keyfinder_input(const Op1fInput* ev) {
    if (!ev || ev->bytes < 36) return 0;

    // Shift + Metronome (key == 1) opens or closes Keyfinder from any mode
    bool is_shift_down = (ev->what == OP1F_DOWN_SHIFT) || (ev->what == OP1F_DOWN && ev->shift != 0u);
    if (is_shift_down && ev->key == 1u) {
        if (ev->mine != 0u) {
            op1f_page_close(&op1f_card_keyfinder);
        } else {
            (void)op1f_page_show(&op1f_card_keyfinder, nullptr, OP1F_PAGE_STAYS);
        }
        return 1;
    }

    if (ev->mine == 0u) return 0;

    // Help key toggles overlay
    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 0u) {
        g_kf.help_open = !g_kf.help_open;
        return 1;
    }
    if (g_kf.help_open) {
        if (ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) {
            g_kf.help_open = false;
        }
        return 1;
    }

    unsigned mask = op1f_mask();

    // Encoder clicks (54..57)
    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 54u) {
        g_kf.scale_on = !g_kf.scale_on;
        g_kf.tape_dirty = true;
        op1f_unmask(mask);
        return 1;
    }
    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 55u) {
        if (g_kf.cand2_likely) {
            g_kf.cand_sel = (g_kf.cand_sel == 0) ? 1 : 0;
        } else {
            g_kf.cand_sel = 0;
        }
        op1f_unmask(mask);
        return 1;
    }
    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 56u) {
        g_kf.hold_on = !g_kf.hold_on;
        op1f_unmask(mask);
        return 1;
    }
    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 57u) {
        if (is_shift_down) {
            if (g_kf.has_detected && !g_kf.hold_on) {
                g_kf.proj_root = g_kf.cand_root[g_kf.cand_sel];
                g_kf.proj_scale = g_kf.cand_scale[g_kf.cand_sel];
                g_kf.scale_on = true;
                g_kf.tape_dirty = true;
                g_kf.apply_flash_frames = 25u;
            }
        } else {
            reset_detection_history();
        }
        op1f_unmask(mask);
        return 1;
    }

    // Encoder turns (0..3)
    if (ev->what == OP1F_TURN && ev->key < 4u) {
        int knob = static_cast<int>(ev->key);
        int acc = g_kf.turn_accum[knob] + ev->turn;
        int steps = (acc >= 0) ? (acc >> 10) : -static_cast<int>((static_cast<unsigned>(-acc)) >> 10);
        if (steps != 0) {
            acc -= steps * STEP_UNIT;
            if (knob == 0) {
                g_kf.scale_on = true;
                g_kf.proj_root = wrap_mod(g_kf.proj_root + steps, 12);
                g_kf.tape_dirty = true;
            } else if (knob == 1) {
                g_kf.scale_on = true;
                g_kf.proj_scale = wrap_mod(g_kf.proj_scale + steps, kf_dsp::NUM_SCALE_TYPES);
                g_kf.tape_dirty = true;
            } else if (knob == 3) {
                g_kf.gate_sens = clamp_i(g_kf.gate_sens + steps, 0, 4);
            }
        }
        g_kf.turn_accum[knob] = acc;
        op1f_unmask(mask);
        return 1;
    }

    op1f_unmask(mask);
    return 0;
}
