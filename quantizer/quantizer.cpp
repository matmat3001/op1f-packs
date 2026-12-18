#include "build_r3_card.h"
#include "../op_font_34.h"
#include "../op_help_overlay.h"

extern "C" const Op1fCard op1f_card_quantizer OP1F_NAMED("op1f_card_quantizer");

extern "C" {
void quantizer_tick(const Op1fTick* now) OP1F_NAMED("quantizer_tick");
int quantizer_key(const Op1fKey* event) OP1F_NAMED("quantizer_key");
void quantizer_run(unsigned host, unsigned how) OP1F_NAMED("quantizer_run");
void quantizer_frame(const Op1fFrame* now) OP1F_NAMED("quantizer_frame");
int quantizer_input(const Op1fInput* ev) OP1F_NAMED("quantizer_input");
void quantizer_option_changed(unsigned option, unsigned value) OP1F_NAMED("quantizer_option_changed");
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

constexpr int STEP_UNIT = 1024;

// Merged 96-pulse-per-quarter straight and triplet divisions (index 0 = OFF; 1/4 = 96)
constexpr int NUM_RATE_DIVS = 11;
constexpr unsigned RATE_DIVS[NUM_RATE_DIVS] = {
    0u, 192u, 128u, 96u, 64u, 48u, 32u, 24u, 16u, 12u, 8u
};
constexpr const char* RATE_LABELS[NUM_RATE_DIVS] = {
    "OFF", "1/2", "1/2T", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T"
};

// Gate percentages in 10% steps (10%..100%); 100% (index 9) holds full step
constexpr int NUM_GATES = 10;
constexpr int GATE_FULL_IDX = 9;
constexpr unsigned GATE_PCT[NUM_GATES] = {
    10u, 20u, 30u, 40u, 50u, 60u, 70u, 80u, 90u, 100u
};
constexpr const char* GATE_LABELS[NUM_GATES] = {
    "10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"
};

// Swing percentages (0%..100%, 11 pulse-matched sweet spots, matching DRIFT)
constexpr int NUM_SWINGS = 11;
constexpr unsigned SWING_PCT[NUM_SWINGS] = {
    0u, 10u, 20u, 33u, 40u, 50u, 60u, 67u, 75u, 85u, 100u
};

enum SwingMode {
    SWING_FUNK   = 0,
    SWING_JAZZ   = 1,
    SWING_SAMBA  = 2,
    SWING_CUMBIA = 3,
    SWING_BROKEN = 4
};
constexpr int NUM_SWING_MODES = 5;
constexpr const char* SWING_MODE_LABELS[NUM_SWING_MODES] = {
    "FUNK", "JAZZ", "SAMBA", "CUMBIA", "BROKEN"
};

constexpr int MAX_HELD_NOTES = 8;
constexpr int SCALE_DEGREE_LEN = 7;
constexpr int MAX_SOUNDING_NOTES = 16;

struct HeldSlot {
    bool active;
    int key;
    unsigned from;
    unsigned char raw_note;
    unsigned char vel;
    unsigned order;
};

constexpr int MAJOR_INTERVALS[SCALE_DEGREE_LEN] = {0, 2, 4, 5, 7, 9, 11};
constexpr int MINOR_INTERVALS[SCALE_DEGREE_LEN] = {0, 2, 3, 5, 7, 8, 10};
// Root pitch classes (C=0..B=11) matching KEY_SCALE_LABELS pairs: A, A#, B, C, ..., G#
constexpr int ROOT_PC_ORDER[12] = {9, 10, 11, 0, 1, 2, 3, 4, 5, 6, 7, 8};

// 25 entries: 0 = OFF, 1..24 = A MAJ/MIN .. G# MAJ/MIN
constexpr int NUM_SCALES = 25;
constexpr const char* KEY_SCALE_LABELS[NUM_SCALES] = { "OFF", "A MAJ", "A MIN", "A# MAJ", "A# MIN", "B MAJ", "B MIN", "C MAJ", "C MIN", "C# MAJ", "C# MIN", "D MAJ", "D MIN", "D# MAJ", "D# MIN", "E MAJ", "E MIN", "F MAJ", "F MIN", "F# MAJ", "F# MIN", "G MAJ", "G MIN", "G# MAJ", "G# MIN" };

// OP-1 Field Arpeggio-inspired modes (Encoder 4; index 0 = OFF)
struct ArpModeDef {
    const char* name;
    int len;
    int semitone_offsets[6];
};

constexpr int NUM_ARP_MODES = 4;
constexpr ArpModeDef ARP_MODES[NUM_ARP_MODES] = {
    {"OFF",  1, {0, 0, 0, 0, 0, 0}},
    {"UP",   4, {0, 12, 24, 12, 0, 0}},
    {"DOWN", 4, {0, 7, 14, 19, 0, 0}},
    {"UP+1", 6, {0, 2, 4, 7, 9, 12}}
};

// Strum stagger in pulses per rolled note (index 0 = OFF)
constexpr int NUM_STRUMS = 9;
constexpr unsigned STRUM_PULSES[NUM_STRUMS] = {0u, 1u, 2u, 4u, 6u, 8u, 12u, 16u, 24u};
constexpr const char* STRUM_LABELS[NUM_STRUMS] = {
    "OFF", "1P", "2P", "4P", "6P", "8P", "12P", "16P", "24P"
};
constexpr int STRUM_VOICING_LEN = 3;
constexpr int STRUM_VOICING_OFFSETS[STRUM_VOICING_LEN] = {0, 7, 12};

// 16-bit RGB565 OP-1 Field palette (aligned with content/display/palette.svg)
constexpr unsigned COL_BLACK         = OP1F_COLOUR(0x00, 0x00, 0x00);
constexpr unsigned COL_WHITE         = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
constexpr unsigned COL_SILVER        = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
constexpr unsigned COL_SLATE         = OP1F_COLOUR(0x68, 0x73, 0x7D);
constexpr unsigned COL_DARK_SLATE    = OP1F_COLOUR(0x23, 0x2D, 0x36);
constexpr unsigned COL_BLUE          = OP1F_COLOUR(0x4A, 0x77, 0x9D);
constexpr unsigned COL_BLUE_DIM_LBL  = COL_SLATE;
constexpr unsigned COL_BLUE_DIM_VAL  = COL_SLATE;
constexpr unsigned COL_OCHRE         = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
constexpr unsigned COL_OCHRE_DIM     = OP1F_COLOUR(0x42, 0x33, 0x20);
constexpr unsigned COL_ORANGE        = OP1F_COLOUR(0xE6, 0x2E, 0x1B);
constexpr unsigned COL_ORANGE_DIM    = OP1F_COLOUR(0x5E, 0x15, 0x0D);
constexpr unsigned COL_SCALE_LBL_ON  = COL_WHITE;
constexpr unsigned COL_SCALE_LBL_OFF = COL_SLATE;
constexpr unsigned COL_INACTIVE      = COL_SLATE;
constexpr unsigned COL_SUB_OFF_VAL   = COL_SLATE;

constexpr int MAX_PENDING_SWING_TRIGS = 4;

struct PendingSwingTrig {
    bool active;
    unsigned trig_pulse;
    unsigned grid_step;
};

struct QuantizeState {
    bool running;
    bool page_requested;
    int key_scale_idx;        // 0..24 (0 = OFF, 1..24 = A..G# MAJ/MIN)
    int rate_idx;             // 0..NUM_RATE_DIVS-1 (0 = OFF)
    int gate_idx;             // 0..NUM_GATES-1 (9 = 100%)
    int swing_idx;            // 0..NUM_SWINGS-1 (0 = 50% OFF)
    int swing_mode;           // 0=Funk, 1=Jazz, 2=Samba, 3=Cumbia, 4=Broken
    bool enc3_select_swing;   // true = swing (primary), false = gate
    int arp_idx;              // 0..NUM_ARP_MODES-1 (0 = OFF)
    int strum_idx;            // 0..NUM_STRUMS-1 (0 = OFF)
    bool enc4_select_strum;   // true = strum (primary), false = arp
    int arp_step;
    int strum_note_idx;
    bool strum_active;
    unsigned strum_next_pulse;
    unsigned step_counter;
    PendingSwingTrig pending_trigs[MAX_PENDING_SWING_TRIGS];
    unsigned sounding_grid_step;
    int turn_accum[4];
    HeldSlot held_notes[MAX_HELD_NOTES];
    unsigned held_order_seq;
    unsigned step_start_pulse;
    bool has_step_start;
    bool needs_initial_tick_sync;
    bool skip_first_tick_repeat;
    unsigned char sounding_notes[MAX_SOUNDING_NOTES];
    int sounding_count;
    bool rate_off;
    int saved_rate_idx;
    bool scale_off;
    int saved_scale_idx;
    unsigned last_grid_step;
    bool has_last_grid_step;
    unsigned last_mode;
    bool stand_in_set;
    unsigned rate_flash_ticks;
    bool flash_swing_only;
    bool help_open;
    bool decouple_swing_vel;
    bool options_inited;
    bool vel_accent_dirty;
};

QuantizeState g_state = {
    false,
    false,
    0,      // Scale OFF
    5,      // 1/8 (48 pulses)
    GATE_FULL_IDX, // 100% gate
    0,      // Swing 50%
    SWING_FUNK,
    true,   // Swing primary; click E2 toggles Gate
    0,      // Arp OFF
    0,      // Strum OFF
    true,   // Strum primary; click E4 toggles Arp
    0,
    0,
    false,
    0u,
    0u,
    {
        {false, 0u, 0u},
        {false, 0u, 0u},
        {false, 0u, 0u},
        {false, 0u, 0u}
    },
    0u,
    {0, 0, 0, 0},
    {
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u},
        {false, -1, 0u, 60, 100, 0u}
    },
    0u,
    0u,
    false,
    false,
    false,
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    0,
    false,
    5,
    false,
    0,
    0u,
    false,
    0u,
    false,
    0u,
    false,
    false,
    false,
    false,
    false
};

static inline int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

int wrap_mod(int val, int mod) {
    if (mod <= 0) return 0;
    while (val < 0) {
        val += mod;
    }
    while (val >= mod) {
        val -= mod;
    }
    return val;
}

unsigned active_step_pulses_locked() {
    if (g_state.rate_off) return 0u;
    int idx = wrap_mod(g_state.rate_idx, NUM_RATE_DIVS);
    return RATE_DIVS[idx];
}


void cancel_strum_locked() {
    g_state.strum_active = false;
    g_state.strum_note_idx = 0;
}

void clear_pending_trigs_locked() {
    for (int i = 0; i < MAX_PENDING_SWING_TRIGS; ++i) {
        g_state.pending_trigs[i].active = false;
        g_state.pending_trigs[i].trig_pulse = 0u;
        g_state.pending_trigs[i].grid_step = 0u;
    }
}

static inline int note_pitch_class(int midi) {
    int pc = midi & 0x7F;
    while (pc >= 48) pc -= 48;
    while (pc >= 12) pc -= 12;
    return pc;
}

static unsigned scale_pc_mask(int key_scale_idx) {
    int ks_idx = wrap_mod(key_scale_idx, NUM_SCALES);
    if (ks_idx == 0) return 0u;
    int pair_idx = (ks_idx - 1) >> 1;
    bool is_minor = ((ks_idx - 1) & 1) != 0;
    int root_pc = ROOT_PC_ORDER[pair_idx];
    const int* intervals = is_minor ? MINOR_INTERVALS : MAJOR_INTERVALS;
    unsigned mask = 0u;
    for (int i = 0; i < SCALE_DEGREE_LEN; ++i) {
        int pc = root_pc + intervals[i];
        if (pc >= 12) pc -= 12;
        mask |= (1u << pc);
    }
    return mask;
}

unsigned char map_quantized_note(unsigned char raw_note, int key_scale_idx, int semitone_offset) {
    int midi = static_cast<int>(raw_note & 0x7Fu) + semitone_offset;
    if (midi < 0) midi = 0;
    if (midi > 127) midi = 127;

    int ks_idx = wrap_mod(key_scale_idx, NUM_SCALES);
    if (g_state.scale_off || ks_idx == 0) {
        return static_cast<unsigned char>(midi);
    }
    unsigned mask = scale_pc_mask(ks_idx);
    if (mask == 0u) {
        return static_cast<unsigned char>(midi);
    }

    int best_midi = midi;
    int best_score = 999999;

    for (int cand = midi - 6; cand <= midi + 6; ++cand) {
        if (cand < 0 || cand > 127) continue;
        int pc = note_pitch_class(cand);
        if (((mask >> pc) & 1u) != 0u) {
            int dist = cand - midi;
            if (dist < 0) dist = -dist;
            int score = dist * 2 + ((cand < midi) ? 1 : 0);
            if (score < best_score) {
                best_score = score;
                best_midi = cand;
            }
        }
    }

    if (best_midi < 0) best_midi = 0;
    if (best_midi > 127) best_midi = 127;
    return static_cast<unsigned char>(best_midi);
}

unsigned div100_u32(unsigned x) {
    // Exact for all x <= 16383: floor(x * 10486 / 2^20) == x / 100
    return (x * 10486u) >> 20;
}

unsigned gate_pulses_for_step(unsigned step_pulses, int gate_idx) {
    if (step_pulses == 0u) return 0u;
    int idx = wrap_mod(gate_idx, NUM_GATES);
    unsigned pct = GATE_PCT[idx];
    if (pct >= 100u) return step_pulses;
    unsigned scaled = div100_u32(step_pulses * pct);
    return (scaled == 0u) ? 1u : scaled;
}

int swing_offset_pulses(unsigned step_pulses, int swing_idx, int swing_mode, unsigned grid_step) {
    if (step_pulses == 0u) return 0;
    int idx = wrap_mod(swing_idx, NUM_SWINGS);
    unsigned pct = SWING_PCT[idx];
    if (pct == 0u) return 0;
    int mode = wrap_mod(swing_mode, NUM_SWING_MODES);
    if (mode == SWING_JAZZ) {
        if (step_pulses == 48u) {
            if ((grid_step & 1u) == 0u) return 0;
        } else if (step_pulses == 24u) {
            if ((grid_step & 3u) != 2u) return 0;
        } else if (step_pulses == 12u) {
            if ((grid_step & 7u) != 4u) return 0;
        } else {
            return 0;
        }
        return static_cast<int>(div100_u32((48u * pct + 100u) >> 1));
    }
    if (mode == SWING_SAMBA || mode == SWING_CUMBIA || mode == SWING_BROKEN) {
        static const int GROOVE_PCT[3][4] = {
            {0, 33, -8, -25},
            {0, -8,  8,  14},
            {0, 60, 40,  20}
        };
        int s_pct = GROOVE_PCT[mode - SWING_SAMBA][grid_step & 3u];
        if (s_pct == 0) return 0;
        unsigned depth_pct = pct;
        unsigned mag_pct = static_cast<unsigned>(s_pct < 0 ? -s_pct : s_pct);
        unsigned scaled_pct = div100_u32(mag_pct * depth_pct);
        int pulses = static_cast<int>(div100_u32(step_pulses * scaled_pct));
        if (pulses >= static_cast<int>(step_pulses)) pulses = static_cast<int>(step_pulses) - 1;
        return (s_pct < 0) ? -pulses : pulses;
    }
    if ((grid_step & 1u) == 0u) return 0;
    return static_cast<int>(div100_u32((step_pulses * pct + 100u) >> 1));
}

unsigned char apply_swing_vel(unsigned char base_vel, int swing_idx, int swing_mode, unsigned grid_step) {
    int mode = wrap_mod(swing_mode, NUM_SWING_MODES);
    unsigned pct = SWING_PCT[wrap_mod(swing_idx, NUM_SWINGS)];
    if (!g_state.decouple_swing_vel && pct == 0u) return base_vel;
    static const int GROOVE_VEL_PCT[NUM_SWING_MODES][4] = {
        {118, 72, 105,  82},
        {112, 76, 122,  80},
        {127, 75,  40, 112},
        {127, 45, 115,  65},
        {118, 65, 108,  78}
    };
    int step_slot = static_cast<int>(grid_step & 3u);
    if (mode == SWING_JAZZ && active_step_pulses_locked() == 48u) {
        step_slot = ((grid_step & 1u) != 0u) ? 2 : 0;
    }
    int depth_pct = g_state.decouple_swing_vel ? 100 : static_cast<int>(pct);
    int delta = GROOVE_VEL_PCT[mode][step_slot] - 100;
    int mag = (delta < 0) ? -delta : delta;
    int adj = static_cast<int>(div100_u32(static_cast<unsigned>(mag * depth_pct)));
    int scale_pct = 100 + ((delta < 0) ? -adj : adj);
    int v = static_cast<int>(div100_u32(static_cast<unsigned>(base_vel) * static_cast<unsigned>(scale_pct)));
    if (v < 1) v = 1;
    if (v > 127) v = 127;
    return static_cast<unsigned char>(v);
}

struct NoteAction {
    unsigned char stop_notes[MAX_SOUNDING_NOTES];
    int stop_count;
    unsigned char on_notes[MAX_SOUNDING_NOTES];
    unsigned char on_vels[MAX_SOUNDING_NOTES];
    int on_count;
};

NoteAction make_empty_action() {
    NoteAction act;
    act.stop_count = 0;
    act.on_count = 0;
    for (int i = 0; i < MAX_SOUNDING_NOTES; ++i) {
        act.stop_notes[i] = 0;
        act.on_notes[i] = 0;
        act.on_vels[i] = 0;
    }
    return act;
}

unsigned sanitize_vel(unsigned v) {
    unsigned clamped = v & 0x7Fu;
    if (clamped == 0u) clamped = 100u;
    if (clamped > 127u) clamped = 127u;
    return clamped;
}

unsigned sanitize_note(int n) {
    if (n < 0) return 0u;
    if (n > 127) return 127u;
    return static_cast<unsigned>(n);
}

int any_held_locked() {
    int count = 0;
    for (int i = 0; i < MAX_HELD_NOTES; ++i) {
        if (g_state.held_notes[i].active) {
            ++count;
        }
    }
    return count;
}

bool any_sounding_locked() {
    return g_state.sounding_count > 0;
}

void queue_stop_note(NoteAction& act, unsigned char note) {
    unsigned char safe = static_cast<unsigned char>(sanitize_note(static_cast<int>(note)));
    for (int i = 0; i < act.stop_count; ++i) {
        if (act.stop_notes[i] == safe) return;
    }
    if (act.stop_count < MAX_SOUNDING_NOTES) {
        act.stop_notes[act.stop_count++] = safe;
    }
}

void queue_on_note(NoteAction& act, unsigned char note, unsigned char vel) {
    unsigned char safe_n = static_cast<unsigned char>(sanitize_note(static_cast<int>(note)));
    unsigned char safe_v = static_cast<unsigned char>(sanitize_vel(static_cast<unsigned>(vel)));
    for (int i = 0; i < act.on_count; ++i) {
        if (act.on_notes[i] == safe_n) {
            if (safe_v > act.on_vels[i]) act.on_vels[i] = safe_v;
            return;
        }
    }
    if (act.on_count < MAX_SOUNDING_NOTES) {
        act.on_notes[act.on_count] = safe_n;
        act.on_vels[act.on_count] = safe_v;
        ++act.on_count;
    }
}

void execute_note_action(const NoteAction& act) {
    for (int i = 0; i < act.stop_count; ++i) {
        (void)op1f_note_off(&op1f_card_quantizer, static_cast<unsigned>(act.stop_notes[i]), 0u);
    }
    for (int i = 0; i < act.on_count; ++i) {
        (void)op1f_note_on(
            &op1f_card_quantizer,
            static_cast<unsigned>(act.on_notes[i]),
            static_cast<unsigned>(act.on_vels[i]),
            0u
        );
    }
}

void stage_stop_locked(NoteAction& act) {
    for (int i = 0; i < g_state.sounding_count; ++i) {
        queue_stop_note(act, g_state.sounding_notes[i]);
        g_state.sounding_notes[i] = 0;
    }
    g_state.sounding_count = 0;
}

void sort_notes_asc_locked(
    const unsigned char* raw_in,
    const unsigned char* vel_in,
    int count,
    unsigned char* out_notes,
    unsigned char* out_vels
) {
    int n = count;
    if (n > MAX_SOUNDING_NOTES) n = MAX_SOUNDING_NOTES;
    for (int i = 0; i < n; ++i) {
        unsigned char q = map_quantized_note(raw_in[i], g_state.key_scale_idx, 0);
        out_notes[i] = static_cast<unsigned char>(sanitize_note(static_cast<int>(q)));
        out_vels[i] = static_cast<unsigned char>(sanitize_vel(static_cast<unsigned>(vel_in[i])));
    }
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (out_notes[j] < out_notes[i]) {
                unsigned char tmp_n = out_notes[i];
                out_notes[i] = out_notes[j];
                out_notes[j] = tmp_n;
                unsigned char tmp_v = out_vels[i];
                out_vels[i] = out_vels[j];
                out_vels[j] = tmp_v;
            }
        }
    }
}

void stage_strum_pulse_locked(
    NoteAction& act,
    const unsigned char* held_raw,
    const unsigned char* held_v,
    int h_count,
    int slot,
    unsigned pulse_now,
    bool record_start
) {
    if (h_count <= 0) {
        stage_stop_locked(act);
        cancel_strum_locked();
        return;
    }
    unsigned char sorted_n[MAX_SOUNDING_NOTES];
    unsigned char sorted_v[MAX_SOUNDING_NOTES];
    sort_notes_asc_locked(held_raw, held_v, h_count, sorted_n, sorted_v);
    int n_sorted = (h_count > MAX_SOUNDING_NOTES) ? MAX_SOUNDING_NOTES : h_count;
    if (slot < 0) slot = 0;
    if (slot >= n_sorted) {
        cancel_strum_locked();
        return;
    }

    if (record_start) {
        g_state.step_start_pulse = pulse_now;
        g_state.has_step_start = true;
    }

    if (slot == 0) {
        for (int i = 0; i < g_state.sounding_count; ++i) {
            unsigned char cur = g_state.sounding_notes[i];
            if (cur != sorted_n[0]) {
                queue_stop_note(act, cur);
            }
        }
        bool already_first = false;
        for (int i = 0; i < g_state.sounding_count; ++i) {
            if (g_state.sounding_notes[i] == sorted_n[0]) {
                queue_stop_note(act, sorted_n[0]);
                already_first = false;
                break;
            }
        }
        (void)already_first;
        queue_on_note(act, sorted_n[0], sorted_v[0]);
        g_state.sounding_notes[0] = sorted_n[0];
        g_state.sounding_count = 1;
    } else {
        unsigned char target = sorted_n[slot];
        unsigned char tvel = sorted_v[slot];
        bool already = false;
        for (int i = 0; i < g_state.sounding_count; ++i) {
            if (g_state.sounding_notes[i] == target) {
                already = true;
                break;
            }
        }
        if (!already) {
            queue_on_note(act, target, tvel);
            if (g_state.sounding_count < MAX_SOUNDING_NOTES) {
                g_state.sounding_notes[g_state.sounding_count++] = target;
            }
        }
    }
}

void stage_emit_target_locked(
    NoteAction& act,
    const unsigned char* target_notes,
    const unsigned char* target_vels,
    int target_count,
    unsigned pulse_now,
    int extra_semitone_offset,
    bool record_start,
    bool force_retrigger = false
) {
    if (any_held_locked() == 0) {
        stage_stop_locked(act);
        return;
    }

    if (record_start) {
        g_state.step_start_pulse = pulse_now;
        g_state.has_step_start = true;
    }

    unsigned char desired[MAX_SOUNDING_NOTES];
    unsigned char desired_vel[MAX_SOUNDING_NOTES];
    int desired_count = 0;

    for (int i = 0; i < target_count; ++i) {
        unsigned char q_note = map_quantized_note(target_notes[i], g_state.key_scale_idx, extra_semitone_offset);
        unsigned char safe_n = static_cast<unsigned char>(sanitize_note(static_cast<int>(q_note)));
        unsigned char safe_v = static_cast<unsigned char>(sanitize_vel(static_cast<unsigned>(target_vels[i])));
        bool dup = false;
        for (int k = 0; k < desired_count; ++k) {
            if (desired[k] == safe_n) {
                if (safe_v > desired_vel[k]) desired_vel[k] = safe_v;
                dup = true;
                break;
            }
        }
        if (!dup && desired_count < MAX_SOUNDING_NOTES) {
            desired[desired_count] = safe_n;
            desired_vel[desired_count] = safe_v;
            ++desired_count;
        }
    }

    unsigned char next_sounding[MAX_SOUNDING_NOTES];
    int next_count = 0;
    for (int i = 0; i < g_state.sounding_count; ++i) {
        unsigned char cur = g_state.sounding_notes[i];
        bool keep = false;
        if (!force_retrigger) {
            for (int d = 0; d < desired_count; ++d) {
                if (desired[d] == cur) {
                    keep = true;
                    break;
                }
            }
        }
        if (keep) {
            if (next_count < MAX_SOUNDING_NOTES) {
                next_sounding[next_count++] = cur;
            }
        } else {
            queue_stop_note(act, cur);
        }
    }

    for (int d = 0; d < desired_count; ++d) {
        bool already = false;
        for (int s = 0; s < next_count; ++s) {
            if (next_sounding[s] == desired[d]) {
                already = true;
                break;
            }
        }
        if (!already) {
            queue_on_note(act, desired[d], desired_vel[d]);
            if (next_count < MAX_SOUNDING_NOTES) {
                next_sounding[next_count++] = desired[d];
            }
        }
    }

    g_state.sounding_count = next_count;
    for (int s = 0; s < next_count; ++s) {
        g_state.sounding_notes[s] = next_sounding[s];
    }
}

void stage_repeat_locked(NoteAction& act, unsigned pulse_now, bool advance_arp) {
    unsigned char held_raw[MAX_HELD_NOTES];
    unsigned char held_v[MAX_HELD_NOTES];
    int h_count = 0;
    for (int i = 0; i < MAX_HELD_NOTES; ++i) {
        if (g_state.held_notes[i].active) {
            held_raw[h_count] = g_state.held_notes[i].raw_note;
            held_v[h_count] = apply_swing_vel(
                g_state.held_notes[i].vel,
                g_state.swing_idx,
                g_state.swing_mode,
                g_state.sounding_grid_step
            );
            ++h_count;
        }
    }
    if (h_count == 0) {
        stage_stop_locked(act);
        return;
    }

    int a_idx = wrap_mod(g_state.arp_idx, NUM_ARP_MODES);
    int arp_oct_offset = 0;
    int arp_pick_idx = -1;

    if (!g_state.enc4_select_strum && a_idx > 0 && h_count > 0) {
        int step_idx = g_state.arp_step;
        if (advance_arp) {
            ++g_state.arp_step;
        }
        int total_voices = h_count;
        if (a_idx == 1) {
            arp_pick_idx = wrap_mod(step_idx, total_voices);
        } else if (a_idx == 2) {
            arp_pick_idx = (total_voices - 1) - wrap_mod(step_idx, total_voices);
        } else if (a_idx == 3) {
            arp_pick_idx = wrap_mod(step_idx, total_voices);
            arp_oct_offset = 12;
        } else {
            int span = total_voices * 2;
            int pos = wrap_mod(step_idx, span);
            if (pos < total_voices) {
                arp_pick_idx = pos;
                arp_oct_offset = 0;
            } else {
                arp_pick_idx = (total_voices - 1) - (pos - total_voices);
                arp_oct_offset = 12;
            }
        }
    }

    if (arp_pick_idx >= 0 && arp_pick_idx < h_count) {
        unsigned char single_n[1] = {held_raw[arp_pick_idx]};
        unsigned char single_v[1] = {held_v[arp_pick_idx]};
        stage_emit_target_locked(act, single_n, single_v, 1, pulse_now, arp_oct_offset, true);
        return;
    }

    if (g_state.enc4_select_strum) {
        g_state.arp_step = 0;
        int st_idx = wrap_mod(g_state.strum_idx, NUM_STRUMS);
        unsigned stagger = STRUM_PULSES[st_idx];
        if (st_idx > 0 && stagger > 0u && h_count > 1) {
            stage_strum_pulse_locked(act, held_raw, held_v, h_count, 0, pulse_now, true);
            g_state.strum_active = true;
            g_state.strum_note_idx = 1;
            g_state.strum_next_pulse = pulse_now + stagger;
            return;
        }
        cancel_strum_locked();
    }

    bool retrigger_step = (wrap_mod(g_state.gate_idx, NUM_GATES) == GATE_FULL_IDX);
    stage_emit_target_locked(act, held_raw, held_v, h_count, pulse_now, 0, true, retrigger_step);
}

void apply_encoder_steps_locked(NoteAction& act, int knob, int steps) {
    if (steps == 0) return;

    if (knob == 0) {
        g_state.rate_idx = clamp_i(g_state.rate_idx + steps, 0, NUM_RATE_DIVS - 1);
        clear_pending_trigs_locked();
        g_state.step_counter = 0u;
    } else if (knob == 1) {
        clear_pending_trigs_locked();
        if (g_state.enc3_select_swing) {
            g_state.swing_idx = clamp_i(g_state.swing_idx + steps, 0, NUM_SWINGS - 1);
            g_state.flash_swing_only = true;
            g_state.rate_flash_ticks = 45u;
        } else {
            g_state.gate_idx = clamp_i(g_state.gate_idx + steps, 0, NUM_GATES - 1);
            g_state.flash_swing_only = false;
            g_state.rate_flash_ticks = 45u;
        }
    } else if (knob == 2) {
        g_state.scale_off = false;
        g_state.key_scale_idx = wrap_mod(g_state.key_scale_idx + steps, NUM_SCALES);
        g_state.saved_scale_idx = g_state.key_scale_idx;
        if (g_state.running && any_held_locked() > 0) {
            stage_repeat_locked(act, g_state.step_start_pulse, false);
        }
    }
    else if (knob == 3) {
        if (g_state.enc4_select_strum) {
            g_state.strum_idx = clamp_i(g_state.strum_idx + steps, 0, NUM_STRUMS - 1);
            g_state.arp_idx = 0;
            g_state.arp_step = 0;
            if (g_state.strum_idx == 0) {
                cancel_strum_locked();
            }
        } else {
            g_state.arp_idx = clamp_i(g_state.arp_idx + steps, 0, NUM_ARP_MODES - 1);
            g_state.arp_step = 0;
            g_state.strum_idx = 0;
            cancel_strum_locked();
        }
        if (g_state.running && any_held_locked() > 0) {
            stage_repeat_locked(act, g_state.step_start_pulse, false);
        }
    }
}

// Exact 32-bit unsigned n / 3 (Hacker's Delight) with no division or 64-bit multiply libcalls
static inline unsigned div_by_3(unsigned n) {
    unsigned q = (n >> 2) + (n >> 4);
    q += q >> 4;
    q += q >> 8;
    q += q >> 16;
    unsigned r = n - q * 3u;
    return q + ((11u * r) >> 5);
}

static unsigned div_rate_pulses(unsigned pulses, int r_idx) {
    switch (r_idx) {
        case 1:  return div_by_3(pulses >> 6);  // 192 = 3 * 64
        case 2:  return pulses >> 7;            // 128
        case 3:  return div_by_3(pulses >> 5);  // 96 = 3 * 32
        case 4:  return pulses >> 6;            // 64
        case 5:  return div_by_3(pulses >> 4);  // 48 = 3 * 16
        case 6:  return pulses >> 5;            // 32
        case 7:  return div_by_3(pulses >> 3);  // 24 = 3 * 8
        case 8:  return pulses >> 4;            // 16
        case 9:  return div_by_3(pulses >> 2);  // 12 = 3 * 4
        case 10: return pulses >> 3;            // 8
        default: return 0u;
    }
}

static int mod_rate_steps(unsigned step_pos, int r_idx) {
    switch (r_idx) {
        case 1: return static_cast<int>(step_pos & 1u);                        // 2
        case 2: return static_cast<int>(step_pos - div_by_3(step_pos) * 3u);   // 3
        case 3: return static_cast<int>(step_pos & 3u);                        // 4
        case 4: {
            unsigned q = div_by_3(step_pos >> 1);
            return static_cast<int>(step_pos - q * 6u);                        // 6
        }
        case 5: return static_cast<int>(step_pos & 7u);                        // 8
        case 6: {
            unsigned q = div_by_3(step_pos >> 2);
            return static_cast<int>(step_pos - q * 12u);                       // 12
        }
        case 7: return static_cast<int>(step_pos & 15u);                       // 16
        case 8: {
            unsigned q = div_by_3(step_pos >> 3);
            return static_cast<int>(step_pos - q * 24u);                       // 24
        }
        case 9: return static_cast<int>(step_pos & 31u);                       // 32
        case 10: {
            unsigned q = div_by_3(step_pos >> 4);
            return static_cast<int>(step_pos - q * 48u);                       // 48
        }
        default: return static_cast<int>(step_pos & 15u);                      // 16
    }
}

// Rounded (i * total) / count for count in {2, 3, 4, 6, 8, 12, 16, 24, 32, 48}
static int div_round_step(unsigned num, int count) {
    unsigned n = num + (static_cast<unsigned>(count) >> 1);
    switch (count) {
        case 2:  return static_cast<int>(n >> 1);
        case 3:  return static_cast<int>(div_by_3(n));
        case 4:  return static_cast<int>(n >> 2);
        case 6:  return static_cast<int>(div_by_3(n >> 1));
        case 8:  return static_cast<int>(n >> 3);
        case 12: return static_cast<int>(div_by_3(n >> 2));
        case 16: return static_cast<int>(n >> 4);
        case 24: return static_cast<int>(div_by_3(n >> 3));
        case 32: return static_cast<int>(n >> 5);
        case 48: return static_cast<int>(div_by_3(n >> 4));
        default: return static_cast<int>(n >> 4);
    }
}

static int measure_op_text(const char* txt, int cell_h, int gap) {
    return op_font_34::measure(txt, cell_h, gap);
}

static void paint_op_text(void* canvas, int x, int y, const char* txt, unsigned col, int cell_w, int cell_h, int gap, int stroke_w) {
    (void)cell_w;
    op_font_34::paint_aa(canvas, x, y, txt, col, cell_h, gap, stroke_w, op1f_paint_mask);
}

struct QuantizeViewSnapshot {
    int rate_idx;
    bool rate_off;
    int key_scale_idx;
    bool scale_off;
    int gate_idx;
    int swing_idx;
    int swing_mode;
    bool enc3_select_swing;
    int arp_idx;
    int strum_idx;
    bool enc4_select_strum;
    unsigned last_grid_step;
    bool has_last_grid_step;
    bool swing_gate_flash;
    bool flash_swing_only;
    unsigned playing_pc_mask;
    bool help_open;
    bool decouple_swing_vel;
};

// RGB565 buffer for the 1-octave isometric keyboard (center bottom)
constexpr int KB_X = 146;
constexpr int KB_Y = 166;
constexpr int KB_W = 190;  // x = 146..335
constexpr int KB_H = 40;   // y = 166..205
static unsigned short s_kb_buf[KB_W * KB_H];
static bool s_kb_valid = false;
static int s_kb_key_scale_idx = -1;
static bool s_kb_scale_off = false;
static int s_kb_strum_idx = -1;
static int s_kb_arp_idx = -1;
static bool s_kb_enc4_select_strum = false;
static unsigned s_kb_playing_pc_mask = 0u;

static inline void mid_put(int sx, int sy, unsigned short col) {
    int lx = sx - KB_X;
    int ly = sy - KB_Y;
    if (lx >= 0 && lx < KB_W && ly >= 0 && ly < KB_H) {
        s_kb_buf[ly * KB_W + lx] = col;
    }
}

static void mid_hline(int x0, int x1, int y, unsigned short col) {
    if (y < KB_Y || y >= KB_Y + KB_H) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < KB_X) x0 = KB_X;
    if (x1 >= KB_X + KB_W) x1 = KB_X + KB_W - 1;
    if (x0 > x1) return;
    unsigned short* row = &s_kb_buf[(y - KB_Y) * KB_W - KB_X];
    for (int x = x0; x <= x1; ++x) {
        row[x] = col;
    }
}

static void mid_fill_rect(int x0, int y0, int w, int h, unsigned short col) {
    for (int r = 0; r <= h; ++r) {
        mid_hline(x0, x0 + w, y0 + r, col);
    }
}

static void mid_line(int x0, int y0, int x1, int y1, unsigned short col) {
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        mid_put(x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err << 1;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

static void draw_iso_box_buf(
    int x0, int y0, int w, int h,
    int dx, int dy,
    unsigned short top_fill,
    unsigned short front_fill,
    unsigned short side_fill,
    unsigned short outline,
    bool draw_left_side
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

    if (draw_left_side) {
        int px = tx0, py = ty0, err = adx - ady;
        for (;;) {
            for (int r = 0; r <= h; ++r) {
                mid_put(px, py + r, side_fill);
            }
            if (px == x0 && py == y0) break;
            int e2 = err << 1;
            if (e2 > -ady) { err -= ady; px += sx; }
            if (e2 < adx)  { err += adx; py += sy; }
        }
    }

    {
        int px = tx0, py = ty0, err = adx - ady;
        for (;;) {
            mid_hline(px, px + w, py, top_fill);
            if (px == x0 && py == y0) break;
            int e2 = err << 1;
            if (e2 > -ady) { err -= ady; px += sx; }
            if (e2 < adx)  { err += adx; py += sy; }
        }
    }

    mid_fill_rect(x0, y0, w, h, front_fill);

    if (draw_left_side) {
        mid_line(tx0, ty0, x0, y0, outline);
        mid_line(x0, y0, x0, y1, outline);
        mid_line(x0, y1, bx0, by0, outline);
        mid_line(bx0, by0, tx0, ty0, outline);
    }
    mid_line(tx0, ty0, tx1, ty1, outline);
    mid_line(tx1, ty1, x1, y0, outline);
    mid_line(x1, y0, x0, y0, outline);
    mid_line(x0, y0, tx0, ty0, outline);
    mid_line(x0, y0, x1, y0, outline);
    mid_line(x1, y0, x1, y1, outline);
    mid_line(x1, y1, x0, y1, outline);
    mid_line(x0, y1, x0, y0, outline);
}

static void render_dimetric_ribbon_direct(void* canvas, const QuantizeViewSnapshot& snap) {
    static const int RATE_STEPS[NUM_RATE_DIVS] = { 16, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48 };
    int r_idx = snap.rate_idx;
    bool repeat_on = (!snap.rate_off) && (r_idx > 0);
    int count = RATE_STEPS[r_idx];
    int active_step = -1;
    if (repeat_on) {
        active_step = snap.has_last_grid_step ? mod_rate_steps(snap.last_grid_step, r_idx) : 0;
    }

    // Single-row DRIFT-style 16th-note grid aligned to text edges (x = 20..460), centered vertically
    constexpr int ribbon_start_x = 20;
    constexpr int ribbon_total_w = 440;
    constexpr int row_y = 111;
    constexpr int grid_y0 = 89;
    constexpr int grid_y1 = 133;
    constexpr int half_h = 7;

    const unsigned col_grid_dark  = OP1F_COLOUR(0x13, 0x19, 0x1F);
    const unsigned col_dark_slate = OP1F_COLOUR(0x23, 0x2D, 0x36);
    const unsigned col_blue       = OP1F_COLOUR(0x4A, 0x77, 0x9D);
    const unsigned col_ochre      = OP1F_COLOUR(0x9E, 0x7B, 0x4F);
    const unsigned col_white      = OP1F_COLOUR(0xD2, 0xD4, 0xC8);

    op1f_paint_line(canvas, ribbon_start_x, row_y, ribbon_start_x + ribbon_total_w, row_y, 1, col_dark_slate);
    for (int s = 0; s <= 16; ++s) {
        int gx = ribbon_start_x + div_round_step(static_cast<unsigned>(s * ribbon_total_w), 16);
        unsigned gcol = ((s & 3) == 0) ? col_dark_slate : col_grid_dark;
        op1f_paint_line(canvas, gx, grid_y0, gx, grid_y1, 1, gcol);
    }

    int g_idx = wrap_mod(snap.gate_idx, NUM_GATES);
    unsigned gate_pct = GATE_PCT[g_idx];
    unsigned swing_pct = SWING_PCT[wrap_mod(snap.swing_idx, NUM_SWINGS)];
    int swing_mode = wrap_mod(snap.swing_mode, NUM_SWING_MODES);
    unsigned step_pulses = RATE_DIVS[r_idx];

    int draw_xs[49];
    int step_ws[48];
    bool swung_step[48];
    for (int i = 0; i < count; ++i) {
        int x_start = ribbon_start_x + div_round_step(static_cast<unsigned>(i * ribbon_total_w), count);
        int x_end   = ribbon_start_x + div_round_step(static_cast<unsigned>((i + 1) * ribbon_total_w), count);
        int step_w  = x_end - x_start;
        if (step_w < 2) step_w = 2;
        step_ws[i] = step_w;

        bool affected = false;
        int nudge_px = 0;
        if (swing_mode == SWING_JAZZ) {
            if (step_pulses == 48u && (i & 1) != 0) {
                affected = true;
                if (repeat_on && swing_pct > 0u) nudge_px = static_cast<int>(div100_u32((static_cast<unsigned>(step_w) * swing_pct + 100u) >> 1));
            } else if (step_pulses == 24u && (i & 3) == 2) {
                affected = true;
                if (repeat_on && swing_pct > 0u) nudge_px = static_cast<int>(div100_u32((static_cast<unsigned>(step_w * 2) * swing_pct + 100u) >> 1));
            } else if (step_pulses == 12u && (i & 7) == 4) {
                affected = true;
                if (repeat_on && swing_pct > 0u) nudge_px = static_cast<int>(div100_u32((static_cast<unsigned>(step_w * 4) * swing_pct + 100u) >> 1));
            }
        } else if (swing_mode == SWING_SAMBA || swing_mode == SWING_CUMBIA || swing_mode == SWING_BROKEN) {
            static const int GROOVE_PCT[3][4] = {
                {0, 33, -8, -25},
                {0, -8,  8,  14},
                {0, 60, 40,  20}
            };
            int s_pct = GROOVE_PCT[swing_mode - SWING_SAMBA][i & 3];
            affected = (s_pct != 0);
            if (repeat_on && swing_pct > 0u && s_pct != 0) {
                unsigned depth_pct = swing_pct;
                unsigned mag_pct = static_cast<unsigned>(s_pct < 0 ? -s_pct : s_pct);
                unsigned scaled_pct = div100_u32(mag_pct * depth_pct);
                int px = static_cast<int>(div100_u32(static_cast<unsigned>(step_w) * scaled_pct));
                nudge_px = (s_pct < 0) ? -px : px;
            }
        } else if ((i & 1) != 0) {
            affected = true;
            if (repeat_on && swing_pct > 0u) nudge_px = static_cast<int>(div100_u32((static_cast<unsigned>(step_w) * swing_pct + 100u) >> 1));
        }
        swung_step[i] = affected;
        draw_xs[i] = x_start + nudge_px;
    }
    draw_xs[count] = ribbon_start_x + ribbon_total_w;

    for (int i = 0; i < count; ++i) {
        int max_w = step_ws[i] - 1;
        int gap_w = (draw_xs[i + 1] - draw_xs[i]) - 1;
        if (gap_w < max_w) max_w = gap_w;
        if (max_w < 1) max_w = 1;

        int note_w = max_w;
        if (!repeat_on) {
            note_w = static_cast<int>(div100_u32(static_cast<unsigned>(step_ws[i]) * 10u));
            if (note_w < 1) note_w = 1;
            if (note_w > max_w) note_w = max_w;
        } else if (g_idx < GATE_FULL_IDX) {
            note_w = static_cast<int>(div100_u32(static_cast<unsigned>(step_ws[i]) * gate_pct));
            if (note_w < 1) note_w = 1;
            if (note_w > max_w) note_w = max_w;
        }

        unsigned dot_col = col_dark_slate;
        if (repeat_on) {
            if (i == active_step) dot_col = col_white;
            else if (snap.swing_gate_flash && (!snap.flash_swing_only || swung_step[i])) dot_col = col_ochre;
            else dot_col = col_blue;
        }
        if (note_w < 1) note_w = 1;
        op1f_paint_box(canvas, draw_xs[i], row_y - half_h, note_w, half_h * 2 + 1, dot_col);
    }
}

static void render_iso_keyboard_buf(const QuantizeViewSnapshot& snap) {
    // OP-1 Field keybed starts on F: F, G, A, B, C, D, E (white) and F#, G#, A#, C#, D# (black)
    static const int WHITE_NOTES[7] = { 5, 7, 9, 11, 0, 2, 4 };
    static const int BLACK_NOTES[5] = { 6, 8, 10, 1, 3 };
    static const int BLACK_AFTER[5] = { 0, 1, 2, 4, 5 };

    bool scale_on = (!snap.scale_off) && (snap.key_scale_idx > 0);
    unsigned mask = scale_on ? scale_pc_mask(snap.key_scale_idx) : 0u;

    const unsigned short off_top = OP1F_COLOUR(0x0E, 0x12, 0x16);
    const unsigned short off_fr  = OP1F_COLOUR(0x09, 0x0C, 0x0F);
    const unsigned short off_sd  = OP1F_COLOUR(0x06, 0x08, 0x0A);
    const unsigned short off_out = OP1F_COLOUR(0x3A, 0x44, 0x4E);
    const unsigned short blk_out = OP1F_COLOUR(0x00, 0x00, 0x00);

    bool arp_on = (!snap.enc4_select_strum) && (snap.arp_idx > 0);
    bool strum_on = snap.enc4_select_strum && (snap.strum_idx > 0);
    int gap_px = 0;
    if (strum_on) {
        gap_px = snap.strum_idx + (snap.strum_idx >> 1);
        if (gap_px > 12) gap_px = 12;
    }

    // 7 white keys centered at bottom, matching E3/E4 height (y = 168..204, 36px)
    constexpr int w_dx = -8;
    constexpr int w_dy = -14;
    constexpr int white_front_y = 190;
    constexpr int white_w = 15;
    constexpr int white_h = 14;
    int total_kw = 7 * white_w + 6 * gap_px;
    int white_front_x = 244 - (total_kw >> 1);

    const unsigned short w_aud_top = arp_on ? OP1F_COLOUR(0xE6, 0x2E, 0x1B) : OP1F_COLOUR(0xFF, 0xFF, 0xFF);
    const unsigned short w_aud_fr  = arp_on ? OP1F_COLOUR(0x9E, 0x1E, 0x10) : OP1F_COLOUR(0xB8, 0xBA, 0xB0);
    const unsigned short w_aud_sd  = arp_on ? OP1F_COLOUR(0x5E, 0x12, 0x0A) : OP1F_COLOUR(0x68, 0x73, 0x7D);
    const unsigned short w_scl_top = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
    const unsigned short w_scl_fr  = OP1F_COLOUR(0x8A, 0x8E, 0x90);
    const unsigned short w_scl_sd  = OP1F_COLOUR(0x4A, 0x52, 0x5A);
    const unsigned short w_scl_out = OP1F_COLOUR(0x11, 0x14, 0x18);

    // Draw right-to-left so blocks on the left mask blocks on the right
    for (int w = 6; w >= 0; --w) {
        int note = WHITE_NOTES[w];
        int kx = white_front_x + w * (white_w + gap_px);
        bool is_aud = ((snap.playing_pc_mask >> note) & 1u) != 0u;
        bool in_scl = scale_on && (((mask >> note) & 1u) != 0u);

        unsigned short top_f = off_top, fr_f = off_fr, sd_f = off_sd, out_c = off_out;
        if (is_aud) {
            top_f = w_aud_top; fr_f = w_aud_fr; sd_f = w_aud_sd; out_c = blk_out;
        } else if (in_scl) {
            top_f = w_scl_top; fr_f = w_scl_fr; sd_f = w_scl_sd; out_c = w_scl_out;
        }

        draw_iso_box_buf(
            kx, white_front_y, white_w, white_h,
            w_dx, w_dy, top_f, fr_f, sd_f, out_c, true
        );
    }

    // 5 raised black keys aligned with the back of the white keys (top at y=168, front at y=176)
    constexpr int b_dx = -5;
    constexpr int b_dy = -8;
    constexpr int black_w = 9;
    constexpr int black_h = 8;
    constexpr int black_front_y = white_front_y + w_dy;

    const unsigned short b_aud_top = arp_on ? OP1F_COLOUR(0xE6, 0x2E, 0x1B) : OP1F_COLOUR(0xFF, 0xFF, 0xFF);
    const unsigned short b_aud_fr  = arp_on ? OP1F_COLOUR(0x9E, 0x1E, 0x10) : OP1F_COLOUR(0xA6, 0xA8, 0xA2);
    const unsigned short b_aud_sd  = arp_on ? OP1F_COLOUR(0x5E, 0x12, 0x0A) : OP1F_COLOUR(0x52, 0x58, 0x5E);
    const unsigned short b_scl_top = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
    const unsigned short b_scl_fr  = OP1F_COLOUR(0x68, 0x73, 0x7D);
    const unsigned short b_scl_sd  = OP1F_COLOUR(0x36, 0x3E, 0x46);

    for (int b = 4; b >= 0; --b) {
        int note = BLACK_NOTES[b];
        int a = BLACK_AFTER[b];
        int bx = white_front_x + a * (white_w + gap_px) + white_w + (gap_px >> 1) + w_dx - (black_w >> 1);
        bool is_aud = ((snap.playing_pc_mask >> note) & 1u) != 0u;
        bool in_scl = scale_on && (((mask >> note) & 1u) != 0u);

        unsigned short top_f = off_top, fr_f = off_fr, sd_f = off_sd, out_c = off_out;
        if (is_aud) {
            top_f = b_aud_top; fr_f = b_aud_fr; sd_f = b_aud_sd; out_c = blk_out;
        } else if (in_scl) {
            top_f = b_scl_top; fr_f = b_scl_fr; sd_f = b_scl_sd; out_c = blk_out;
        }

        draw_iso_box_buf(
            bx, black_front_y, black_w, black_h,
            b_dx, b_dy, top_f, fr_f, sd_f, out_c, true
        );
    }
}

void render_native_page_locked(const Op1fFrame* now, const QuantizeViewSnapshot& snap) {
    if (!now || !now->canvas) return;
    void* canvas = now->canvas;
    constexpr int w = 480;
    constexpr int h = 224;
    constexpr int left_x = 20;
    constexpr int right_edge = w - 20;

    op1f_paint_box(canvas, 0, 0, w, h, COL_BLACK);

    // Very top (16px top padding, 18px label->value delta matching E3/E4): E1 (REPEAT) top-left, E2 (SWING / GATE) top-right
    constexpr int top_lbl_y = 16;
    constexpr int top_val_y = 34;
    bool repeat_on = (!snap.rate_off) && (snap.rate_idx > 0);
    const char* rate_val = repeat_on ? RATE_LABELS[snap.rate_idx] : "OFF";
    unsigned repeat_col = repeat_on ? COL_BLUE : COL_SLATE;
    paint_op_text(canvas, left_x, top_lbl_y, "REPEAT", repeat_col, 8, 12, 3, 1);
    paint_op_text(canvas, left_x, top_val_y, rate_val, repeat_col, 12, 18, 3, 1);

    unsigned swing_col = snap.enc3_select_swing ? COL_OCHRE : COL_OCHRE_DIM;
    unsigned gate_col  = !snap.enc3_select_swing ? COL_OCHRE : COL_OCHRE_DIM;
    const char* swing_mode_txt = SWING_MODE_LABELS[wrap_mod(snap.swing_mode, NUM_SWING_MODES)];
    unsigned swing_pct_val = SWING_PCT[wrap_mod(snap.swing_idx, NUM_SWINGS)];
    char swing_txt[8];
    {
        int si = 0;
        unsigned rem = swing_pct_val;
        if (rem >= 100u) {
            swing_txt[si++] = '1';
            swing_txt[si++] = '0';
            swing_txt[si++] = '0';
        } else if (rem >= 10u) {
            unsigned tens = 0u;
            while (rem >= 10u) { rem -= 10u; ++tens; }
            swing_txt[si++] = (char)('0' + tens);
            swing_txt[si++] = (char)('0' + rem);
        } else {
            swing_txt[si++] = (char)('0' + rem);
        }
        swing_txt[si++] = '%';
        swing_txt[si] = 0;
    }
    const char* gate_txt  = GATE_LABELS[snap.gate_idx];

    int gate_lw = measure_op_text("GATE", 12, 3);
    int gate_vw = measure_op_text(gate_txt, 18, 3);
    int gate_bw = (gate_lw > gate_vw) ? gate_lw : gate_vw;

    int swing_lw = measure_op_text("SWING", 12, 3);
    int swing_vw = measure_op_text(swing_txt, 18, 3);
    int swing_bw = (swing_lw > swing_vw) ? swing_lw : swing_vw;
    int mode_tw = measure_op_text(swing_mode_txt, 12, 3);
    int mode_box_w = mode_tw + 12;
    int mode_box_h = 36;

    int gate_right = right_edge;
    int swing_right = gate_right - gate_bw - 18;
    int mode_box_x = swing_right - swing_bw - 10 - mode_box_w;

    op1f_paint_line(canvas, mode_box_x, top_lbl_y, mode_box_x + mode_box_w - 1, top_lbl_y, 1, swing_col);
    op1f_paint_line(canvas, mode_box_x, top_lbl_y + mode_box_h - 1, mode_box_x + mode_box_w - 1, top_lbl_y + mode_box_h - 1, 1, swing_col);
    op1f_paint_line(canvas, mode_box_x, top_lbl_y, mode_box_x, top_lbl_y + mode_box_h - 1, 1, swing_col);
    op1f_paint_line(canvas, mode_box_x + mode_box_w - 1, top_lbl_y, mode_box_x + mode_box_w - 1, top_lbl_y + mode_box_h - 1, 1, swing_col);
    paint_op_text(canvas, mode_box_x + 6, top_lbl_y + 12, swing_mode_txt, swing_col, 8, 12, 3, 1);

    paint_op_text(canvas, swing_right - swing_lw, top_lbl_y, "SWING", swing_col, 8, 12, 3, 1);
    paint_op_text(canvas, swing_right - swing_vw, top_val_y, swing_txt, swing_col, 12, 18, 3, 1);

    paint_op_text(canvas, gate_right - gate_lw, top_lbl_y, "GATE", gate_col, 8, 12, 3, 1);
    paint_op_text(canvas, gate_right - gate_vw, top_val_y, gate_txt, gate_col, 12, 18, 3, 1);

    // Full-width Repeat ribbon + center-bottom F-starting keyboard
    render_dimetric_ribbon_direct(canvas, snap);

    bool kb_dirty = !s_kb_valid ||
        s_kb_key_scale_idx != snap.key_scale_idx ||
        s_kb_scale_off != snap.scale_off ||
        s_kb_strum_idx != snap.strum_idx ||
        s_kb_arp_idx != snap.arp_idx ||
        s_kb_enc4_select_strum != snap.enc4_select_strum ||
        s_kb_playing_pc_mask != snap.playing_pc_mask;
    if (kb_dirty) {
        constexpr int buf_len = KB_W * KB_H;
        for (int i = 0; i < buf_len; ++i) {
            s_kb_buf[i] = static_cast<unsigned short>(COL_BLACK);
        }
        render_iso_keyboard_buf(snap);
        s_kb_key_scale_idx = snap.key_scale_idx;
        s_kb_scale_off = snap.scale_off;
        s_kb_strum_idx = snap.strum_idx;
        s_kb_arp_idx = snap.arp_idx;
        s_kb_enc4_select_strum = snap.enc4_select_strum;
        s_kb_playing_pc_mask = snap.playing_pc_mask;
        s_kb_valid = true;
    }
    op1f_paint_block(canvas, KB_X, KB_Y, KB_W, KB_H, s_kb_buf, KB_W, -1);

    // Either side of keyboard graphic (20px bottom padding -> bottom y = 204): E3 (SCALE) left, E4 (STRUM / ARP) right
    constexpr int side_lbl_y = 168;
    constexpr int side_val_y = 186;

    bool scale_on = (!snap.scale_off) && (snap.key_scale_idx > 0);
    const char* scale_val = scale_on ? KEY_SCALE_LABELS[snap.key_scale_idx] : "OFF";
    unsigned scale_col = scale_on ? COL_SILVER : COL_SLATE;
    paint_op_text(canvas, left_x, side_lbl_y, "SCALE", scale_col, 8, 12, 3, 1);
    paint_op_text(canvas, left_x, side_val_y, scale_val, scale_col, 12, 18, 3, 1);

    unsigned strum_col = snap.enc4_select_strum ? COL_ORANGE : COL_ORANGE_DIM;
    unsigned arp_col   = !snap.enc4_select_strum ? COL_ORANGE : COL_ORANGE_DIM;
    const char* strum_txt = STRUM_LABELS[snap.strum_idx];
    const char* arp_txt   = ARP_MODES[snap.arp_idx].name;

    int arp_lw = measure_op_text("ARP", 12, 3);
    int arp_vw = measure_op_text(arp_txt, 18, 3);
    int arp_block_w = (arp_lw > arp_vw) ? arp_lw : arp_vw;

    int strum_lw = measure_op_text("STRUM", 12, 3);
    int strum_vw = measure_op_text(strum_txt, 18, 3);
    int strum_block_w = (strum_lw > strum_vw) ? strum_lw : strum_vw;

    int arp_right = right_edge;
    int strum_right = arp_right - arp_block_w - 18;
    paint_op_text(canvas, strum_right - strum_lw, side_lbl_y, "STRUM", strum_col, 8, 12, 3, 1);
    paint_op_text(canvas, strum_right - strum_vw, side_val_y, strum_txt, strum_col, 12, 18, 3, 1);
    paint_op_text(canvas, arp_right - arp_lw, side_lbl_y, "ARP", arp_col, 8, 12, 3, 1);
    paint_op_text(canvas, arp_right - arp_vw, side_val_y, arp_txt, arp_col, 12, 18, 3, 1);

    if (snap.help_open) {
        static const op_help_overlay::HelpRow HELP_ROWS[6] = {
            { "E1",       COL_BLUE,   "REPEAT RATE / CLICK OFF" },
            { "E2",       COL_OCHRE,  "SWING / CLICK GATE" },
            { "SHIFT+E2", COL_OCHRE,  "CYCLE 5 SWING STYLES" },
            { "E3",       COL_SILVER, "SCALE / CLICK OFF" },
            { "E4",       COL_ORANGE, "STRUM / CLICK ARP" },
            { "KEYS",     COL_WHITE,  "PLAY CHORD OR NOTE" }
        };
        op_help_overlay::render(
            canvas, "QUANTIZER CONTROLS", HELP_ROWS, 6,
            op1f_paint_box, op1f_paint_line, op1f_paint_mask
        );

        op1f_paint_line(canvas, 20, 186, 460, 186, 1, COL_DARK_SLATE);
        paint_op_text(canvas, 22, 195, "E3 CLICK", COL_OCHRE, 8, 10, 2, 1);
        paint_op_text(canvas, 126, 195, "VEL ACCENTS", COL_SILVER, 8, 10, 2, 1);

        bool dec = snap.decouple_swing_vel;
        int p1_w = measure_op_text("COUPLED", 10, 2) + 12;
        int p2_w = measure_op_text("DECOUPLED", 10, 2) + 12;
        int p2_x = 458 - p2_w;
        int p1_x = p2_x - 8 - p1_w;
        if (!dec) {
            op1f_paint_box(canvas, p1_x, 192, p1_w, 16, COL_OCHRE);
            paint_op_text(canvas, p1_x + 6, 195, "COUPLED", COL_BLACK, 8, 10, 2, 1);
            op1f_paint_line(canvas, p2_x, 192, p2_x + p2_w - 1, 192, 1, COL_DARK_SLATE);
            op1f_paint_line(canvas, p2_x, 207, p2_x + p2_w - 1, 207, 1, COL_DARK_SLATE);
            op1f_paint_line(canvas, p2_x, 192, p2_x, 207, 1, COL_DARK_SLATE);
            op1f_paint_line(canvas, p2_x + p2_w - 1, 192, p2_x + p2_w - 1, 207, 1, COL_DARK_SLATE);
            paint_op_text(canvas, p2_x + 6, 195, "DECOUPLED", COL_SLATE, 8, 10, 2, 1);
        } else {
            op1f_paint_line(canvas, p1_x, 192, p1_x + p1_w - 1, 192, 1, COL_DARK_SLATE);
            op1f_paint_line(canvas, p1_x, 207, p1_x + p1_w - 1, 207, 1, COL_DARK_SLATE);
            op1f_paint_line(canvas, p1_x, 192, p1_x, 207, 1, COL_DARK_SLATE);
            op1f_paint_line(canvas, p1_x + p1_w - 1, 192, p1_x + p1_w - 1, 207, 1, COL_DARK_SLATE);
            paint_op_text(canvas, p1_x + 6, 195, "COUPLED", COL_SLATE, 8, 10, 2, 1);
            op1f_paint_box(canvas, p2_x, 192, p2_w, 16, COL_OCHRE);
            paint_op_text(canvas, p2_x + 6, 195, "DECOUPLED", COL_BLACK, 8, 10, 2, 1);
        }
    }
}
}  // namespace

extern "C" void quantizer_run(unsigned host, unsigned how) {
    (void)host;
    NoteAction act = make_empty_action();

    unsigned mask = op1f_mask();
    if (how == OP1F_RUN_STOP) {
        stage_stop_locked(act);
        cancel_strum_locked();
        for (int i = 0; i < MAX_HELD_NOTES; ++i) {
            g_state.held_notes[i].active = false;
            g_state.held_notes[i].key = -1;
            g_state.held_notes[i].from = 0u;
            g_state.held_notes[i].order = 0u;
        }
        g_state.held_order_seq = 0u;
        g_state.has_step_start = false;
        g_state.needs_initial_tick_sync = false;
        g_state.skip_first_tick_repeat = false;
        clear_pending_trigs_locked();
        g_state.step_counter = 0u;
        g_state.arp_step = 0;
        g_state.running = false;
        g_state.page_requested = false;
        g_state.stand_in_set = false;
        g_state.help_open = false;
    } else if (how == OP1F_RUN_ON) {
        g_state.running = true;
        g_state.page_requested = false;
        g_state.stand_in_set = false;
    }
    op1f_unmask(mask);

    execute_note_action(act);
}

extern "C" int quantizer_key(const Op1fKey* event) {
    if (!event || event->bytes < 32) return 0;

    bool from_valid_source = (event->from == OP1F_FROM_KEYS || event->from == OP1F_FROM_MIDI);
    if (!from_valid_source) return 0;

    NoteAction act = make_empty_action();
    int taken = 0;

    unsigned mask = op1f_mask();
    if (event->what == OP1F_DOWN && event->velocity > 0) {
        int slot = -1;
        for (int i = 0; i < MAX_HELD_NOTES; ++i) {
            if (g_state.held_notes[i].active &&
                g_state.held_notes[i].key == event->key &&
                g_state.held_notes[i].from == event->from) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            for (int i = 0; i < MAX_HELD_NOTES; ++i) {
                if (!g_state.held_notes[i].active) {
                    slot = i;
                    break;
                }
            }
        }
        if (slot < 0) {
            int oldest = 0;
            unsigned oldest_ord = g_state.held_notes[0].order;
            for (int i = 1; i < MAX_HELD_NOTES; ++i) {
                if (g_state.held_notes[i].order < oldest_ord) {
                    oldest_ord = g_state.held_notes[i].order;
                    oldest = i;
                }
            }
            slot = oldest;
        }

        bool was_empty = (any_held_locked() == 0);
        g_state.held_notes[slot].active = true;
        g_state.held_notes[slot].key = event->key;
        g_state.held_notes[slot].from = event->from;
        g_state.held_notes[slot].raw_note = static_cast<unsigned char>(event->note & 0x7Fu);
        g_state.held_notes[slot].vel = static_cast<unsigned char>(sanitize_vel(event->velocity));
        g_state.held_notes[slot].order = ++g_state.held_order_seq;

        bool rate_bypass = g_state.rate_off || active_step_pulses_locked() == 0u;
        if (was_empty) {
            g_state.arp_step = 0;
            g_state.has_step_start = false;
            g_state.has_last_grid_step = false;
            g_state.needs_initial_tick_sync = !rate_bypass;
            g_state.skip_first_tick_repeat = false;
            clear_pending_trigs_locked();
            cancel_strum_locked();
        }
        if (g_state.running) {
            if (rate_bypass) {
                unsigned char out_note = map_quantized_note(
                    g_state.held_notes[slot].raw_note,
                    g_state.key_scale_idx,
                    0
                );
                unsigned char out_vel = g_state.held_notes[slot].vel;
                for (int i = 0; i < g_state.sounding_count; ++i) {
                    if (g_state.sounding_notes[i] == out_note) {
                        queue_stop_note(act, out_note);
                        for (int j = i; j + 1 < g_state.sounding_count; ++j) {
                            g_state.sounding_notes[j] = g_state.sounding_notes[j + 1];
                        }
                        --g_state.sounding_count;
                        break;
                    }
                }
                if (g_state.sounding_count < MAX_SOUNDING_NOTES) {
                    g_state.sounding_notes[g_state.sounding_count++] = out_note;
                }
                queue_on_note(act, out_note, out_vel);
            }
            taken = 1;
        }
    } else if (event->what == OP1F_UP || (event->what == OP1F_DOWN && event->velocity == 0)) {
        bool rate_bypass = g_state.rate_off || active_step_pulses_locked() == 0u;
        for (int i = 0; i < MAX_HELD_NOTES; ++i) {
            if (g_state.held_notes[i].active &&
                g_state.held_notes[i].key == event->key &&
                g_state.held_notes[i].from == event->from) {
                unsigned char released_raw = g_state.held_notes[i].raw_note;
                g_state.held_notes[i].active = false;
                g_state.held_notes[i].key = -1;
                g_state.held_notes[i].from = 0u;
                if (g_state.running && rate_bypass) {
                    unsigned char out_note = map_quantized_note(released_raw, g_state.key_scale_idx, 0);
                    bool still_needed = false;
                    for (int k = 0; k < MAX_HELD_NOTES; ++k) {
                        if (g_state.held_notes[k].active &&
                            map_quantized_note(g_state.held_notes[k].raw_note, g_state.key_scale_idx, 0) == out_note) {
                            still_needed = true;
                            break;
                        }
                    }
                    if (!still_needed) {
                        queue_stop_note(act, out_note);
                        for (int s = 0; s < g_state.sounding_count; ++s) {
                            if (g_state.sounding_notes[s] == out_note) {
                                for (int j = s; j + 1 < g_state.sounding_count; ++j) {
                                    g_state.sounding_notes[j] = g_state.sounding_notes[j + 1];
                                }
                                --g_state.sounding_count;
                                break;
                            }
                        }
                    }
                }
            }
        }
        if (any_held_locked() == 0) {
            g_state.has_step_start = false;
            g_state.needs_initial_tick_sync = false;
            g_state.skip_first_tick_repeat = false;
            clear_pending_trigs_locked();
            g_state.arp_step = 0;
            cancel_strum_locked();
            stage_stop_locked(act);
        } else if (g_state.running && !rate_bypass) {
            int rem = any_held_locked();
            if (rem > 0 && g_state.arp_step >= rem) {
                g_state.arp_step = wrap_mod(g_state.arp_step, rem);
            }
            int a_idx = wrap_mod(g_state.arp_idx, NUM_ARP_MODES);
            if (!g_state.strum_active && (g_state.enc4_select_strum || a_idx == 0)) {
                unsigned char next_s[MAX_SOUNDING_NOTES];
                int next_c = 0;
                for (int s = 0; s < g_state.sounding_count; ++s) {
                    unsigned char cur = g_state.sounding_notes[s];
                    bool still_held = false;
                    for (int h = 0; h < MAX_HELD_NOTES; ++h) {
                        if (g_state.held_notes[h].active) {
                            unsigned char q = map_quantized_note(g_state.held_notes[h].raw_note, g_state.key_scale_idx, 0);
                            if (static_cast<unsigned char>(sanitize_note(static_cast<int>(q))) == cur) {
                                still_held = true;
                                break;
                            }
                        }
                    }
                    if (still_held) {
                        if (next_c < MAX_SOUNDING_NOTES) next_s[next_c++] = cur;
                    } else {
                        queue_stop_note(act, cur);
                    }
                }
                g_state.sounding_count = next_c;
                for (int s = 0; s < next_c; ++s) g_state.sounding_notes[s] = next_s[s];
            }
        }
    }
    op1f_unmask(mask);

    execute_note_action(act);
    return taken;
}

extern "C" void quantizer_tick(const Op1fTick* now) {
    if (!now || now->bytes < 32) return;

    NoteAction act = make_empty_action();

    unsigned mask = op1f_mask();
    if (!g_state.running || any_held_locked() == 0) {
        clear_pending_trigs_locked();
        g_state.needs_initial_tick_sync = false;
        g_state.skip_first_tick_repeat = false;
        g_state.has_last_grid_step = false;
        cancel_strum_locked();
        stage_stop_locked(act);
        op1f_unmask(mask);
        execute_note_action(act);
        return;
    }

    if (g_state.needs_initial_tick_sync) {
        g_state.step_start_pulse = now->count;
        g_state.has_step_start = true;
        g_state.needs_initial_tick_sync = false;
        if (g_state.strum_active) {
            unsigned stagger = STRUM_PULSES[wrap_mod(g_state.strum_idx, NUM_STRUMS)];
            g_state.strum_next_pulse = now->count + stagger;
        }
    }

    unsigned step_pulses = active_step_pulses_locked();
    if (step_pulses == 0u) {
        g_state.skip_first_tick_repeat = false;
        clear_pending_trigs_locked();
        cancel_strum_locked();
        if (false && g_state.strum_active && now->count >= g_state.strum_next_pulse) {
            int slot = g_state.strum_note_idx;
            if (slot < STRUM_VOICING_LEN) {
                stage_repeat_locked(act, now->count, false);
                g_state.strum_note_idx = slot + 1;
                unsigned stagger = STRUM_PULSES[wrap_mod(g_state.strum_idx, NUM_STRUMS)];
                if (g_state.strum_note_idx < STRUM_VOICING_LEN && stagger > 0u) {
                    g_state.strum_next_pulse = now->count + stagger;
                } else {
                    cancel_strum_locked();
                }
            } else {
                cancel_strum_locked();
            }
        }
        op1f_unmask(mask);
        execute_note_action(act);
        return;
    }

    if (now->jumped) {
        clear_pending_trigs_locked();
        cancel_strum_locked();
    }
    unsigned phase = now->count;
    int r_idx = wrap_mod(g_state.rate_idx, NUM_RATE_DIVS);
    unsigned grid_step = div_rate_pulses(phase, r_idx);
    unsigned within_step = phase - (grid_step * step_pulses);
    g_state.step_counter = phase;

    unsigned aligned_step_start = now->count - within_step;
    bool step_advanced = g_state.has_last_grid_step && (grid_step != g_state.last_grid_step);
    bool first_grid_tick = !g_state.has_last_grid_step;
    g_state.last_grid_step = grid_step;
    g_state.has_last_grid_step = true;

    bool fired_pending = false;
    for (int i = 0; i < MAX_PENDING_SWING_TRIGS; ++i) {
        if (g_state.pending_trigs[i].active && now->count >= g_state.pending_trigs[i].trig_pulse) {
            g_state.pending_trigs[i].active = false;
            g_state.sounding_grid_step = g_state.pending_trigs[i].grid_step;
            g_state.step_start_pulse = now->count;
            g_state.has_step_start = true;
            stage_repeat_locked(act, now->count, true);
            fired_pending = true;
        }
    }

    if (step_advanced || first_grid_tick || within_step == 0u) {
        int offset = swing_offset_pulses(step_pulses, g_state.swing_idx, g_state.swing_mode, grid_step);
        if (offset == 0 || (offset < 0 && first_grid_tick)) {
            g_state.step_start_pulse = aligned_step_start;
            g_state.has_step_start = true;
            g_state.sounding_grid_step = grid_step;
            stage_repeat_locked(act, aligned_step_start, !first_grid_tick);
        } else if (offset > 0) {
            int free_slot = -1;
            for (int i = 0; i < MAX_PENDING_SWING_TRIGS; ++i) {
                if (!g_state.pending_trigs[i].active) {
                    free_slot = i;
                    break;
                }
            }
            if (free_slot < 0) free_slot = 0;
            g_state.pending_trigs[free_slot].active = true;
            g_state.pending_trigs[free_slot].trig_pulse = aligned_step_start + static_cast<unsigned>(offset);
            g_state.pending_trigs[free_slot].grid_step = grid_step;
        }
        int next_offset = swing_offset_pulses(step_pulses, g_state.swing_idx, g_state.swing_mode, grid_step + 1u);
        if (next_offset < 0) {
            int free_slot = -1;
            for (int i = 0; i < MAX_PENDING_SWING_TRIGS; ++i) {
                if (!g_state.pending_trigs[i].active) {
                    free_slot = i;
                    break;
                }
            }
            if (free_slot < 0) free_slot = 0;
            g_state.pending_trigs[free_slot].active = true;
            g_state.pending_trigs[free_slot].trig_pulse = aligned_step_start + static_cast<unsigned>(static_cast<int>(step_pulses) + next_offset);
            g_state.pending_trigs[free_slot].grid_step = grid_step + 1u;
        }
    } else if (fired_pending) {
        // Pending swung trigger fired this tick
    } else if (g_state.strum_active && now->count >= g_state.strum_next_pulse) {
        int slot = g_state.strum_note_idx;
        unsigned char held_raw[MAX_HELD_NOTES];
        unsigned char held_v[MAX_HELD_NOTES];
        int h_count = 0;
        for (int i = 0; i < MAX_HELD_NOTES; ++i) {
            if (g_state.held_notes[i].active) {
                held_raw[h_count] = g_state.held_notes[i].raw_note;
                held_v[h_count] = g_state.held_notes[i].vel;
                ++h_count;
            }
        }
        if (h_count > 0 && slot >= 0 && slot < h_count) {
            stage_strum_pulse_locked(act, held_raw, held_v, h_count, slot, now->count, false);
            g_state.strum_note_idx = slot + 1;
            unsigned stagger = STRUM_PULSES[wrap_mod(g_state.strum_idx, NUM_STRUMS)];
            if (g_state.strum_note_idx < h_count && stagger > 0u) {
                g_state.strum_next_pulse = now->count + stagger;
            } else {
                cancel_strum_locked();
            }
        } else {
            cancel_strum_locked();
        }
    } else if (any_sounding_locked() && g_state.has_step_start) {
        int g_idx = wrap_mod(g_state.gate_idx, NUM_GATES);
        if (g_idx == GATE_FULL_IDX) {
            if (step_pulses > 1u && (within_step + 1u) >= step_pulses) {
                cancel_strum_locked();
                stage_stop_locked(act);
            }
        } else {
            unsigned gate_len = gate_pulses_for_step(step_pulses, g_idx);
            unsigned elapsed = now->count - g_state.step_start_pulse;
            if (elapsed >= gate_len) {
                cancel_strum_locked();
                stage_stop_locked(act);
            }
        }
    }

    op1f_unmask(mask);
    execute_note_action(act);
}

extern "C" void quantizer_option_changed(unsigned option, unsigned value) {
    unsigned mask = op1f_mask();
    if (option == 0u) {
        g_state.decouple_swing_vel = (value != 0u);
        g_state.vel_accent_dirty = false;
    }
    op1f_unmask(mask);
}

extern "C" void quantizer_frame(const Op1fFrame* now) {
    if (!now || now->bytes < 40) return;

    QuantizeViewSnapshot snap;
    unsigned mask = op1f_mask();
    bool need_opt_init = !g_state.options_inited;
    if (need_opt_init) {
        g_state.options_inited = true;
    }
    bool sync_vel = g_state.vel_accent_dirty;
    unsigned vel_val = g_state.decouple_swing_vel ? 1u : 0u;
    if (sync_vel) {
        g_state.vel_accent_dirty = false;
    }
    if (now->mode != g_state.last_mode) {
        g_state.last_mode = now->mode;
        if (now->mode != 7u) {
            g_state.stand_in_set = false;
        }
    }

    bool need_stand_in = (g_state.running && now->canvas != nullptr && now->mode == 7u &&
                          now->page != &op1f_card_quantizer && !g_state.stand_in_set);
    if (need_stand_in) {
        g_state.stand_in_set = true;
    }
    bool should_render = (now->canvas != nullptr && now->page == &op1f_card_quantizer);
    if (should_render) {
        if (g_state.rate_flash_ticks > 0u) --g_state.rate_flash_ticks;
        snap.rate_idx = wrap_mod(g_state.rate_idx, NUM_RATE_DIVS);
        snap.rate_off = g_state.rate_off;
        snap.key_scale_idx = wrap_mod(g_state.key_scale_idx, NUM_SCALES);
        snap.scale_off = g_state.scale_off;
        snap.gate_idx = wrap_mod(g_state.gate_idx, NUM_GATES);
        snap.swing_idx = wrap_mod(g_state.swing_idx, NUM_SWINGS);
        snap.swing_mode = wrap_mod(g_state.swing_mode, NUM_SWING_MODES);
        snap.enc3_select_swing = g_state.enc3_select_swing;
        snap.arp_idx = wrap_mod(g_state.arp_idx, NUM_ARP_MODES);
        snap.strum_idx = wrap_mod(g_state.strum_idx, NUM_STRUMS);
        snap.enc4_select_strum = g_state.enc4_select_strum;
        snap.last_grid_step = g_state.sounding_grid_step;
        snap.has_last_grid_step = g_state.has_last_grid_step;
        snap.swing_gate_flash = (g_state.rate_flash_ticks > 0u);
        snap.flash_swing_only = g_state.flash_swing_only;
        unsigned pc_mask = 0u;
        for (int i = 0; i < g_state.sounding_count; ++i) {
            int pc = note_pitch_class(static_cast<int>(g_state.sounding_notes[i]));
            pc_mask |= (1u << pc);
        }
        snap.playing_pc_mask = pc_mask;
        snap.help_open = g_state.help_open;
        snap.decouple_swing_vel = g_state.decouple_swing_vel;
    }
    op1f_unmask(mask);

    if (need_opt_init && (&op1f_option) && !sync_vel) {
        int v0 = op1f_option(&op1f_card_quantizer, 0u);
        if (v0 >= 0) {
            unsigned m2 = op1f_mask();
            if (!g_state.vel_accent_dirty) {
                g_state.decouple_swing_vel = (v0 != 0);
                if (should_render) {
                    snap.decouple_swing_vel = g_state.decouple_swing_vel;
                }
            }
            op1f_unmask(m2);
        }
    }
    if (sync_vel && (&op1f_option_set)) {
        (void)op1f_option_set(&op1f_card_quantizer, 0u, vel_val);
    }

    if (need_stand_in) {
        (void)op1f_page_stand_in(&op1f_card_quantizer, 0u, nullptr);
    }

    if (should_render) {
        render_native_page_locked(now, snap);
    }
}

extern "C" int quantizer_input(const Op1fInput* ev) {
    if (!ev || ev->bytes < 36 || !ev->mine) return 0;

    NoteAction act = make_empty_action();

    unsigned mask = op1f_mask();
    if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 0u) {
        g_state.help_open = !g_state.help_open;
        op1f_unmask(mask);
        return 1;
    }
    if (g_state.help_open) {
        if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 56) {
            g_state.decouple_swing_vel = !g_state.decouple_swing_vel;
            g_state.vel_accent_dirty = true;
            op1f_unmask(mask);
            return 1;
        }
        if (ev->what == OP1F_TURN && ev->key == 2) {
            long long accum = static_cast<long long>(g_state.turn_accum[2]) + static_cast<long long>(ev->turn);
            if (accum > 1000000000LL) accum = 1000000000LL;
            if (accum < -1000000000LL) accum = -1000000000LL;
            int acc = static_cast<int>(accum);
            int steps = (acc >= 0) ? (acc >> 10) : -static_cast<int>((static_cast<unsigned>(-acc)) >> 10);
            if (steps != 0) {
                acc -= steps * STEP_UNIT;
                g_state.decouple_swing_vel = (steps > 0);
                g_state.vel_accent_dirty = true;
            }
            g_state.turn_accum[2] = acc;
            op1f_unmask(mask);
            return 1;
        }
        op1f_unmask(mask);
        return 1;
    }
    if (ev->what == OP1F_DOWN && ev->key == 54) {
        if (!g_state.rate_off) {
            int cur = wrap_mod(g_state.rate_idx, NUM_RATE_DIVS);
            g_state.saved_rate_idx = (cur > 0) ? cur : 5;
            g_state.rate_idx = 0;
            g_state.rate_off = true;
            clear_pending_trigs_locked();
            cancel_strum_locked();
        } else {
            int restore_idx = wrap_mod(g_state.saved_rate_idx, NUM_RATE_DIVS);
            g_state.rate_idx = (restore_idx > 0) ? restore_idx : 5;
            g_state.rate_off = false;
        }
    } else if ((ev->what == OP1F_DOWN || ev->what == OP1F_DOWN_SHIFT) && ev->key == 55) {
        if (ev->shift != 0u) {
            g_state.swing_mode = wrap_mod(g_state.swing_mode + 1, NUM_SWING_MODES);
            g_state.flash_swing_only = true;
            g_state.rate_flash_ticks = 45u;
            clear_pending_trigs_locked();
        } else {
            g_state.enc3_select_swing = !g_state.enc3_select_swing;
        }
    } else if (ev->what == OP1F_DOWN && ev->key == 56) {
        bool currently_off = g_state.scale_off || (wrap_mod(g_state.key_scale_idx, NUM_SCALES) == 0);
        if (!currently_off) {
            int cur = wrap_mod(g_state.key_scale_idx, NUM_SCALES);
            g_state.saved_scale_idx = (cur > 0) ? cur : 1;
            g_state.scale_off = true;
        } else {
            int restore_idx = wrap_mod(g_state.saved_scale_idx, NUM_SCALES);
            g_state.key_scale_idx = (restore_idx > 0) ? restore_idx : 1;
            g_state.scale_off = false;
        }
        if (g_state.running && any_held_locked() > 0) {
            stage_repeat_locked(act, g_state.step_start_pulse, false);
        }
    } else if (ev->what == OP1F_DOWN && ev->key == 57) {
        g_state.enc4_select_strum = !g_state.enc4_select_strum;
        if (g_state.enc4_select_strum) {
            g_state.arp_idx = 0;
            g_state.arp_step = 0;
        } else {
            cancel_strum_locked();
        }
        if (g_state.running && any_held_locked() > 0) {
            stage_repeat_locked(act, g_state.step_start_pulse, false);
        }
    } else if (ev->what == OP1F_TURN && ev->key < 4) {
        int knob = static_cast<int>(ev->key);
        long long accum = static_cast<long long>(g_state.turn_accum[knob]) + static_cast<long long>(ev->turn);
        if (accum > 1000000000LL) accum = 1000000000LL;
        if (accum < -1000000000LL) accum = -1000000000LL;
        int acc = static_cast<int>(accum);
        int steps = (acc >= 0) ? (acc >> 10) : -static_cast<int>((static_cast<unsigned>(-acc)) >> 10);
        if (steps != 0) {
            acc -= steps * STEP_UNIT;
            if (knob == 0 && g_state.rate_off) {
                g_state.rate_off = false;
                g_state.rate_idx = wrap_mod(g_state.saved_rate_idx, NUM_RATE_DIVS);
            }
            if (knob == 2 && g_state.scale_off) {
                g_state.scale_off = false;
                g_state.key_scale_idx = wrap_mod(g_state.saved_scale_idx, NUM_SCALES);
            }
            apply_encoder_steps_locked(act, knob, steps);
        }
        g_state.turn_accum[knob] = acc;
    }
    op1f_unmask(mask);

    execute_note_action(act);
    return 0;
}
