#ifndef ENJIN2_GRAPHICS_COVERAGE_SHAPES_HPP
#define ENJIN2_GRAPHICS_COVERAGE_SHAPES_HPP

// Smooth shapes on a coverage canvas (Tomodachi #713): a filled rounded
// rectangle (any radius, up to a pill), a filled circle and a rounded
// rectangle's outline, with anti-aliased edges. An edge pixel's coverage is the
// shape's share of the pixel's area, quantised to 0..15.
//
// A shape paints in a Palette role or cuts (CoverageInk). Painting over a
// pixel that holds ink composes the two coverages (the union of their shares);
// the pixel keeps one role, the one that contributes more to it, so a shape
// over the same role, or over black, comes out exact, and a shape's edge over
// another role's full ink takes that pixel when it covers half of it or more.
// Cutting takes the shape out of what is there: the pixel keeps its role at the
// coverage that is left (black on a role: a tab's name in its pill). Type cuts
// through a CoverageCut, the view a TextRenderer draws on.
//
// Shapes clip at the canvas's edges; any canvas size works.

#include "coverage_canvas.hpp"

#include <cstdint>

namespace enjin2 {

/// What a shape does to the pixels it covers: paint them in a role, or cut it
/// out of what they hold.
struct CoverageInk {
    uint8_t role = 0;
    bool cut = false;

    static constexpr CoverageInk paint(uint8_t role) { return CoverageInk{role, false}; }
    static constexpr CoverageInk cutOut() { return CoverageInk{0, true}; }
};

/// A filled rounded rectangle on @p r. @p radius is clamped to half the
/// shorter side: that half or more makes a pill, a square's makes a circle.
void fillRoundRect(CoverageCanvas& canvas, const Rect& r, int radius, CoverageInk ink);

/// A filled circle, its centre and radius in pixels; pixel (x, y) covers
/// [x, x+1) x [y, y+1), so a circle on (4, 4) of radius 4 fills an 8 px box.
void fillCircle(CoverageCanvas& canvas, float cx, float cy, float radius, CoverageInk ink);

/// A rounded rectangle's outline @p width px wide, inside @p r (the outer edge
/// is @p r's, as fillRoundRect draws it; the inner edge is @p width in, its
/// radius @p width less).
void strokeRoundRect(CoverageCanvas& canvas, const Rect& r, int radius, int width, CoverageInk ink);

/**
 * @brief A view of a coverage canvas where every write cuts: a pixel written at
 *        coverage c keeps its role at its coverage times (15 - c) / 15. Draw
 *        type through it (TextRenderer<RoleCoverage>) to cut the type out of
 *        the shape under it. It reads as empty, so each ink pixel cuts once
 *        (where two glyphs' edges meet, the pixel is cut by both).
 */
class CoverageCut : public ICanvas<RoleCoverage> {
public:
    explicit CoverageCut(CoverageCanvas& target) : target_(target) {}

    uint16_t getWidth() const override { return target_.getWidth(); }
    uint16_t getHeight() const override { return target_.getHeight(); }
    void setPixel(int16_t x, int16_t y, RoleCoverage c) override;
    RoleCoverage getPixel(int16_t, int16_t) const override { return RoleCoverage(); }
    void clear(RoleCoverage c = RoleCoverage()) override;
    void fill(const Rect& r, RoleCoverage c) override;
    void drawGlyphRow(int x, int y, const uint8_t* nibbles, int first, int count, uint8_t role) override;

private:
    CoverageCanvas& target_;
};

/// What is left of coverage @p had once @p cut (0..15) is taken out of it.
constexpr uint8_t coverageLeft(int had, int cut) { return static_cast<uint8_t>((had * (15 - cut) + 7) / 15); }

/// @p b less a cut of @p cut: its role at the coverage left, 0 when none is.
constexpr uint8_t cutByte(uint8_t b, int cut) {
    const uint8_t left = coverageLeft(b & 0x0F, cut);
    return left ? static_cast<uint8_t>((b & 0xF0) | left) : uint8_t(0);
}

}  // namespace enjin2

#endif  // ENJIN2_GRAPHICS_COVERAGE_SHAPES_HPP
