// The one text route (ADR-0029, Tomodachi #476): the rules every string on
// every host is drawn by.
//   * y is the top of the line; the baseline is y + ascent * size.
//   * A string's width is its advance.
//   * Text is UTF-8; a character the face lacks draws a tofu, logged once per
//     character and face.
//   * Overflow is one setting: wrap (at spaces; inside a word only when the
//     word is longer than the line) | clip | ellipsis, at the box's width or
//     the layer's edge.
//   * The state is sticky and lives on the canvas: one canvas's settings never
//     reach another.
//   * Two kinds of face, one layout (ADR-0043): a smooth face (4-bit coverage)
//     writes role<<4|coverage on a coverage canvas and raises on an indexed one.
//   * A page (text_layout.hpp, Tomodachi #728): running text in a width, light
//     markup in its faces, a height, and a window drawn at an offset.

#include <enjin2/graphics/canvas.hpp>
#include <enjin2/graphics/coverage_canvas.hpp>
#include <enjin2/graphics/faces/faces.hpp>
#include <enjin2/graphics/faces/rubik19.h>
#include <enjin2/graphics/faces/rubik22.h>
#include <enjin2/graphics/faces/rubik28.h>
#include <enjin2/graphics/faces/rubik28b.h>
#include <enjin2/graphics/faces/rubik28bi.h>
#include <enjin2/graphics/faces/rubik28i.h>
#include <enjin2/graphics/faces/rubik32.h>
#include <enjin2/graphics/faces/rubik46.h>
#include <enjin2/graphics/palette.hpp>
#include <enjin2/graphics/text_renderer.hpp>
#include <enjin2/graphics/text_layout.hpp>

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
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

static constexpr uint8_t kT = PALETTE_TRANSPARENT;
using Canvas = Canvas4<96, 48>;

struct Box {
    int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1;  // inclusive ink bounds
    int n = 0;
    bool empty() const { return n == 0; }
};

// The ink of colour @p c (any non-transparent when c == 255).
static Box ink(const Canvas& cv, uint8_t c = 255, int x0 = 0, int y0 = 0, int x1 = 96, int y1 = 48) {
    Box b;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const uint8_t v = cv.getPixel(int16_t(x), int16_t(y)).value;
            if (c == 255 ? v != kT : v == c) {
                b.n++;
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x > b.x1) b.x1 = x;
                if (y > b.y1) b.y1 = y;
            }
        }
    return b;
}

static bool same(const Canvas& a, const Canvas& b) {
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 96; ++x)
            if (a.getPixel(int16_t(x), int16_t(y)).value != b.getPixel(int16_t(x), int16_t(y)).value) return false;
    return true;
}

static Canvas blank() {
    Canvas c;
    c.clear(Pixel4(kT));
    return c;
}

static void test_y_is_the_top_of_the_line() {
    printf("--- y is the top of the line, in every face ---\n");
    for (const Face* f : faces::all) {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setFont(*f);
        t.draw("H", 2, 3);
        const Box b = ink(c);
        // H stands on the baseline: its lowest row is baseline - 1, its top is
        // cap height above it.
        ASSERT(b.y1 == 3 + f->ascent - 1, f->name);
        ASSERT(b.y0 == 3 + f->ascent - f->capHeight, f->name);
    }
    // At scale 2 everything doubles from the same top.
    Canvas c = blank();
    TextRenderer<Pixel4> t(c);
    t.setTextSize(2);
    t.draw("H", 0, 1);
    const Box b = ink(c);
    ASSERT(b.y1 == 1 + 2 * faces::monogram.ascent - 1, "scale 2 baseline");
    ASSERT(b.y0 == 1 + 2 * (faces::monogram.ascent - faces::monogram.capHeight), "scale 2 cap top");
}

static void test_width_is_the_advance() {
    printf("--- a string's width is its advance ---\n");
    Canvas c = blank();
    TextRenderer<Pixel4> t(c);
    ASSERT(t.width("Track 01") == 8 * 6, "monogram: 6 px a character, the last one's too");
    ASSERT(t.width("") == 0, "empty");
    ASSERT(t.width("ab\nabcd") == 4 * 6, "the widest line");
    t.setTextSize(3);
    ASSERT(t.width("ab") == 2 * 6 * 3, "times the size");
    t.setFont(faces::body);
    t.setTextSize(1);
    int sum = 0;
    for (char ch : std::string("Hello")) sum += text::advance(faces::body, uint8_t(ch));
    ASSERT(t.width("Hello") == sum, "body: the sum of the advances");
    ASSERT(text::width(faces::display, "Hi", 2) == 2 * (text::advance(faces::display, 'H') + text::advance(faces::display, 'i')),
           "the free function measures without a canvas");
}

static void test_default_face_is_monogram_in_the_text_role() {
    printf("--- a fresh canvas draws monogram in the text role ---\n");
    Canvas c = blank();
    TextRenderer<Pixel4> t(c);
    ASSERT(&t.face() == &faces::monogram, "monogram is the default face");
    t.draw("H", 0, 0);
    ASSERT(ink(c, ROLE_TEXT).n == ink(c).n && ink(c).n > 0, "every pixel in the text role");
    ASSERT(t.lineHeight() == faces::monogram.font->yAdvance, "the line height is the face's yAdvance");
}

static int g_logged = 0;
static uint32_t g_lastCp = 0;
static void countingLog(const Face&, uint32_t cp) {
    ++g_logged;
    g_lastCp = cp;
}

static void test_utf8_and_the_tofu() {
    printf("--- UTF-8 in; a missing character is a tofu, logged once ---\n");
    text::missingLog() = &countingLog;
    g_logged = 0;
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        // U+20AC (euro, 3 bytes) is in no face: one tofu one advance wide.
        ASSERT(t.width("\xE2\x82\xAC") == text::tofuAdvance(faces::monogram), "a 3-byte character is one tofu");
        ASSERT(t.width("a\xE2\x82\xAC" "b") == 3 * 6, "one character between two");
        t.draw("\xE2\x82\xAC", 0, 0);
        const Box b = ink(c);
        const int base = faces::monogram.ascent;
        ASSERT(b.x0 == 0 && b.x1 == text::tofuAdvance(faces::monogram) - 2, "the box is an advance wide, less a column");
        ASSERT(b.y1 == base - 1 && b.y0 == base - faces::monogram.capHeight, "the box is cap high, on the baseline");
        ASSERT(c.getPixel(2, int16_t(base - 3)).value == kT, "the box is hollow");
        ASSERT(g_logged == 1 && g_lastCp == 0x20AC, "logged on first draw");
        t.draw("\xE2\x82\xAC\xE2\x82\xAC", 0, 20);
        ASSERT(g_logged == 1, "not again for the same character and face");
        t.setFont(faces::body);
        t.draw("\xE2\x82\xAC", 0, 30);
        ASSERT(g_logged == 2, "once more for another face");
    }
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        ASSERT(t.width("\xFF") == text::tofuAdvance(faces::monogram), "a malformed byte is one tofu");
        ASSERT(t.width("\xC3") == text::tofuAdvance(faces::monogram), "a cut sequence is one tofu");
        size_t i = 0;
        ASSERT(text::decodeUtf8("\xC3\xA9", i) == 0xE9 && i == 2, "two bytes decode to U+00E9");
        i = 0;
        ASSERT(text::decodeUtf8("\xC0\x80", i) == 0xFFFD, "an overlong form is malformed");
    }
    text::missingLog() = &text::defaultMissingLog;
}

static void test_wrap_breaks_at_spaces() {
    printf("--- wrap: at spaces, inside a word only when it is longer than the line ---\n");
    const int lineH = faces::monogram.font->yAdvance;
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setTextWrap(TextOverflow::Wrap, 30);  // five monogram characters
        ASSERT(t.draw("aaa bbb", 0, 0) == 2, "two words that don't fit together: two lines");
        Canvas ref = blank();
        TextRenderer<Pixel4> r(ref);
        r.draw("aaa", 0, 0);
        r.draw("bbb", 0, lineH);
        ASSERT(same(c, ref), "each line starts at x, the space at the break dropped");
    }
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setTextWrap(TextOverflow::Wrap, 30);
        ASSERT(t.draw("abcdefgh", 0, 0) == 2, "a word longer than the line breaks inside it");
        Canvas ref = blank();
        TextRenderer<Pixel4> r(ref);
        r.draw("abcde", 0, 0);
        r.draw("fgh", 0, lineH);
        ASSERT(same(c, ref), "as much of the word as fits, then the rest");
    }
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setTextWrap(TextOverflow::Wrap, 30);
        ASSERT(t.draw("ab cdefghij", 0, 0) == 3, "a short word, then the long one alone");
    }
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        // No width: the box runs to the layer's edge (96 - 60 = 36 = six characters).
        ASSERT(t.draw("aaa bbb", 60, 0) == 2, "wraps at the layer's edge");
        ASSERT(t.draw("aa bbb", 60, 20) == 1, "a line that fits stays one");
    }
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        ASSERT(t.draw("a\nb\n\nc", 0, 0) == 4, "a newline starts a line, an empty one too");
    }
}

static void test_clip_and_ellipsis() {
    printf("--- clip cuts at the box; ellipsis cuts so that ... fits ---\n");
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setTextWrap(TextOverflow::Clip, 30);
        ASSERT(t.draw("abcdefgh", 10, 0) == 1, "one line");
        const Box b = ink(c);
        ASSERT(b.x1 < 40 && b.x0 >= 10, "nothing past the box's edge");
        ASSERT(!ink(c, 255, 0, 0, 96, 48).empty(), "the head is drawn");
    }
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setTextWrap(TextOverflow::Ellipsis, 30);
        t.draw("abcdefgh", 0, 0);
        Canvas ref = blank();
        TextRenderer<Pixel4> r(ref);
        r.draw("ab...", 0, 0);  // 2 characters + three dots = 5 advances = 30 px
        ASSERT(same(c, ref), "the longest head that leaves room for ...");
        Canvas c2 = blank();
        TextRenderer<Pixel4> t2(c2);
        t2.setTextWrap(TextOverflow::Ellipsis, 30);
        t2.draw("abcde", 0, 0);
        Canvas ref2 = blank();
        TextRenderer<Pixel4> r2(ref2);
        r2.draw("abcde", 0, 0);
        ASSERT(same(c2, ref2), "a line that fits is drawn whole");
    }
}

static void test_align() {
    printf("--- x is the left edge, centre or right edge ---\n");
    Canvas a = blank(), b = blank();
    TextRenderer<Pixel4>(a).draw("ab", 60, 0, TextAlign::Right);
    TextRenderer<Pixel4>(b).draw("ab", 48, 0);
    ASSERT(same(a, b), "right: the advance ends at x");
    Canvas c = blank(), d = blank();
    TextRenderer<Pixel4>(c).draw("ab", 48, 0, TextAlign::Center);
    TextRenderer<Pixel4>(d).draw("ab", 42, 0);
    ASSERT(same(c, d), "center: half the advance either side of x");
    Canvas e = blank();
    TextRenderer<Pixel4> t(e);
    t.setTextWrap(TextOverflow::Wrap, 30);
    ASSERT(t.draw("aa bb", 48, 0, TextAlign::Center) == 1 && t.draw("aaa bbb", 48, 20, TextAlign::Center) == 2,
           "a centred box is the width, centred on x");
}

static void test_state_is_sticky_and_per_canvas() {
    printf("--- the state is sticky, and each canvas has its own ---\n");
    Canvas a = blank(), b = blank();
    {
        TextRenderer<Pixel4> t(a);
        t.setFont(faces::display);
        t.setTextSize(2);
        t.setTextColor(ROLE_ACCENT);
        t.setTextWrap(TextOverflow::Clip, 20);
    }
    TextRenderer<Pixel4> again(a);
    ASSERT(&again.face() == &faces::display && again.textSize() == 2, "a later renderer sees the settings");
    ASSERT(a.text().overflow == TextOverflow::Clip && a.text().width == 20 && a.text().color == ROLE_ACCENT,
           "they live on the canvas");
    TextRenderer<Pixel4> other(b);
    ASSERT(&other.face() == &faces::monogram && other.textSize() == 1 && b.text().overflow == TextOverflow::Wrap,
           "another canvas keeps its defaults");
    again.reset();
    ASSERT(&again.face() == &faces::monogram && a.text().width == 0, "reset puts the defaults back");
}

static void test_clip_window_and_print() {
    printf("--- the clip window; print continues at the cursor ---\n");
    {
        Canvas c = blank();
        TextRenderer<Pixel4> t(c);
        t.setClip(3, 0, 6, 48);
        t.draw("HHHH", 0, 0);
        const Box b = ink(c);
        ASSERT(b.x0 >= 3 && b.x1 <= 8 && b.n > 0, "only inside the window");
        t.clearClip();
        t.draw("H", 40, 0);
        ASSERT(ink(c, 255, 40, 0, 50, 48).n > 0, "cleared, everywhere again");
    }
    {
        Canvas c = blank(), ref = blank();
        TextRenderer<Pixel4> t(c);
        t.setCursor(4, 2);
        t.print("ab");
        t.print("cd");
        TextRenderer<Pixel4>(ref).draw("abcd", 4, 2);
        ASSERT(same(c, ref), "print, print = one draw");
    }
}

static void test_outline_under_the_whole_line() {
    printf("--- the outline is drawn under the whole line, the fill over it ---\n");
    Canvas c = blank();
    TextRenderer<Pixel4> t(c);
    t.setOutline(true);
    t.draw("HH", 2, 2);
    Canvas fill = blank();
    TextRenderer<Pixel4>(fill).draw("HH", 2, 2);
    // Every fill pixel survives: the second H's outline never covers the first H.
    bool kept = true;
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 96; ++x)
            if (fill.getPixel(int16_t(x), int16_t(y)).value == ROLE_TEXT &&
                c.getPixel(int16_t(x), int16_t(y)).value != ROLE_TEXT)
                kept = false;
    ASSERT(kept, "no fill pixel lost to a neighbour's outline");
    ASSERT(ink(c, ROLE_BG).n > 0, "the outline is bg");
}

static void test_scope_and_cap_offset() {
    printf("--- TextScope starts at the defaults and puts the layer's state back ---\n");
    Canvas c = blank();
    TextRenderer<Pixel4>(c).setFont(faces::display).setTextSize(3).setTextWrap(TextOverflow::Clip, 9);
    {
        TextScope<Pixel4> scope(c);
        TextRenderer<Pixel4> t(c);
        ASSERT(&t.face() == &faces::monogram && t.textSize() == 1, "inside, the defaults");
        t.setFont(faces::body).setOutline(true);
    }
    ASSERT(c.text().face == &faces::display && c.text().size == 3 && c.text().width == 9 && !c.text().outline,
           "after, the layer's own state");
    ASSERT(text::capOffset(faces::monogram) == 4 && text::capOffset(faces::display, 2) == 10, "capOffset");
    TextRenderer<Pixel4> t(c);
    t.reset();
    ASSERT(t.topForCap(20) == 16, "topForCap = capTop - capOffset");
}

static void test_missing_log_stops_after_64() {
    printf("--- the missing-character log remembers 64 pairs, then goes quiet ---\n");
    text::missingLog() = &countingLog;
    g_logged = 0;
    Canvas c = blank();
    TextRenderer<Pixel4> t(c);
    t.setTextWrap(TextOverflow::Clip, 1);
    char buf[8];
    for (uint32_t cp = 0x3041; cp < 0x3041 + 80; ++cp) {  // hiragana: in no face
        buf[0] = char(0xE0 | (cp >> 12)); buf[1] = char(0x80 | ((cp >> 6) & 0x3F)); buf[2] = char(0x80 | (cp & 0x3F)); buf[3] = 0;
        t.draw(buf, 0, 0);
        t.draw(buf, 0, 0);
    }
    ASSERT(g_logged <= 64, "never more than 64 lines, however many frames draw them");
    text::missingLog() = &text::defaultMissingLog;
}

static void test_line_width_under_the_rule() {
    printf("--- lineWidth: the advance a line is drawn at, after the ellipsis ---\n");
    Canvas c = blank();
    TextRenderer<Pixel4> t(c);
    ASSERT(t.lineWidth("abcdefgh") == 48, "wrap: the whole advance");
    t.setTextWrap(TextOverflow::Ellipsis, 30);
    ASSERT(t.lineWidth("abcdefgh") == 30, "ellipsis: 'ab...' is 5 advances");
    ASSERT(t.lineWidth("abcde") == 30, "a line that fits is its own width");
    ASSERT(t.lineWidth("ab  cdefgh") == 30 && text::ellipsisHead(faces::monogram, 1, "ab  cdefgh", 30) == "ab",
           "the head drops its trailing spaces");
    t.setTextWrap(TextOverflow::Clip, 30);
    ASSERT(t.lineWidth("abcdefgh") == 48, "clip: the whole advance, cut when drawn");
}

// ---- smooth faces (ADR-0043) -------------------------------------------------
// One glyph table's metrics, two depths: kPix (1 bit, every ink pixel set) and
// kSmooth (4-bit coverage, every ink pixel nonzero). U+0020..U+0042:
//   ' ' advance 3, no ink;  '.' 1x1;  '?' 2x3 (the tofu's advance);
//   'A' 4x4, coverage 1..14,15,15 row by row;  'B' 2x2 at xOffset -1, so its
//   left column lands on A's right one in "AB": coverage 14 3 / 2 9.
static const uint8_t kPixBits[] = {0x80, 0xFC, 0xFF, 0xFF, 0xF0};
static const uint8_t kSmoothBits[] = {0xF0,                                            // '.'
                                      0xFF, 0xFF, 0xFF,                                // '?'
                                      0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xFF,  // 'A'
                                      0xE3, 0x29};                                     // 'B'
static GFXglyph kTwinGlyphs[2][0x43 - 0x20];
static GFXfont kPixFont, kSmoothFont;
static Face kPix{"pix", &kPixFont, 5, 4, 1};
static Face kSmooth{"smooth", &kSmoothFont, 5, 4, 4};

static void buildTwins() {
    struct G { uint32_t cp; uint16_t pixOff, smoothOff; uint8_t w, h, adv; int8_t xo, yo; };
    const G gs[] = {{' ', 0, 0, 0, 0, 3, 0, 0},     {'.', 0, 0, 1, 1, 2, 0, -1},
                    {'?', 1, 1, 2, 3, 3, 0, -3},    {'A', 2, 4, 4, 4, 5, 0, -4},
                    {'B', 4, 12, 2, 2, 2, -1, -2}};
    for (const G& g : gs) {
        kTwinGlyphs[0][g.cp - 0x20] = {g.pixOff, g.w, g.h, g.adv, g.xo, g.yo};
        kTwinGlyphs[1][g.cp - 0x20] = {g.smoothOff, g.w, g.h, g.adv, g.xo, g.yo};
    }
    kPixFont = {const_cast<uint8_t*>(kPixBits), kTwinGlyphs[0], 0x20, 0x42, 7};
    kSmoothFont = {const_cast<uint8_t*>(kSmoothBits), kTwinGlyphs[1], 0x20, 0x42, 7};
}

struct Bar {
    uint8_t bytes[96 * 48] = {};
    CoverageCanvas c{bytes, 96, 48};
    uint8_t at(int x, int y) const { return bytes[y * 96 + x]; }
};

static void test_smooth_glyph_lands_as_role_and_coverage() {
    printf("--- a smooth glyph writes role<<4|coverage, the more covered pixel staying ---\n");
    Bar b;
    TextRenderer<RoleCoverage> t(b.c);
    t.setFont(kSmooth).setTextColor(ROLE_ACCENT);
    t.draw("A", 10, 20);  // baseline 25: A's rows are y 21..24
    ASSERT(b.at(10, 21) == 0x41 && b.at(13, 21) == 0x44, "A's first row: coverage 1 and 4, in the accent role");
    ASSERT(b.at(11, 22) == 0x46 && b.at(12, 23) == 0x4B, "a row that starts mid-byte reads its nibbles in order");
    ASSERT(b.at(13, 24) == 0x4F, "full coverage is 15");
    ASSERT(b.at(10, 20) == 0 && b.at(14, 21) == 0 && b.at(10, 25) == 0, "nothing outside the ink box");

    Bar ab;
    TextRenderer<RoleCoverage>(ab.c).setFont(kSmooth).setTextColor(ROLE_TEXT).draw("AB", 0, 0);
    // Baseline 5: A's rows are y 1..4, x 0..3; B's pen is 5, its columns x 4..5, rows y 3..4.
    ASSERT(ab.at(4, 3) == 0x3E && ab.at(5, 3) == 0x33 && ab.at(5, 4) == 0x39, "B's own pixels");
    Bar ov;
    kTwinGlyphs[1]['B' - 0x20].xOffset = -2;  // B's left column on A's right one
    TextRenderer<RoleCoverage>(ov.c).setFont(kSmooth).setTextColor(ROLE_TEXT).draw("AB", 0, 0);
    kTwinGlyphs[1]['B' - 0x20].xOffset = -1;
    ASSERT(ov.at(3, 3) == 0x3E, "B's 14 over A's 12: the 14 stays");
    ASSERT(ov.at(3, 4) == 0x3F, "B's 2 over A's 15: the 15 stays");

    Bar px;
    TextRenderer<RoleCoverage>(px.c).setFont(kPix).setTextColor(ROLE_MUTED).draw("A", 0, 0);
    ASSERT(px.at(0, 1) == 0x2F && px.at(3, 4) == 0x2F, "a pixel face on a coverage canvas writes full coverage");
}

/// A view that has only getPixel and setPixel: smooth type on it is written a
/// pixel at a time.
struct ByPixel : ICanvas<RoleCoverage> {
    CoverageCanvas& c;
    explicit ByPixel(CoverageCanvas& to) : c(to) {}
    uint16_t getWidth() const override { return c.getWidth(); }
    uint16_t getHeight() const override { return c.getHeight(); }
    void setPixel(int16_t x, int16_t y, RoleCoverage v) override { c.setPixel(x, y, v); }
    RoleCoverage getPixel(int16_t x, int16_t y) const override { return c.getPixel(x, y); }
    void clear(RoleCoverage v) override { c.clear(v); }
    void fill(const Rect& r, RoleCoverage v) override { c.fill(r, v); }
};

static void test_smooth_type_cut_at_an_edge_is_the_whole_cut() {
    printf("--- smooth type over ink, cut anywhere: the whole line's pixels inside, none outside ---\n");
    const auto& f = faces::rubik19;
    const auto draw = [&](ICanvas<RoleCoverage>& on, int x, int y, bool outline) {
        TextRenderer<RoleCoverage> t(on);
        t.setFont(f).setTextColor(ROLE_TEXT).setOutline(outline, ROLE_SURFACE).draw("(jW) fy", x, y);
    };
    const auto ground = [](Bar& b) {
        for (int i = 0; i < 96 * 48; ++i) b.bytes[i] = static_cast<uint8_t>(ROLE_ACCENT << 4 | (i * 7 % 16));
    };
    int bad = 0, inked = 0;
    for (int outline = 0; outline < 2; ++outline)
        for (int x = -30; x < 90; x += 3)
            for (int y = -20; y < 44; y += 5) {
                Bar rows, pixels, under;
                ground(rows), ground(pixels), ground(under);
                ByPixel view(pixels.c);
                draw(rows.c, x, y, outline);
                draw(view, x, y, outline);
                bad += std::memcmp(rows.bytes, pixels.bytes, sizeof rows.bytes) != 0;
                inked += std::memcmp(rows.bytes, under.bytes, sizeof rows.bytes) != 0;
                // The same line through a clip window: what is in it, as above.
                Bar clipped;
                ground(clipped);
                TextRenderer<RoleCoverage>(clipped.c).setClip(11, 9, 38, 20);
                draw(clipped.c, x, y, outline);
                for (int py = 0; py < 48; ++py)
                    for (int px = 0; px < 96; ++px) {
                        const bool in = px >= 11 && px < 49 && py >= 9 && py < 29;
                        bad += clipped.at(px, py) != (in ? rows : under).at(px, py);
                    }
            }
    ASSERT(inked > 100, "most of the places put ink on the canvas");
    ASSERT(bad == 0, "written a row at a time as a pixel at a time, and cut where it is told");
}

static void test_both_depths_share_one_layout() {
    printf("--- a pixel face and a smooth face with one glyph table lay out alike ---\n");
    struct Case { const char* s; TextOverflow o; int16_t w; int x; TextAlign a; uint8_t size; };
    const Case cases[] = {
        {"AB A.AB AAAA", TextOverflow::Wrap, 16, 2, TextAlign::Left, 1},
        {"ABABABAB", TextOverflow::Ellipsis, 20, 90, TextAlign::Right, 1},
        {"A\xC3\xA9 B\nAA", TextOverflow::Clip, 0, 48, TextAlign::Center, 2},  // é is a tofu
    };
    for (const Case& k : cases) {
        Canvas idx = blank();
        Bar cov;
        TextRenderer<Pixel4> ti(idx);
        TextRenderer<RoleCoverage> tc(cov.c);
        ti.setFont(kPix).setTextSize(k.size).setTextWrap(k.o, k.w);
        tc.setFont(kSmooth).setTextSize(k.size).setTextWrap(k.o, k.w);
        ASSERT(ti.width(k.s) == tc.width(k.s) && ti.lineHeight() == tc.lineHeight() && ti.ascent() == tc.ascent(),
               "width, line height and ascent agree");
        const int li = ti.draw(k.s, k.x, 3, k.a), lc = tc.draw(k.s, k.x, 3, k.a);
        ASSERT(li == lc && li > 0, "the same lines");
        ASSERT(idx.text().cursorX == cov.c.text().cursorX && idx.text().cursorY == cov.c.text().cursorY,
               "the cursor ends at the same place");
        bool sameInk = true;
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 96; ++x)
                if ((idx.getPixel(int16_t(x), int16_t(y)).value != kT) != (cov.at(x, y) != 0)) sameInk = false;
        ASSERT(sameInk, k.s);
    }
}

static void test_smooth_face_on_an_indexed_canvas_raises() {
    printf("--- a smooth face on an indexed canvas raises ---\n");
    const auto raises = [](auto&& fn) {
        try { fn(); } catch (const std::invalid_argument&) { return true; }
        return false;
    };
    Canvas c = blank();
    ASSERT(raises([&] { TextRenderer<Pixel4>(c).setFont(kSmooth); }), "setFont on a Canvas4");
    Canvas8<16, 16> c8;
    ASSERT(raises([&] { TextRenderer<uint8_t>(c8).setFont(kSmooth); }), "setFont on a Canvas8");
    c.text().face = &kSmooth;  // the state set behind the renderer's back
    ASSERT(raises([&] { TextRenderer<Pixel4>(c).draw("A", 0, 0); }), "draw");
    ASSERT(ink(c).empty(), "and draws nothing");
    Bar b;
    Face two = kSmooth;
    two.bits = 2;
    ASSERT(raises([&] { TextRenderer<RoleCoverage>(b.c).setFont(two); }), "a face is 1 or 4 bits, on any canvas");
    ASSERT(!raises([&] { TextRenderer<RoleCoverage>(b.c).setFont(kSmooth).draw("A", 0, 0); }),
           "a smooth face on a coverage canvas draws");
}

static void test_the_rubik_faces_have_ascii_and_latin1() {
    printf("--- the bar's and the Shell's Rubik faces draw printable ASCII and Latin-1 (Tomodachi #695, #716) ---\n");
    // Runs before anything fills reportMissing's 64 slots, so a missing glyph is logged.
    text::missingLog() = &countingLog;
    g_logged = 0;
    for (const Face* f : {&faces::rubik19, &faces::rubik22, &faces::rubik28, &faces::rubik28b, &faces::rubik28i,
                          &faces::rubik28bi, &faces::rubik32, &faces::rubik46}) {
        for (uint32_t cp = 0x20; cp <= 0xFF; ++cp) {
            if (cp > 0x7E && cp < 0xA0) continue;  // DEL and the C1 controls: no characters
            if (cp == 0xAD) continue;              // the soft hyphen: invisible, no glyph
            char s[3] = {};
            if (cp < 0x80) {
                s[0] = char(cp);
            } else {
                s[0] = char(0xC0 | (cp >> 6));
                s[1] = char(0x80 | (cp & 0x3F));
            }
            Bar b;
            TextRenderer<RoleCoverage>(b.c).setFont(*f).draw(s, 0, 0);
        }
    }
    ASSERT(g_logged == 0, "no tofu in any face");
    text::missingLog() = &text::defaultMissingLog;
}

// ---- a page: wrapped, styled text (Tomodachi #728) ---------------------------
// The twin smooth face: ' ' 3, 'A' 5, 'B' 2 wide, lines 7 apart, ascent 5. kWide
// is it with a 10-wide 'A' (a bold whose advances differ); kItalic is it again
// under another name (a face only told apart by which it is).
static GFXglyph kWideGlyphs[0x43 - 0x20];
static GFXfont kWideFont;
static Face kWide{"wide", &kWideFont, 5, 4, 4};
static Face kItalic{"italic", &kSmoothFont, 5, 4, 4};

static void buildWide() {
    for (int i = 0; i < 0x43 - 0x20; ++i) kWideGlyphs[i] = kTwinGlyphs[1][i];
    kWideGlyphs['A' - 0x20].xAdvance = 10;
    kWideFont = kSmoothFont;
    kWideFont.glyph = kWideGlyphs;
}

static std::vector<std::string> pageLines(const TextLayout& l) {
    std::vector<std::string> v;
    for (size_t i = 0; i < l.lineCount(); ++i) v.emplace_back(l.lineText(i));
    return v;
}

static void test_a_page_breaks_at_words_and_paragraphs() {
    printf("--- a page breaks at words, a blank line starts a paragraph, a long word breaks ---\n");
    const TextFaces f{&kSmooth};
    TextLayout l(f, "AA AA AAAAAA\n\nBB", 16);
    ASSERT((pageLines(l) == std::vector<std::string>{"AA", "AA", "AAA", "AAA", "BB"}),
           "AA|AA at the space, the 30-wide word in 15s, the paragraph on its own line");
    ASSERT(l.line(1).top == 7 && l.line(3).top == 21 && l.line(4).top == 31,
           "lines 7 apart, the paragraph half a line further");
    ASSERT(l.height() == 38, "the height runs to the last line's bottom");

    ASSERT((pageLines(TextLayout(f, "AA AA", 23)) == std::vector<std::string>{"AA AA"}), "23 wide fits in 23");
    ASSERT((pageLines(TextLayout(f, "AA AA", 22)) == std::vector<std::string>{"AA", "AA"}), "but not in 22");
    ASSERT((pageLines(TextLayout(f, "AA\nAA", 100)) == std::vector<std::string>{"AA AA"}),
           "a single newline is a space");
    const TextLayout gap(f, "AA\n  \r\nAA", 100);
    ASSERT(gap.lineCount() == 2 && gap.line(1).top == 10, "a line of spaces is blank");
    ASSERT(TextLayout(f, "", 100).height() == 0 && TextLayout(f, "\n\n", 100).lineCount() == 0, "no text, no height");
    TextFaces pitch = f;
    pitch.lineHeight = 9;
    pitch.paragraphGap = 0;
    const TextLayout p(pitch, "AA AA\n\nAA", 13);
    ASSERT(p.line(1).top == 9 && p.line(2).top == 18 && p.height() == 27, "a set pitch and gap");
}

static void test_a_styled_run_takes_its_face() {
    printf("--- # heading, *italic* and **bold** take their faces; anything else is as written ---\n");
    const TextFaces f{&kSmooth, &kItalic, &kWide};
    const TextLayout l(f, "A **A** *A*", 100);
    ASSERT(l.lineCount() == 1 && l.lineText(0) == "A A A", "the markup is gone");
    struct Want { const char* text; const Face* face; int x; };
    const Want want[] = {{"A ", &kSmooth, 0}, {"A", &kWide, 8}, {" ", &kSmooth, 18}, {"A", &kItalic, 21}};
    bool runs = l.spanCount(0) == 4;
    for (size_t k = 0; runs && k < 4; ++k) {
        const TextLayout::Span& s = l.span(0, k);
        runs = l.spanText(s) == want[k].text && s.face == want[k].face && s.x == want[k].x;
    }
    ASSERT(runs, "regular, bold at 8, regular at 18 (bold's A is 10 wide), italic at 21");

    ASSERT((pageLines(TextLayout(f, "A A **A**", 24)) == std::vector<std::string>{"A A", "A"}),
           "the bold A's 10 px push it to the next line");
    ASSERT(TextLayout(f, "A A A", 24).lineCount() == 1, "where a regular one fits");

    for (const char* s : {"A * B", "**A", "A** B", "* A*", "*A *", "#A", "## A", " # A"}) {
        const TextLayout w(f, s, 1000);
        ASSERT(w.lineText(0) == std::string_view(s).substr(s[0] == ' ' ? 1 : 0) && w.spanCount(0) == 1 &&
                   w.span(0, 0).face == &kSmooth,
               s);
    }

    const TextLayout h(f, "# A*B*\nA", 100);
    ASSERT(h.lineCount() == 2 && h.lineText(0) == "A*B*" && h.span(0, 0).face == &kWide && h.spanCount(0) == 1,
           "a heading: its line in the heading face (the bold one by default), stars as written");
    ASSERT(h.lineText(1) == "A" && h.line(1).top == 10, "the next line is a paragraph of its own");
    TextFaces hf = f;
    hf.heading = &kItalic;
    ASSERT(TextLayout(hf, "# A", 100).span(0, 0).face == &kItalic, "a heading face of its own");
}

static void test_a_page_built_up_of_plain_paragraphs() {
    printf("--- append(): plain paragraphs, each in its face, pitch and gap; no markup is read ---\n");
    TextLayout l;
    l.reset(13);
    l.append(kSmooth, "AA AA", 11, 6);
    l.append(kPix, "*A* #A", 0, 3);
    l.append(kPix, "", 9, 9);
    ASSERT((pageLines(l) == std::vector<std::string>{"AA", "AA", "*A*", "#A"}), "broken in 13, as written");
    ASSERT(l.line(0).top == 0 && l.line(1).top == 11 && l.line(2).top == 25 && l.line(3).top == 32 && l.height() == 39,
           "no gap above the first, none for the empty one; a pitch of its own, else the face's");
    ASSERT(l.span(0, 0).face == &kSmooth && l.span(2, 0).face == &kPix, "each in its face");
    ASSERT(l.line(0).ascent == 7 && l.line(2).ascent == 5, "the capitals centred in the pitch");
    l.reset(100);
    ASSERT(l.lineCount() == 0 && l.height() == 0 && l.text().empty(), "reset empties it");
}

static void test_a_window_of_the_page() {
    printf("--- a window of the page is drawn at an offset, in its rows only ---\n");
    const TextLayout l(TextFaces{&kSmooth}, "AA AA AA AA", 13);  // four lines, tops 0 7 14 21
    ASSERT(l.height() == 28, "four lines of 7");
    ASSERT(l.firstLineAt(0) == 0 && l.firstLineAt(6) == 0 && l.firstLineAt(7) == 1 && l.firstLineAt(9) == 1 &&
               l.firstLineAt(27) == 3 && l.firstLineAt(28) == 4,
           "a window's first line is the first one with a row in it");

    Bar b;
    TextRenderer<RoleCoverage> t(b.c);
    t.setFont(kPix).setTextColor(ROLE_MUTED).setTextWrap(TextOverflow::Ellipsis, 40);
    const TextState before = b.c.text();
    l.draw(b.c, 1, 5, 9, 10, ROLE_ACCENT);  // layout rows 9..18 at canvas rows 5..14
    // Line 1's top lands at 3: A's rows 4..7, its first row (coverage 1..4) cut.
    // Line 2's top lands at 10: A's rows 11..14, whole.
    ASSERT(b.at(1, 4) == 0 && b.at(1, 5) == 0x45 && b.at(1, 7) == 0x4D, "line 1 from its second row, at x 1");
    ASSERT(b.at(1, 11) == 0x41 && b.at(4, 14) == 0x4F && b.at(9, 14) == 0x4F, "line 2 whole, its two As");
    bool outside = true;
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 96; ++x)
            if (b.at(x, y) && (y < 5 || y >= 15 || (y >= 8 && y < 11))) outside = false;
    ASSERT(outside, "no ink outside the window, nor between the lines");
    ASSERT(b.c.text().face == before.face && b.c.text().width == 40 && b.c.text().color == ROLE_MUTED &&
               b.c.text().clipY1 == before.clipY1,
           "the canvas's text state is as it was");

    Bar clipped;
    TextRenderer<RoleCoverage>(clipped.c).setClip(0, 0, 96, 13);
    l.draw(clipped.c, 1, 5, 9, 10, ROLE_ACCENT);
    ASSERT(clipped.at(1, 12) == 0x45 && clipped.at(1, 13) == 0, "inside the canvas's own clip window too");
}

static void test_the_manual_mock_breaks_as_drawn() {
    printf("--- the Manual mock's page breaks where the mock does (Tomodachi #712, menu-manual) ---\n");
    // The mock: rubik 28, 351 px wide, the title words bold italic.
    const TextFaces f{&faces::rubik28, &faces::rubik28i, &faces::rubik28bi};
    const TextLayout l(f,
                       "**Medarot** Parts Collection was released for Game Boy in 1998. The main character is in a "
                       "setting that appears to be a dream. Contains all parts from **Medarot**",
                       351);
    ASSERT((pageLines(l) == std::vector<std::string>{"Medarot Parts Collection", "was released for Game",
                                                     "Boy in 1998. The main", "character is in a setting",
                                                     "that appears to be a", "dream. Contains all parts",
                                                     "from Medarot"}),
           "seven lines, as in the mock");
    ASSERT(l.span(0, 0).face == &faces::rubik28bi && l.spanText(l.span(0, 0)) == "Medarot" &&
               l.span(6, 1).face == &faces::rubik28bi,
           "Medarot in the bold face, both times");
    ASSERT(l.height() == 7 * text::lineHeight(faces::rubik28), "seven lines of the body face");
}

int main() {
    buildTwins();
    buildWide();
    test_the_rubik_faces_have_ascii_and_latin1();
    test_smooth_glyph_lands_as_role_and_coverage();
    test_smooth_type_cut_at_an_edge_is_the_whole_cut();
    test_both_depths_share_one_layout();
    test_smooth_face_on_an_indexed_canvas_raises();
    test_line_width_under_the_rule();
    test_y_is_the_top_of_the_line();
    test_width_is_the_advance();
    test_default_face_is_monogram_in_the_text_role();
    test_utf8_and_the_tofu();
    test_wrap_breaks_at_spaces();
    test_clip_and_ellipsis();
    test_align();
    test_state_is_sticky_and_per_canvas();
    test_clip_window_and_print();
    test_outline_under_the_whole_line();
    test_scope_and_cap_offset();
    test_missing_log_stops_after_64();
    test_a_page_breaks_at_words_and_paragraphs();
    test_a_styled_run_takes_its_face();
    test_a_page_built_up_of_plain_paragraphs();
    test_a_window_of_the_page();
    test_the_manual_mock_breaks_as_drawn();
    printf("\ntext_renderer_test: %d passed, %d failed\n", passes, failures);
    return failures ? 1 : 0;
}
