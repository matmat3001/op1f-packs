#pragma once
#include "op_font_34.h"

namespace op_help_overlay {

struct HelpRow {
    const char* key_lbl;
    unsigned    key_col;
    const char* desc;
};

template <typename PaintBoxFn, typename PaintLineFn, typename PaintMaskFn>
static inline void render(
    void* canvas,
    const char* title,
    const HelpRow* rows,
    int num_rows,
    PaintBoxFn paint_box,
    PaintLineFn paint_line,
    PaintMaskFn paint_mask
) {
    const unsigned BLACK      = OP1F_COLOUR(0x00, 0x00, 0x00);
    const unsigned CREAM      = OP1F_COLOUR(0xD2, 0xD4, 0xC8);
    const unsigned SILVER     = OP1F_COLOUR(0x9D, 0xA1, 0xA6);
    const unsigned SLATE      = OP1F_COLOUR(0x68, 0x73, 0x7D);
    const unsigned DARK_SLATE = OP1F_COLOUR(0x23, 0x2D, 0x36);

    constexpr int OX = 10;
    constexpr int OY = 8;
    constexpr int OW = 460;
    constexpr int OH = 208;

    paint_box(canvas, OX, OY, OW, OH, BLACK);
    paint_line(canvas, OX, OY, OX + OW - 1, OY, 1, CREAM);
    paint_line(canvas, OX, OY + OH - 1, OX + OW - 1, OY + OH - 1, 1, CREAM);
    paint_line(canvas, OX, OY, OX, OY + OH - 1, 1, CREAM);
    paint_line(canvas, OX + OW - 1, OY, OX + OW - 1, OY + OH - 1, 1, CREAM);

    op_font_34::paint_aa(canvas, OX + 12, OY + 8, title, CREAM, 12, 3, 1, paint_mask);

    const char* exit_txt = "HELP CLOSE";
    int ew = op_font_34::measure(exit_txt, 10, 2);
    op_font_34::paint_aa(canvas, OX + OW - 12 - ew, OY + 9, exit_txt, SLATE, 10, 2, 1, paint_mask);

    paint_line(canvas, OX + 10, OY + 26, OX + OW - 10, OY + 26, 1, DARK_SLATE);

    int max_rows = (num_rows > 8) ? 8 : num_rows;
    int step_y = (max_rows <= 6) ? 26 : ((max_rows == 7) ? 23 : 21);
    int y0 = OY + 35;
    for (int i = 0; i < max_rows; ++i) {
        int ry = y0 + i * step_y;
        if (rows[i].key_lbl && rows[i].key_lbl[0]) {
            op_font_34::paint_aa(canvas, OX + 12, ry, rows[i].key_lbl, rows[i].key_col, 10, 2, 1, paint_mask);
        }
        if (rows[i].desc && rows[i].desc[0]) {
            op_font_34::paint_aa(canvas, OX + 116, ry, rows[i].desc, SILVER, 10, 2, 1, paint_mask);
        }
    }
}

} // namespace op_help_overlay
