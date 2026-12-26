// Smooth shapes on a coverage canvas (Tomodachi #713): the Shell's pills, cards
// and dots, anti-aliased in a Palette role, with type and shapes cut out of
// them. An edge pixel's coverage is the shape's share of the pixel, 0..15;
// the expected shares below were measured outside this code (a 600x600-sample
// point-in-shape count per pixel) and rounded by hand.

#include <enjin2/graphics/coverage_canvas.hpp>
#include <enjin2/graphics/coverage_shapes.hpp>
#include <enjin2/graphics/faces/rubik19.h>
#include <enjin2/graphics/palette.hpp>
#include <enjin2/graphics/text_renderer.hpp>

#include <cstdio>
#include <vector>

using namespace enjin2;

static int passes = 0;
static int failures = 0;

#define ASSERT(cond, msg)                                                    \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);    \
            failures++;                                                      \
        } else {                                                             \
            passes++;                                                        \
        }                                                                    \
    } while (0)

/// A canvas over its own bytes, with guard bytes on both sides.
struct Board {
    static constexpr int kGuard = 64;
    int w, h;
    std::vector<uint8_t> mem;
    CoverageCanvas c;
    Board(int w_, int h_)
        : w(w_), h(h_), mem(size_t(w_) * h_ + 2 * kGuard, 0), c(mem.data() + kGuard, uint16_t(w_), uint16_t(h_)) {}
    uint8_t at(int x, int y) const { return mem[kGuard + size_t(y) * w + x]; }
    int cov(int x, int y) const { return at(x, y) & 0x0F; }
    int role(int x, int y) const { return at(x, y) >> 4; }
    bool guardsClean() const {
        for (int i = 0; i < kGuard; ++i)
            if (mem[i] || mem[mem.size() - 1 - i]) return false;
        return true;
    }
};

static uint8_t px(uint8_t role, int coverage) { return RoleCoverage(role, uint8_t(coverage)).value; }

static void test_pill_edges_on_the_panel() {
    printf("--- a pill on a panel-sized canvas: its round ends anti-aliased, its sides sharp ---\n");
    Board b(480, 480);
    // 60x20 at (100, 300): any radius of half the height or more is the pill.
    fillRoundRect(b.c, Rect(100, 300, 60, 20), 99, CoverageInk::paint(ROLE_ACCENT));
    ASSERT(b.at(130, 310) == px(ROLE_ACCENT, 15), "the middle is full, in the role");
    ASSERT(b.at(130, 300) == px(ROLE_ACCENT, 15) && b.at(130, 319) == px(ROLE_ACCENT, 15),
           "the flat top and bottom rows are full");
    ASSERT(b.at(130, 299) == 0 && b.at(130, 320) == 0, "nothing above or below");
    ASSERT(b.cov(101, 305) == 13 && b.cov(102, 303) == 9 && b.cov(104, 301) == 5 && b.cov(106, 300) == 5,
           "the left end's edge pixels hold the pill's share of them");
    ASSERT(b.cov(158, 305) == 13 && b.cov(157, 302) == 0, "the right end mirrors the left");
    ASSERT(b.cov(100, 310) == 15 && b.at(99, 310) == 0, "the end's widest pixel, nothing past it");
    ASSERT(b.role(104, 301) == ROLE_ACCENT, "an edge pixel is in the shape's role");
    ASSERT(b.guardsClean(), "nothing written outside the canvas");

    Board d(32, 32);
    fillCircle(d.c, 20, 20, 4, CoverageInk::paint(ROLE_TEXT));  // an 8 px dot, box 16..24
    ASSERT(d.cov(16, 18) == 10 && d.cov(16, 17) == 2 && d.cov(17, 17) == 14 && d.cov(16, 16) == 0,
           "a dot's edge pixels hold its share of them");
    ASSERT(d.cov(23, 21) == 10 && d.cov(22, 22) == 14 && d.at(20, 20) == px(ROLE_TEXT, 15),
           "the dot is symmetric and full in the middle");
}

static void test_outline() {
    printf("--- a rounded rectangle's outline: sides its width, corners anti-aliased, inside empty ---\n");
    Board b(64, 64);
    // 40x30 at (10, 10), radius 8, 2 px wide: the inner edge is (12, 12)-(48, 38), radius 6.
    strokeRoundRect(b.c, Rect(10, 10, 40, 30), 8, 2, CoverageInk::paint(ROLE_MUTED));
    ASSERT(b.at(30, 10) == px(ROLE_MUTED, 15) && b.at(30, 11) == px(ROLE_MUTED, 15) && b.at(30, 12) == 0,
           "the top side is two full rows");
    ASSERT(b.cov(10, 25) == 15 && b.cov(11, 25) == 15 && b.cov(12, 25) == 0 && b.cov(9, 25) == 0,
           "the left side is two full columns");
    ASSERT(b.cov(48, 25) == 15 && b.cov(49, 25) == 15 && b.cov(47, 25) == 0, "and the right side");
    ASSERT(b.cov(30, 25) == 0, "the inside stays empty");
    ASSERT(b.cov(12, 12) == 11 && b.cov(13, 13) == 13 && b.cov(15, 10) == 9 && b.cov(16, 10) == 13 &&
               b.cov(13, 14) == 3 && b.cov(10, 10) == 0,
           "a corner's pixels hold the outline's share: the outer arc's less the inner's");
    ASSERT(b.cov(47, 37) == 11, "the opposite corner mirrors it");
}

static void test_cut_out() {
    printf("--- type and shapes cut out of a shape: a pixel keeps its role at the coverage left ---\n");
    Board b(240, 80);
    const Rect pill(20, 20, 200, 40);
    fillRoundRect(b.c, pill, 20, CoverageInk::paint(ROLE_ACCENT));
    // A dot cut out of the pill's middle: box 76..84 x 36..44 (the dot of the
    // first test, moved by (60, 20)).
    fillCircle(b.c, 80, 40, 4, CoverageInk::cutOut());
    ASSERT(b.at(80, 40) == 0, "under the dot's middle nothing is left");
    ASSERT(b.at(76, 38) == px(ROLE_ACCENT, 5) && b.at(76, 37) == px(ROLE_ACCENT, 13) &&
               b.at(77, 37) == px(ROLE_ACCENT, 1),
           "the dot's edge leaves the pill its share less the dot's (15 - 10, 15 - 2, 15 - 14)");

    // The pill's own edge pixel cut: 9 (a pixel at (27, 24)) cut by 9 leaves 9 * 6 / 15 (3.6) = 4.
    const int edge = b.cov(27, 24);
    CoverageCut cut(b.c);
    cut.setPixel(27, 24, RoleCoverage(ROLE_TEXT, 9));
    ASSERT(edge == 9 && b.at(27, 24) == px(ROLE_ACCENT, 4),
           "a cut over the pill's edge keeps the pill's role at the coverage left");

    // A word cut out: every ink pixel of the word leaves 15 less its coverage.
    Board ink(240, 80);
    TextRenderer<RoleCoverage>(ink.c).setFont(faces::rubik19).setTextColor(ROLE_TEXT).draw("Pet", 120, 30,
                                                                                          TextAlign::Center);
    TextRenderer<RoleCoverage>(cut).setFont(faces::rubik19).draw("Pet", 120, 30, TextAlign::Center);
    bool left = true, some = false, partial = false;
    for (int y = 30; y < 60; ++y)
        for (int x = 90; x < 150; ++x) {
            const int g = ink.cov(x, y);
            if (!g) continue;
            some = true;
            partial |= g < 15;
            const uint8_t want = g == 15 ? 0 : px(ROLE_ACCENT, 15 - g);
            if (b.at(x, y) != want) left = false;
        }
    ASSERT(some && partial, "the word has full and edge pixels");
    ASSERT(left, "each of the word's pixels leaves the pill 15 less the word's coverage, in the pill's role");
}

static void test_shapes_over_ink() {
    printf("--- a shape over ink: the pixel keeps the role of the larger share ---\n");
    Board b(48, 48);
    fillRoundRect(b.c, Rect(0, 0, 48, 48), 12, CoverageInk::paint(ROLE_SURFACE));  // a card
    fillCircle(b.c, 20, 20, 4, CoverageInk::paint(ROLE_ACCENT));                     // a dot on it
    ASSERT(b.at(16, 18) == px(ROLE_ACCENT, 15) && b.at(17, 17) == px(ROLE_ACCENT, 15),
           "the dot's edge pixels it covers mostly are the dot's");
    ASSERT(b.at(16, 17) == px(ROLE_SURFACE, 15), "a pixel it covers a little stays the card's");
}

static void test_clip() {
    printf("--- shapes clip at the canvas's edges ---\n");
    Board b(64, 16);
    fillCircle(b.c, 64, 5, 4, CoverageInk::paint(ROLE_ACCENT));  // half off the right edge: box 60..68 x 1..9
    ASSERT(b.cov(60, 4) == 14 && b.cov(63, 5) == 15, "the part on the canvas is drawn");
    bool wrapped = false;
    for (int y = 0; y < 16; ++y) wrapped |= b.at(0, y) != 0 || b.at(1, y) != 0;
    ASSERT(!wrapped, "nothing wraps onto the next row's left");

    fillCircle(b.c, 0, 0, 10, CoverageInk::paint(ROLE_TEXT));  // a quarter of it at the top-left
    ASSERT(b.cov(0, 0) == 15 && b.cov(9, 3) == 5, "a circle on the corner keeps its share at the edge");

    fillRoundRect(b.c, Rect(-200, 20, 100, 30), 8, CoverageInk::paint(ROLE_TEXT));  // wholly off
    fillCircle(b.c, 30, -40, 6, CoverageInk::cutOut());
    ASSERT(b.guardsClean(), "nothing written outside the canvas");

    Board big(32, 16);
    fillRoundRect(big.c, Rect(-20, -20, 72, 56), 30, CoverageInk::paint(ROLE_MUTED));  // bigger than the canvas
    bool full = true;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 32; ++x) full &= big.at(x, y) == px(ROLE_MUTED, 15);
    ASSERT(full && big.guardsClean(), "a shape over the whole canvas fills it and stops at its edges");
}

static void test_corners_mirror_wherever_it_is_cut() {
    printf("--- a shape's corners mirror, and one half off the canvas has the corners it shows ---\n");
    Board whole(80, 60);
    fillRoundRect(whole.c, Rect(8, 6, 61, 45), 18, CoverageInk::paint(ROLE_ACCENT));
    bool mirrors = true;
    for (int y = 6; y < 51; ++y)
        for (int x = 8; x < 69; ++x) {
            const uint8_t b = whole.at(x, y);
            mirrors &= b == whole.at(76 - x, y) && b == whole.at(x, 56 - y);
        }
    ASSERT(mirrors, "left and right, top and bottom");
    bool same = true;
    for (int dx : {-40, 0, 45})
        for (int dy : {-30, 0, 33}) {
            Board cut(80, 60);
            fillRoundRect(cut.c, Rect(int16_t(8 + dx), int16_t(6 + dy), 61, 45), 18, CoverageInk::paint(ROLE_ACCENT));
            for (int y = 0; y < 60; ++y)
                for (int x = 0; x < 80; ++x) {
                    const int wx = x - dx, wy = y - dy;
                    const bool on = wx >= 0 && wx < 80 && wy >= 0 && wy < 60;
                    same &= cut.at(x, y) == (on ? whole.at(wx, wy) : 0);
                }
            same &= cut.guardsClean();
        }
    ASSERT(same, "moved over any edge, the part on the canvas is the same");
}

int main() {
    test_pill_edges_on_the_panel();
    test_outline();
    test_cut_out();
    test_shapes_over_ink();
    test_clip();
    test_corners_mirror_wherever_it_is_cut();
    printf("\ncoverage_shapes_test: %d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
