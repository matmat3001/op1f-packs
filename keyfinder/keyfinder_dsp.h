#ifndef KEYFINDER_DSP_H
#define KEYFINDER_DSP_H

// Pure integer / fixed-point DSP & music theory tables for Blackfin (NO_LIBCALLS).
// Zero float/double, zero runtime division/modulo by non-power-of-2.

namespace kf_dsp {

constexpr int NUM_BINS = 36;          // C3 (MIDI 48) .. B5 (MIDI 83)
constexpr int GOERTZEL_N = 1024;      // 1024 decimated samples @ 11025 Hz (~92.88 ms)
constexpr int NUM_PITCH_CLASSES = 12;
constexpr int NUM_SCALE_TYPES = 10;
constexpr int NUM_CHORD_TYPES = 7;

// Q14 2*cos(2*pi*f / 11025) for MIDI 48 (C3 = 130.81 Hz) .. MIDI 83 (B5 = 1975.53 Hz)
static const short GOERTZEL_COEFF_Q14[NUM_BINS] = {
    32677, 32666, 32653, 32639, 32624, 32606, 32586, 32564, 32539, 32511, 32479, 32444,
    32404, 32360, 32310, 32254, 32192, 32121, 32042, 31954, 31854, 31743, 31618, 31479,
    31322, 31146, 30949, 30729, 30482, 30206, 29897, 29551, 29165, 28733, 28250, 27712
};

struct KfSharedMem {
    // Written by audio thread, read by display thread
    volatile unsigned frame_seq;
    int bin_power[NUM_BINS];
    unsigned total_energy;
    unsigned tonal_energy;
    unsigned hf_ratio;          // 0..256: high-frequency / transient ratio

    // Audio-thread private state (L + R incoherent Goertzel to avoid stereo phase cancellation)
    int s1_l[NUM_BINS];
    int s2_l[NUM_BINS];
    int s1_r[NUM_BINS];
    int s2_r[NUM_BINS];
    int hpf_x_prev_l;
    int hpf_y_prev_l;
    int hpf_x_prev_r;
    int hpf_y_prev_r;
    int prev_hp_sample;
    unsigned accum_energy;
    unsigned accum_dx;
    unsigned accum_ax;
    int sample_count;
};

static const char* const NOTE_NAMES[NUM_PITCH_CLASSES] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

static const char* const NOTE_SHORT[NUM_PITCH_CLASSES] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

struct ScaleDef {
    const char* name;
    int len;
    int intervals[7];
};

static const ScaleDef SCALES[NUM_SCALE_TYPES] = {
    { "MAJ",   7, {0, 2, 4, 5, 7, 9, 11} },
    { "MIN",   7, {0, 2, 3, 5, 7, 8, 10} },
    { "DOR",   7, {0, 2, 3, 5, 7, 9, 10} },
    { "PHR",   7, {0, 1, 3, 5, 7, 8, 10} },
    { "LYD",   7, {0, 2, 4, 6, 7, 9, 11} },
    { "MIX",   7, {0, 2, 4, 5, 7, 9, 10} },
    { "LOC",   7, {0, 1, 3, 5, 6, 8, 10} },
    { "HMIN",  7, {0, 2, 3, 5, 7, 8, 11} },
    { "PENTA", 5, {0, 2, 4, 7, 9, 0,  0} },
    { "BLUES", 6, {0, 3, 5, 6, 7, 10, 0} }
};

struct ChordDef {
    const char* suffix;
    int len;
    int intervals[4];
};

static const ChordDef CHORDS[NUM_CHORD_TYPES] = {
    { "",     3, {0, 4, 7, 0}  }, // Major
    { "M",    3, {0, 3, 7, 0}  }, // Minor
    { "7",    4, {0, 4, 7, 10} }, // Dominant 7
    { "MAJ7", 4, {0, 4, 7, 11} }, // Major 7
    { "M7",   4, {0, 3, 7, 10} }, // Minor 7
    { "DIM",  3, {0, 3, 6, 0}  }, // Diminished
    { "SUS4", 3, {0, 5, 7, 0}  }  // Suspended 4
};

static inline int wrap12(int v) {
    while (v < 0) v += 12;
    while (v >= 12) v -= 12;
    return v;
}

static inline unsigned scale_mask(int root, int scale_idx) {
    if (scale_idx < 0 || scale_idx >= NUM_SCALE_TYPES) return 0u;
    const ScaleDef& s = SCALES[scale_idx];
    unsigned m = 0u;
    for (int i = 0; i < s.len; ++i) {
        int pc = wrap12(root + s.intervals[i]);
        m |= (1u << pc);
    }
    return m;
}

// Process 16 decimated stereo samples (11,025 Hz) into L+R incoherent Goertzel banks.
// Stack usage: ~48 bytes.
static inline void process_decimated_stereo(KfSharedMem* mem, int raw16_l, int raw16_r) {
    // 1-pole ~55 Hz HPF per channel: y = x - x_prev + y_prev - (y_prev >> 5)
    int hp_l = raw16_l - mem->hpf_x_prev_l + mem->hpf_y_prev_l - (mem->hpf_y_prev_l >> 5);
    mem->hpf_x_prev_l = raw16_l;
    mem->hpf_y_prev_l = hp_l;
    if (hp_l > 32767) hp_l = 32767;
    if (hp_l < -32768) hp_l = -32768;

    int hp_r = raw16_r - mem->hpf_x_prev_r + mem->hpf_y_prev_r - (mem->hpf_y_prev_r >> 5);
    mem->hpf_x_prev_r = raw16_r;
    mem->hpf_y_prev_r = hp_r;
    if (hp_r > 32767) hp_r = 32767;
    if (hp_r < -32768) hp_r = -32768;

    int hp_m = (hp_l + hp_r) >> 1;

    // Signal energy & HF/percussion ratio
    int ax = (hp_m < 0) ? -hp_m : hp_m;
    int dx = hp_m - mem->prev_hp_sample;
    if (dx < 0) dx = -dx;
    mem->prev_hp_sample = hp_m;
    mem->accum_ax += static_cast<unsigned>(ax);
    mem->accum_dx += static_cast<unsigned>(dx);
    mem->accum_energy += static_cast<unsigned>((hp_l >> 4) * (hp_l >> 4) + (hp_r >> 4) * (hp_r >> 4)) >> 1;

    // Triangular window (0..511) to reduce sidelobe leakage without LUT
    int cnt = mem->sample_count;
    int win = (cnt < 512) ? cnt : (1023 - cnt);
    int xl = (hp_l * win) >> 15;
    int xr = (hp_r * win) >> 15;

    int* s1l = mem->s1_l;
    int* s2l = mem->s2_l;
    int* s1r = mem->s1_r;
    int* s2r = mem->s2_r;
    for (int k = 0; k < NUM_BINS; ++k) {
        int c = static_cast<int>(GOERTZEL_COEFF_Q14[k]);
        int p1l = s1l[k];
        int s0l = xl + ((c * (p1l >> 3)) >> 11) - s2l[k];
        s2l[k] = p1l;
        s1l[k] = s0l;

        int p1r = s1r[k];
        int s0r = xr + ((c * (p1r >> 3)) >> 11) - s2r[k];
        s2r[k] = p1r;
        s1r[k] = s0r;
    }

    mem->sample_count = cnt + 1;
    if (mem->sample_count >= GOERTZEL_N) {
        unsigned tonal_sum = 0u;
        for (int k = 0; k < NUM_BINS; ++k) {
            int c = static_cast<int>(GOERTZEL_COEFF_Q14[k]);

            int p1l = s1l[k] >> 7;
            int p2l = s2l[k] >> 7;
            int pwrl = p1l * p1l + p2l * p2l - (((c * p1l) >> 14) * p2l);
            if (pwrl < 0) pwrl = 0;

            int p1r = s1r[k] >> 7;
            int p2r = s2r[k] >> 7;
            int pwrr = p1r * p1r + p2r * p2r - (((c * p1r) >> 14) * p2r);
            if (pwrr < 0) pwrr = 0;

            int pwr = pwrl + pwrr;
            mem->bin_power[k] = pwr;
            tonal_sum += static_cast<unsigned>(pwr);
            s1l[k] = 0; s2l[k] = 0;
            s1r[k] = 0; s2r[k] = 0;
        }
        mem->total_energy = mem->accum_energy >> 10; // avg per sample
        mem->tonal_energy = tonal_sum;

        // hf_ratio in 0..256: (accum_dx * 128) / accum_ax
        unsigned ax_s = mem->accum_ax >> 7;
        unsigned hf = 0u;
        if (ax_s > 0u) {
            unsigned target = mem->accum_dx;
            unsigned step = ax_s;
            for (int b = 7; b >= 0; --b) {
                unsigned trial = step << b;
                if (target >= trial) {
                    target -= trial;
                    hf |= (1u << b);
                }
            }
            if (hf > 256u) hf = 256u;
        }
        mem->hf_ratio = hf;

        mem->accum_energy = 0u;
        mem->accum_dx = 0u;
        mem->accum_ax = 0u;
        mem->sample_count = 0;
        mem->frame_seq = mem->frame_seq + 1u;
    }
}

}  // namespace kf_dsp

#endif
