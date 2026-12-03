#pragma once
#include "gfxfont.h"
#include <cstdint>
namespace enjin2 {
/// A face: one GFXfont plus the line metrics text layout needs (ADR-0029).
/// y passed to text calls is the line's top; the baseline is y + ascent * size.
///
/// Two kinds (ADR-0043): a **pixel face** (bits 1: a glyph's bitmap is one bit
/// a pixel, MSB first) sets a Palette index on an indexed canvas; a **smooth
/// face** (bits 4: one coverage nibble a pixel, 0 no ink .. 15 full ink, high
/// nibble first) writes `role<<4 | coverage` on a coverage canvas
/// (coverage_canvas.hpp) and raises on an indexed one. Either way each glyph's
/// bitmap starts on a byte, and the layout (advances, line metrics) is the same.
struct Face {
    const char* name;      ///< the name Lua's gfx.setFont takes (pixel faces)
    const ::GFXfont* font; ///< glyphs U+0020..U+00FF; xAdvance 0 marks a missing one
    uint8_t ascent;        ///< line top to baseline, px at size 1
    uint8_t capHeight;     ///< cap height, px at size 1 (the tofu's height)
    uint8_t bits = 1;      ///< bits per pixel of the glyph bitmaps: 1 (pixel) or 4 (smooth)
};
}  // namespace enjin2
