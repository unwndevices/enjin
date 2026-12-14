// Smooth shapes on a coverage canvas (Tomodachi #713): see coverage_shapes.hpp.
//
// A shape is a rounded rectangle in pixel units ([x0, x1] x [y0, y1], corner
// radius r; a circle is a square one of radius half its side). It is convex,
// so a row's run of fully covered pixels is bounded by the shape's edge at the
// row's top and bottom, and only the pixels between that run and the row's
// widest extent need an area: the integral over the pixel's width of the
// shape's vertical extent clipped to the pixel's height. Straight edges are
// exact; a corner column integrates by the midpoint rule.

#include <enjin2/graphics/coverage_shapes.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace enjin2 {
namespace {

struct Shape {
    float x0, y0, x1, y1, r;
};

Shape shape(float x0, float y0, float x1, float y1, float r) {
    const float half = std::min(x1 - x0, y1 - y0) * 0.5f;
    return Shape{x0, y0, x1, y1, std::clamp(r, 0.0f, half > 0 ? half : 0.0f)};
}

bool empty(const Shape& s) { return s.x1 <= s.x0 || s.y1 <= s.y0; }

/// How far the edge stands in from the box's side at @p t along the other
/// axis, the shape spanning [lo, hi] on it: 0 between the corners, up to r.
float inset(const Shape& s, float t, float lo, float hi) {
    float d = 0;
    if (t < lo + s.r) d = lo + s.r - t;
    else if (t > hi - s.r) d = t - (hi - s.r);
    if (d <= 0) return 0;
    if (d >= s.r) return s.r;
    return s.r - std::sqrt(s.r * s.r - d * d);
}

/// One pixel row of a shape: [touch0, touch1) may hold ink, [full0, full1) is
/// fully covered (empty when full0 >= full1).
struct Row {
    int touch0 = 0, touch1 = 0, full0 = 0, full1 = 0;
};

Row row(const Shape& s, int py) {
    Row out;
    if (empty(s)) return out;
    const float ya = std::max(float(py), s.y0), yb = std::min(float(py + 1), s.y1);
    if (ya >= yb) return out;
    // The widest the shape gets in the row: at the row's edge nearer the
    // middle, or the box's width where the row meets the straight sides.
    const float wide = (yb > s.y0 + s.r && ya < s.y1 - s.r)
                           ? 0.0f
                           : std::min(inset(s, ya, s.y0, s.y1), inset(s, yb, s.y0, s.y1));
    out.touch0 = int(std::floor(s.x0 + wide));
    out.touch1 = int(std::ceil(s.x1 - wide));
    if (float(py) >= s.y0 && float(py + 1) <= s.y1) {
        // The narrowest: at the row's edge nearer a corner.
        const float narrow = std::max(inset(s, float(py), s.y0, s.y1), inset(s, float(py + 1), s.y0, s.y1));
        out.full0 = int(std::ceil(s.x0 + narrow));
        out.full1 = int(std::floor(s.x1 - narrow));
    }
    return out;
}

/// The shape's share of pixel (px, py), 0..1.
float area(const Shape& s, int px, int py) {
    const float xa = std::max(float(px), s.x0), xb = std::min(float(px + 1), s.x1);
    const float ya = std::max(float(py), s.y0), yb = std::min(float(py + 1), s.y1);
    if (xa >= xb || ya >= yb) return 0;
    // Between the corners, in either direction, the pixel meets only straight edges.
    if ((xa >= s.x0 + s.r && xb <= s.x1 - s.r) || (ya >= s.y0 + s.r && yb <= s.y1 - s.r))
        return (xb - xa) * (yb - ya);
    constexpr int kSteps = 16;
    const float step = (xb - xa) / kSteps;
    float sum = 0;
    for (int i = 0; i < kSteps; ++i) {
        const float in = inset(s, xa + (i + 0.5f) * step, s.x0, s.x1);
        const float top = std::max(float(py), s.y0 + in), bottom = std::min(float(py + 1), s.y1 - in);
        if (bottom > top) sum += bottom - top;
    }
    return sum * step;
}

uint8_t quantise(float a) {
    const int q = int(a * 15.0f + 0.5f);
    return uint8_t(std::clamp(q, 0, 15));
}

/// One pixel under @p ink at coverage @p a.
void compose(uint8_t& b, int a, CoverageInk ink) {
    if (a <= 0) return;
    const int had = b & 0x0F, role = b >> 4;
    if (ink.cut) {
        const int left = (had * (15 - a) + 7) / 15;
        b = left ? uint8_t(role << 4 | left) : 0;
        return;
    }
    if (a >= 15 || had == 0) {
        b = RoleCoverage(ink.role, uint8_t(a)).value;
        return;
    }
    // The union of the two shares; the role of the larger part of it.
    const int mine = 15 * a, theirs = had * (15 - a);
    const int u = std::min(15, (mine + theirs + 7) / 15);
    b = RoleCoverage(mine >= theirs ? ink.role : uint8_t(role), uint8_t(u)).value;
}

/// A run of fully covered pixels.
void run(uint8_t* p, int n, CoverageInk ink) {
    if (n > 0) std::memset(p, ink.cut ? 0 : RoleCoverage(ink.role, 15).value, size_t(n));
}

/// @p outer less @p inner (which lies inside it; empty for a fill).
void draw(CoverageCanvas& canvas, const Shape& outer, const Shape& inner, CoverageInk ink) {
    if (empty(outer)) return;
    const int w = canvas.getWidth(), h = canvas.getHeight();
    const int top = std::max(0, int(std::floor(outer.y0))), bottom = std::min(h, int(std::ceil(outer.y1)));
    uint8_t* bytes = canvas.bytes();
    for (int py = top; py < bottom; ++py) {
        const Row o = row(outer, py), in = row(inner, py);
        uint8_t* line = bytes + size_t(py) * w;
        const int end = std::min(w, o.touch1);
        for (int px = std::max(0, o.touch0); px < end; ++px) {
            if (px >= in.full0 && px < in.full1) {  // the hole
                px = in.full1 - 1;
                continue;
            }
            const bool innerMisses = px < in.touch0 || px >= in.touch1;
            if (px >= o.full0 && px < o.full1 && innerMisses) {
                // A run up to the end of the full span or the hole's edge.
                int stop = std::min(end, o.full1);
                if (in.touch0 < in.touch1 && in.touch0 > px) stop = std::min(stop, in.touch0);
                run(line + px, stop - px, ink);
                px = stop - 1;
                continue;
            }
            const float a = area(outer, px, py) - (innerMisses ? 0.0f : area(inner, px, py));
            compose(line[px], quantise(a), ink);
        }
    }
}

constexpr Shape kNothing{0, 0, 0, 0, 0};

}  // namespace

void fillRoundRect(CoverageCanvas& canvas, const Rect& r, int radius, CoverageInk ink) {
    draw(canvas, shape(r.x, r.y, float(r.x + r.width), float(r.y + r.height), float(radius)), kNothing, ink);
}

void fillCircle(CoverageCanvas& canvas, float cx, float cy, float radius, CoverageInk ink) {
    if (radius <= 0) return;
    draw(canvas, shape(cx - radius, cy - radius, cx + radius, cy + radius, radius), kNothing, ink);
}

void strokeRoundRect(CoverageCanvas& canvas, const Rect& r, int radius, int width, CoverageInk ink) {
    if (width <= 0) return;
    const Shape outer = shape(r.x, r.y, float(r.x + r.width), float(r.y + r.height), float(radius));
    const Shape inner = shape(outer.x0 + width, outer.y0 + width, outer.x1 - width, outer.y1 - width,
                              std::max(0.0f, outer.r - width));
    draw(canvas, outer, empty(inner) ? kNothing : inner, ink);
}

void CoverageCut::setPixel(int16_t x, int16_t y, RoleCoverage c) {
    if (target_.inBounds(x, y)) compose(target_.bytes()[y * target_.getWidth() + x], c.coverage(), CoverageInk::cutOut());
}

void CoverageCut::clear(RoleCoverage c) {
    fill(target_.getBounds(), c);
}

void CoverageCut::fill(const Rect& r, RoleCoverage c) {
    for (int y = r.y; y < r.y + r.height; ++y)
        for (int x = r.x; x < r.x + r.width; ++x) setPixel(int16_t(x), int16_t(y), c);
}

}  // namespace enjin2
