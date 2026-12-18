#pragma once

// Exact monoline geometric stroke font extracted from content/display/op_font_34.svg
// Coordinates packed as 0xXY in 0..15 x 0..15 normalized to 20px height; 0xFE = pen-up, 0xFF = end.
// Rendered with 4x4 subpixel supersampling via op1f_paint_mask for smooth anti-aliasing (zero float, zero division).
namespace op_font_34 {

struct GlyphDef {
    const unsigned char* data;
    unsigned char adv16;
};

static inline GlyphDef lookup(char c) {
    static const unsigned char G_21[] = { 0x10,0x19,0xFE,0x1D,0x1F,0xFF }; // '!'
    static const unsigned char G_23[] = { 0x09,0xB9,0xFE,0x06,0xB6,0xFE,0x32,0x3D,0xFE,0x72,0x7D,0xFF }; // '#'
    static const unsigned char G_25[] = { 0x44,0x45,0x36,0x26,0x16,0x05,0x04,0x02,0x01,0x11,0x10,0x20,0x30,0x31,0x41,0x42,0x44,0xFE,0x0F,0x90,0xFE,0x9D,0x9E,0x8E,0x8F,0x7F,0x6F,0x6E,0x5E,0x5D,0x5A,0x69,0x79,0x89,0x9A,0x9D,0xFF }; // '%'
    static const unsigned char G_26[] = { 0xB9,0xAB,0x8E,0x6F,0x3F,0x1F,0x0D,0x0C,0x1A,0x58,0x76,0x84,0x82,0x60,0x40,0x22,0x24,0x36,0x58,0xBF,0xFF }; // '&'
    static const unsigned char G_2B[] = { 0x08,0xB8,0xFE,0x62,0x6D,0xFF }; // '+'
    static const unsigned char G_2D[] = { 0x08,0xB8,0xFF }; // '-'
    static const unsigned char G_2E[] = { 0x0D,0x0F,0x2F,0x2D,0x0D,0xFF }; // '.'
    static const unsigned char G_2F[] = { 0x0F,0x80,0xFF }; // '/'
    static const unsigned char G_3A[] = { 0x05,0x07,0x27,0x25,0x05,0xFE,0x0D,0x0F,0x2F,0x2D,0x0D,0xFF }; // ':'
    static const unsigned char G_3C[] = { 0x83,0x08,0x8D,0xFF }; // '<'
    static const unsigned char G_3E[] = { 0x03,0x88,0x0D,0xFF }; // '>'
    static const unsigned char G_30[] = { 0xC9,0xCB,0xAD,0x8F,0x6F,0x4F,0x2D,0x0B,0x09,0x06,0x04,0x22,0x40,0x60,0x80,0xA2,0xC4,0xC6,0xC9,0xFF }; // '0'
    static const unsigned char G_31[] = { 0x00,0x0F,0xFF }; // '1'
    static const unsigned char G_32[] = { 0x04,0x03,0x11,0x30,0x50,0x80,0x90,0xB1,0xC3,0xC4,0xC6,0xB7,0xA8,0x99,0x0E,0x0F,0xCF,0xFF }; // '2'
    static const unsigned char G_33[] = { 0x0B,0x0D,0x1E,0x2F,0x4F,0x8F,0xAF,0xBE,0xCD,0xCB,0xCA,0xB9,0xA8,0x88,0x48,0xFE,0x88,0xA7,0xB6,0xC5,0xC4,0xC2,0xB1,0xA0,0x80,0x40,0x20,0x11,0x02,0x04,0xFF }; // '3'
    static const unsigned char G_34[] = { 0xCA,0x0A,0x09,0xA0,0xAF,0xFF }; // '4'
    static const unsigned char G_35[] = { 0x0B,0x0A,0x19,0x28,0x48,0x88,0xA8,0xB9,0xCA,0xCB,0xCD,0xBE,0xAF,0x8F,0x0F,0xFE,0xB0,0x00,0x0B,0xFF }; // '5'
    static const unsigned char G_36[] = { 0x48,0x28,0x19,0x0A,0x0B,0x0D,0x1E,0x2F,0x4F,0x8F,0xAF,0xBE,0xCD,0xCB,0xCA,0xB9,0xA8,0x88,0x48,0xFE,0xC4,0xC2,0xB1,0xA0,0x80,0x40,0x20,0x11,0x02,0x04,0x0B,0xFF }; // '6'
    static const unsigned char G_37[] = { 0x00,0xC0,0x2F,0xFF }; // '7'
    static const unsigned char G_38[] = { 0x48,0x28,0x19,0x0A,0x0B,0x0D,0x1E,0x2F,0x4F,0x8F,0xAF,0xBE,0xCD,0xCB,0xCA,0xB9,0xA8,0x88,0x48,0xFE,0x88,0xA7,0xB6,0xC5,0xC4,0xC2,0xB1,0xA0,0x80,0x40,0x20,0x11,0x02,0x04,0x05,0x16,0x27,0x48,0xFF }; // '8'
    static const unsigned char G_39[] = { 0x88,0xA7,0xB6,0xC5,0xC4,0xC2,0xB1,0xA0,0x80,0x40,0x20,0x11,0x02,0x04,0x05,0x16,0x27,0x48,0x88,0xFE,0xB7,0x2F,0xFF }; // '9'
    static const unsigned char G_41[] = { 0x0F,0x60,0x70,0xEF,0xFE,0x2A,0xBA,0xFF }; // 'A'
    static const unsigned char G_42[] = { 0x0F,0x00,0x80,0x90,0xA1,0xB2,0xB4,0xB5,0xA6,0x97,0x88,0x08,0xFE,0x88,0x98,0xA9,0xBA,0xBB,0xBD,0xAE,0x9F,0x8F,0x0F,0xFF }; // 'B'
    static const unsigned char G_43[] = { 0xB4,0xB3,0xA2,0x91,0x80,0x70,0x50,0x30,0x11,0x03,0x05,0x0A,0x0C,0x1E,0x3F,0x5F,0x7F,0x8F,0xAE,0xBD,0xBB,0xFF }; // 'C'
    static const unsigned char G_44[] = { 0x70,0x80,0xA1,0xB3,0xB5,0xBA,0xBC,0xAE,0x8F,0x7F,0x0F,0x00,0x70,0xFF }; // 'D'
    static const unsigned char G_45[] = { 0xAF,0x0F,0x00,0xA0,0xFE,0x07,0x98,0xFF }; // 'E'
    static const unsigned char G_46[] = { 0x0F,0x00,0xA0,0xFE,0x07,0x98,0xFF }; // 'F'
    static const unsigned char G_47[] = { 0xC4,0xC3,0xB3,0xB2,0xA1,0x90,0x80,0x70,0x50,0x30,0x11,0x03,0x05,0x0A,0x0C,0x1E,0x3F,0x5F,0x7F,0x9F,0xAE,0xBC,0xCA,0xFE,0x68,0xC8,0xCF,0xFF }; // 'G'
    static const unsigned char G_48[] = { 0x00,0x0F,0xFE,0x08,0xA8,0xFE,0xA0,0xAF,0xFF }; // 'H'
    static const unsigned char G_49[] = { 0x00,0x0F,0xFF }; // 'I'
    static const unsigned char G_4A[] = { 0xB0,0xBA,0xBC,0xAE,0x8F,0x7F,0x5F,0x3F,0x1E,0x0C,0x0A,0xFF }; // 'J'
    static const unsigned char G_4B[] = { 0x00,0x0F,0xFE,0xB0,0x09,0xFE,0x37,0xBF,0xFF }; // 'K'
    static const unsigned char G_4C[] = { 0x00,0x0F,0x9F,0xFF }; // 'L'
    static const unsigned char G_4D[] = { 0x0F,0x00,0x10,0x69,0xB0,0xC0,0xCF,0xFF }; // 'M'
    static const unsigned char G_4E[] = { 0x0F,0x00,0x10,0x9F,0xAF,0xA0,0xFF }; // 'N'
    static const unsigned char G_4F[] = { 0x70,0x80,0xA1,0xB3,0xB5,0xBA,0xBC,0xAE,0x8F,0x7F,0x5F,0x3F,0x1E,0x0C,0x0A,0x05,0x03,0x11,0x30,0x50,0x70,0xFF }; // 'O'
    static const unsigned char G_50[] = { 0x0F,0x00,0x80,0x90,0xA1,0xB2,0xB4,0xB5,0xA6,0x97,0x88,0x08,0xFF }; // 'P'
    static const unsigned char G_51[] = { 0x70,0x80,0xA1,0xB3,0xB5,0xBA,0xBC,0xAE,0x8F,0x7F,0x5F,0x3F,0x1E,0x0C,0x0A,0x05,0x03,0x11,0x30,0x50,0x70,0xFE,0x8C,0xBF,0xFF }; // 'Q'
    static const unsigned char G_52[] = { 0x0F,0x00,0x80,0x90,0xA1,0xB2,0xB4,0xB5,0xA6,0x97,0x87,0x07,0xFE,0x58,0xBF,0xFF }; // 'R'
    static const unsigned char G_53[] = { 0xB4,0xB2,0xA1,0x90,0x80,0x40,0x20,0x11,0x02,0x04,0x05,0x16,0x26,0x27,0x98,0xA9,0xBA,0xBB,0xBD,0xAE,0x9F,0x7F,0x4F,0x2F,0x1E,0x0D,0x0B,0xFF }; // 'S'
    static const unsigned char G_54[] = { 0x00,0xB0,0xFE,0x60,0x6F,0xFF }; // 'T'
    static const unsigned char G_55[] = { 0xB0,0xBA,0xBC,0xAE,0x8F,0x7F,0x5F,0x3F,0x1E,0x0C,0x0A,0x00,0xFF }; // 'U'
    static const unsigned char G_56[] = { 0x00,0x5F,0x6F,0xB0,0xFF }; // 'V'
    static const unsigned char G_57[] = { 0x00,0x3F,0x4F,0x70,0xAF,0xE0,0xFF }; // 'W'
    static const unsigned char G_58[] = { 0x00,0xBF,0xFE,0x0F,0xB0,0xFF }; // 'X'
    static const unsigned char G_59[] = { 0x00,0x58,0xA0,0xFE,0x58,0x5F,0xFF }; // 'Y'
    static const unsigned char G_5A[] = { 0x00,0xB0,0x0F,0xBF,0xFF }; // 'Z'
    static const unsigned char G_61[] = { 0x16,0x35,0x75,0x96,0x9F,0xFE,0x9A,0x2A,0x0B,0x0D,0x2F,0x7F,0x9D,0xFF }; // 'a'
    static const unsigned char G_62[] = { 0x00,0x0F,0xFE,0x07,0x25,0x75,0x97,0x9D,0x7F,0x2F,0x0D,0xFF }; // 'b'
    static const unsigned char G_63[] = { 0x97,0x75,0x25,0x07,0x0D,0x2F,0x7F,0x9D,0xFF }; // 'c'
    static const unsigned char G_64[] = { 0x90,0x9F,0xFE,0x97,0x75,0x25,0x07,0x0D,0x2F,0x7F,0x9D,0xFF }; // 'd'
    static const unsigned char G_65[] = { 0x0A,0x9A,0x97,0x75,0x25,0x07,0x0D,0x2F,0x7F,0x9D,0xFF }; // 'e'
    static const unsigned char G_66[] = { 0x70,0x40,0x22,0x2F,0xFE,0x06,0x66,0xFF }; // 'f'
    static const unsigned char G_67[] = { 0x95,0x9D,0x7F,0x2F,0x0D,0x07,0x25,0x75,0x97,0xFF }; // 'g'
    static const unsigned char G_68[] = { 0x00,0x0F,0xFE,0x07,0x25,0x75,0x97,0x9F,0xFF }; // 'h'
    static const unsigned char G_69[] = { 0x01,0x02,0xFE,0x05,0x0F,0xFF }; // 'i'
    static const unsigned char G_6A[] = { 0x41,0x42,0xFE,0x45,0x4D,0x2F,0x0D,0xFF }; // 'j'
    static const unsigned char G_6B[] = { 0x00,0x0F,0xFE,0x85,0x0A,0xFE,0x38,0x8F,0xFF }; // 'k'
    static const unsigned char G_6C[] = { 0x00,0x0D,0x2F,0xFF }; // 'l'
    static const unsigned char G_6D[] = { 0x0F,0x05,0xFE,0x07,0x25,0x45,0x67,0x6F,0xFE,0x67,0x85,0xA5,0xC7,0xCF,0xFF }; // 'm'
    static const unsigned char G_6E[] = { 0x0F,0x05,0xFE,0x07,0x25,0x75,0x97,0x9F,0xFF }; // 'n'
    static const unsigned char G_6F[] = { 0x25,0x75,0x97,0x9D,0x7F,0x2F,0x0D,0x07,0x25,0xFF }; // 'o'
    static const unsigned char G_70[] = { 0x05,0x0F,0xFE,0x07,0x25,0x75,0x97,0x9B,0x7D,0x2D,0x0B,0xFF }; // 'p'
    static const unsigned char G_71[] = { 0x95,0x9F,0xFE,0x97,0x75,0x25,0x07,0x0B,0x2D,0x7D,0x9B,0xFF }; // 'q'
    static const unsigned char G_72[] = { 0x05,0x0F,0xFE,0x08,0x35,0x75,0x97,0xFF }; // 'r'
    static const unsigned char G_73[] = { 0x86,0x65,0x25,0x06,0x08,0x29,0x6A,0x8B,0x8D,0x6F,0x2F,0x0D,0xFF }; // 's'
    static const unsigned char G_74[] = { 0x20,0x2D,0x4F,0x7F,0xFE,0x05,0x65,0xFF }; // 't'
    static const unsigned char G_75[] = { 0x05,0x0D,0x2F,0x7F,0x9D,0xFE,0x95,0x9F,0xFF }; // 'u'
    static const unsigned char G_76[] = { 0x05,0x4F,0x5F,0x95,0xFF }; // 'v'
    static const unsigned char G_77[] = { 0x05,0x2F,0x58,0x8F,0xA5,0xFF }; // 'w'
    static const unsigned char G_78[] = { 0x05,0x9F,0xFE,0x0F,0x95,0xFF }; // 'x'
    static const unsigned char G_79[] = { 0x05,0x4B,0xFE,0x95,0x2F,0xFF }; // 'y'
    static const unsigned char G_7A[] = { 0x05,0x95,0x0F,0x9F,0xFF }; // 'z'

    switch (c) {
        case '!': return { G_21, 4 };
        case '#': return { G_23, 11 };
        case '%': return { G_25, 10 };
        case '&': return { G_26, 13 };
        case '+': return { G_2B, 12 };
        case '-': return { G_2D, 12 };
        case '.': return { G_2E, 3 };
        case '/': return { G_2F, 8 };
        case ':': return { G_3A, 3 };
        case '<': return { G_3C, 9 };
        case '>': return { G_3E, 9 };
        case '0': return { G_30, 13 };
        case '1': return { G_31, 3 };
        case '2': return { G_32, 13 };
        case '3': return { G_33, 13 };
        case '4': return { G_34, 13 };
        case '5': return { G_35, 13 };
        case '6': return { G_36, 13 };
        case '7': return { G_37, 13 };
        case '8': return { G_38, 13 };
        case '9': return { G_39, 13 };
        case 'A': return { G_41, 15 };
        case 'B': return { G_42, 12 };
        case 'C': return { G_43, 12 };
        case 'D': return { G_44, 12 };
        case 'E': return { G_45, 11 };
        case 'F': return { G_46, 11 };
        case 'G': return { G_47, 14 };
        case 'H': return { G_48, 11 };
        case 'I': return { G_49, 3 };
        case 'J': return { G_4A, 12 };
        case 'K': return { G_4B, 12 };
        case 'L': return { G_4C, 10 };
        case 'M': return { G_4D, 14 };
        case 'N': return { G_4E, 11 };
        case 'O': return { G_4F, 12 };
        case 'P': return { G_50, 12 };
        case 'Q': return { G_51, 12 };
        case 'R': return { G_52, 12 };
        case 'S': return { G_53, 12 };
        case 'T': return { G_54, 12 };
        case 'U': return { G_55, 12 };
        case 'V': return { G_56, 12 };
        case 'W': return { G_57, 15 };
        case 'X': return { G_58, 12 };
        case 'Y': return { G_59, 11 };
        case 'Z': return { G_5A, 12 };
        case 'a': return { G_61, 11 };
        case 'b': return { G_62, 11 };
        case 'c': return { G_63, 11 };
        case 'd': return { G_64, 11 };
        case 'e': return { G_65, 11 };
        case 'f': return { G_66, 8 };
        case 'g': return { G_67, 11 };
        case 'h': return { G_68, 11 };
        case 'i': return { G_69, 3 };
        case 'j': return { G_6A, 6 };
        case 'k': return { G_6B, 10 };
        case 'l': return { G_6C, 4 };
        case 'm': return { G_6D, 14 };
        case 'n': return { G_6E, 11 };
        case 'o': return { G_6F, 11 };
        case 'p': return { G_70, 11 };
        case 'q': return { G_71, 11 };
        case 'r': return { G_72, 10 };
        case 's': return { G_73, 10 };
        case 't': return { G_74, 8 };
        case 'u': return { G_75, 11 };
        case 'v': return { G_76, 11 };
        case 'w': return { G_77, 12 };
        case 'x': return { G_78, 11 };
        case 'y': return { G_79, 11 };
        case 'z': return { G_7A, 11 };
        case ' ': return { nullptr, 5 };
        default:  return { nullptr, 8 };
    }
}

static inline int measure(const char* txt, int cell_h, int gap) {
    int w = 0;
    for (int i = 0; txt[i]; ++i) {
        if (i > 0) w += gap;
        GlyphDef g = lookup(txt[i]);
        w += (g.adv16 * cell_h + 15) >> 4;
    }
    return w;
}

static inline void sub_brush(unsigned short* sub, int sx, int sy, int r, int gw, int gh) {
    int max_x = (gw << 2) - 1;
    int max_y = (gh << 2) - 1;
    for (int dy = -r; dy <= r; ++dy) {
        int y = sy + dy;
        if (y < 0 || y > max_y) continue;
        int py = (y >> 2) << 5;
        int sy4 = (y & 3) << 2;
        for (int dx = -r; dx <= r; ++dx) {
            if (dx * dx + dy * dy > r * r + 1) continue;
            int x = sx + dx;
            if (x < 0 || x > max_x) continue;
            sub[py + (x >> 2)] |= (unsigned short)(1u << (sy4 + (x & 3)));
        }
    }
}

static inline void sub_line(unsigned short* sub, int x0, int y0, int x1, int y1, int r, int gw, int gh) {
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        sub_brush(sub, x0, y0, r, gw, gh);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err << 1;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

template <typename MaskFn>
static inline void paint_aa(void* canvas, int x, int y, const char* txt, unsigned col, int cell_h, int gap, int stroke_w, MaskFn mask_fn) {
    static const unsigned char POP4[16] = { 0,1,1,2, 1,2,2,3, 1,2,2,3, 2,3,3,4 };
    static unsigned short sub[32 * 32];
    static unsigned char cover[32 * 32];

    int h = (cell_h > 28) ? 28 : ((cell_h < 6) ? 6 : cell_h);
    int r = (h >= 24) ? 4 : ((h >= 16) ? (stroke_w >= 2 ? 4 : 3) : 2);
    int gh = h + 4;
    if (gh > 32) gh = 32;

    int cx = x;
    for (int i = 0; txt[i]; ++i) {
        GlyphDef g = lookup(txt[i]);
        int gw = ((g.adv16 * h) >> 4) + 6;
        if (gw < 6) gw = 6;
        if (gw > 32) gw = 32;

        if (g.data) {
            for (int row = 0; row < gh; ++row) {
                unsigned short* sr = &sub[row << 5];
                for (int col_i = 0; col_i < gw; ++col_i) sr[col_i] = 0;
            }
            const unsigned char* d = g.data;
            bool pen_down = false;
            int px = 0, py = 0;
            for (int k = 0; d[k] != 0xFF; ++k) {
                if (d[k] == 0xFE) {
                    pen_down = false;
                    continue;
                }
                int nx = 4 + (((d[k] >> 4) * h * 4 * 1093) >> 14);
                int ny = 4 + (((d[k] & 0x0F) * h * 4 * 1093) >> 14);
                if (pen_down) {
                    sub_line(sub, px, py, nx, ny, r, gw, gh);
                }
                px = nx;
                py = ny;
                pen_down = true;
            }
            for (int row = 0; row < gh; ++row) {
                const unsigned short* sr = &sub[row << 5];
                unsigned char* cr = &cover[row << 5];
                for (int col_i = 0; col_i < gw; ++col_i) {
                    unsigned m = sr[col_i];
                    if (m == 0u) {
                        cr[col_i] = 0;
                    } else {
                        unsigned cnt = POP4[m & 15u] + POP4[(m >> 4) & 15u] + POP4[(m >> 8) & 15u] + POP4[m >> 12];
                        unsigned v = cnt << 4;
                        cr[col_i] = (unsigned char)(v >= 255u ? 255u : v);
                    }
                }
            }
            mask_fn(canvas, cx - 1, y - 1, gw, gh, cover, 32, col);
        }
        cx += ((g.adv16 * cell_h + 15) >> 4) + gap;
    }
}

template <typename MaskFn>
static inline void paint_aa_slanted(void* canvas, int x, int y, const char* txt, unsigned col, int cell_h, int gap, int stroke_w, MaskFn mask_fn) {
    static const unsigned char POP4[16] = { 0,1,1,2, 1,2,2,3, 1,2,2,3, 2,3,3,4 };
    static unsigned short sub[32 * 32];
    static unsigned char cover[32 * 32];

    int h = (cell_h > 28) ? 28 : ((cell_h < 6) ? 6 : cell_h);
    int r = (h >= 24) ? 4 : ((h >= 16) ? (stroke_w >= 2 ? 4 : 3) : 2);
    int gh = h + 4;
    if (gh > 32) gh = 32;

    int cx = x;
    for (int i = 0; txt[i]; ++i) {
        GlyphDef g = lookup(txt[i]);
        int gw = ((g.adv16 * h) >> 4) + 9;
        if (gw < 8) gw = 8;
        if (gw > 32) gw = 32;

        if (g.data) {
            for (int row = 0; row < gh; ++row) {
                unsigned short* sr = &sub[row << 5];
                for (int col_i = 0; col_i < gw; ++col_i) sr[col_i] = 0;
            }
            const unsigned char* d = g.data;
            bool pen_down = false;
            int px = 0, py = 0;
            for (int k = 0; d[k] != 0xFF; ++k) {
                if (d[k] == 0xFE) {
                    pen_down = false;
                    continue;
                }
                int gx = d[k] >> 4;
                int gy = d[k] & 0x0F;
                int slant = ((15 - gy) * h * 1093) >> 14;
                int nx = 4 + slant + ((gx * h * 4 * 1093) >> 14);
                int ny = 4 + ((gy * h * 4 * 1093) >> 14);
                if (pen_down) {
                    sub_line(sub, px, py, nx, ny, r, gw, gh);
                }
                px = nx;
                py = ny;
                pen_down = true;
            }
            for (int row = 0; row < gh; ++row) {
                const unsigned short* sr = &sub[row << 5];
                unsigned char* cr = &cover[row << 5];
                for (int col_i = 0; col_i < gw; ++col_i) {
                    unsigned m = sr[col_i];
                    if (m == 0u) {
                        cr[col_i] = 0;
                    } else {
                        unsigned cnt = POP4[m & 15u] + POP4[(m >> 4) & 15u] + POP4[(m >> 8) & 15u] + POP4[m >> 12];
                        unsigned v = cnt << 4;
                        cr[col_i] = (unsigned char)(v >= 255u ? 255u : v);
                    }
                }
            }
            mask_fn(canvas, cx - 1, y - 1, gw, gh, cover, 32, col);
        }
        cx += ((g.adv16 * cell_h + 15) >> 4) + gap;
    }
}

} // namespace op_font_34
