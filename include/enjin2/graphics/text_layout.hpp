#ifndef ENJIN2_GRAPHICS_TEXT_LAYOUT_HPP
#define ENJIN2_GRAPHICS_TEXT_LAYOUT_HPP

// A page of running text (Tomodachi #728, map #712: the Manual): laid out once
// in a width, drawn a window at a time for scrolling. TextRenderer draws each
// run (text_renderer.hpp), so a page follows the one text route's rules: y is a
// line's top, a width is an advance, a missing character is a tofu.
//
// The source is light markup, everything else shown as written:
//   - A blank line ends a paragraph; a single newline inside one is a space.
//   - `# ` at the start of a line makes that line a heading, a paragraph of
//     its own in the heading face (no emphasis inside it).
//   - `**bold**` and `*italic*` in the bold and italic faces. A delimiter
//     opens only before a non-space and with its closer later in the
//     paragraph, and closes only after a non-space: `2 * 3`, a lone `**` and
//     `#tag` stay as written.
// Lines break at spaces, the spaces at a break dropped; a word wider than the
// width breaks inside it. A styled run's advances are its own face's, so a
// bold word can push the line's break.
//
// A page with no markup in it (a licence, credits) is built up instead, a
// paragraph at a time: reset(width), then append(face, text, pitch, gap) for
// each one, every character as written, the face, the pitch and the space
// above it the caller's. A long page can be laid out over several frames so.

#include "canvas.hpp"
#include "face.hpp"
#include "text_renderer.hpp"
#include "text_state.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace enjin2 {

/// The faces and the spacing a page is set in.
struct TextFaces {
    const Face* regular = nullptr;  ///< the body; nullptr: monogram
    const Face* italic = nullptr;   ///< *italic*; nullptr: the regular face
    const Face* bold = nullptr;     ///< **bold** (wins over italic inside it); nullptr: the regular face
    const Face* heading = nullptr;  ///< # heading; nullptr: the bold face
    int lineHeight = 0;             ///< a body line's pitch; 0: the regular face's line height
    int paragraphGap = -1;          ///< extra space between paragraphs; < 0: half a body line
};

class TextLayout {
public:
    /// A run of one face on a line: bytes [start, end) of text(), its pen at x
    /// from the layout's left edge.
    struct Span {
        uint32_t start, end;
        const Face* face;
        int x;
    };
    /// One line: its top and pitch in the layout, its baseline at top + ascent,
    /// bytes [start, end) of text(), spans [firstSpan, endSpan).
    struct Line {
        int top, height, ascent;
        uint32_t start, end;
        uint32_t firstSpan, endSpan;
    };

    TextLayout() = default;
    TextLayout(const TextFaces& faces, std::string_view markup, int width) { set(faces, markup, width); }

    /// Lay @p markup out in @p width (px); the old layout goes.
    void set(const TextFaces& faces, std::string_view markup, int width) {
        faces_ = faces;
        if (!faces_.regular) faces_.regular = &faces::monogram;
        if (!faces_.italic) faces_.italic = faces_.regular;
        if (!faces_.bold) faces_.bold = faces_.regular;
        if (!faces_.heading) faces_.heading = faces_.bold;
        reset(width);

        std::string para;
        bool open = false;
        const auto flush = [&] {
            if (open) paragraph(para, false);
            para.clear();
            open = false;
        };
        size_t at = 0;
        while (at <= markup.size()) {
            size_t nl = markup.find('\n', at);
            if (nl == std::string_view::npos) nl = markup.size();
            std::string line;
            for (char c : markup.substr(at, nl - at))
                if (c != '\r') line += c;
            if (line.find_first_not_of(' ') == std::string::npos) {
                flush();
            } else if (line.compare(0, 2, "# ") == 0) {
                flush();
                paragraph(std::string_view(line).substr(2), true);
            } else {
                if (open) para += ' ';
                para += line;
                open = true;
            }
            at = nl + 1;
        }
        flush();
    }

    /// An empty page @p width px wide, for append().
    void reset(int width) {
        width_ = width;
        text_.clear();
        lines_.clear();
        spans_.clear();
        height_ = 0;
    }

    /// Add @p plain, one paragraph with no markup read in it, under what is
    /// there: in @p face, @p pitch px a line (0: the face's line height) with
    /// the capitals centred in it, so faces of two sizes at one pitch keep an
    /// even rhythm; @p gap px above it, none above the page's first line. No
    /// line for an empty text.
    void append(const Face& face, std::string_view plain, int pitch = 0, int gap = 0) {
        if (pitch <= 0) pitch = text::lineHeight(face);
        std::vector<Cell> cells;
        cells.reserve(plain.size());
        for (size_t i = 0; i < plain.size();) cell(plain, i, &face, cells);
        breakLines(cells, pitch, (pitch - face.capHeight) / 2 + face.capHeight, gap);
    }

    int width() const { return width_; }
    /// From the first line's top to the last line's bottom; 0 for no text.
    int height() const { return height_; }

    size_t lineCount() const { return lines_.size(); }
    const Line& line(size_t i) const { return lines_[i]; }
    /// The line's text as drawn: markup gone, no spaces at its ends.
    std::string_view lineText(size_t i) const { return slice(lines_[i].start, lines_[i].end); }
    size_t spanCount(size_t i) const { return lines_[i].endSpan - lines_[i].firstSpan; }
    const Span& span(size_t i, size_t k) const { return spans_[lines_[i].firstSpan + k]; }
    std::string_view spanText(const Span& s) const { return slice(s.start, s.end); }
    /// Every line's text, markup gone.
    const std::string& text() const { return text_; }

    /// The first line a window starting @p offset px down the layout shows any
    /// row of; lineCount() past the end.
    size_t firstLineAt(int offset) const {
        return static_cast<size_t>(
            std::partition_point(lines_.begin(), lines_.end(),
                                 [&](const Line& l) { return l.top + l.height <= offset; }) -
            lines_.begin());
    }

    /**
     * @brief Draw rows [offset, offset + h) of the layout with their top at
     *        canvas (x, y), in @p colour (a Palette index, or a role on a
     *        coverage canvas). Nothing lands outside rows [y, y + h) or outside
     *        the canvas's clip window; the canvas's text state is left as it was.
     */
    template <typename TPixel>
    void draw(ICanvas<TPixel>& canvas, int x, int y, int offset, int h, uint8_t colour) const {
        const TextState outer = canvas.text();
        TextScope<TPixel> scope(canvas);
        TextRenderer<TPixel> t(canvas);
        const int top = std::max<int>(y, outer.clipY0), bottom = std::min<int>(y + h, outer.clipY1);
        if (bottom <= top) return;
        t.setTextColor(colour).setTextWrap(TextOverflow::Clip);
        canvas.text().clipX0 = outer.clipX0;
        canvas.text().clipX1 = outer.clipX1;
        canvas.text().clipY0 = static_cast<int16_t>(top);
        canvas.text().clipY1 = static_cast<int16_t>(bottom);
        for (size_t i = firstLineAt(offset); i < lines_.size() && lines_[i].top < offset + h; ++i) {
            const Line& l = lines_[i];
            const int baseline = y + l.top - offset + l.ascent;
            for (uint32_t k = l.firstSpan; k < l.endSpan; ++k) {
                const Span& s = spans_[k];
                t.setFont(*s.face);
                t.draw(spanText(s), x + s.x, baseline - s.face->ascent);
            }
        }
    }

private:
    TextFaces faces_;
    int width_ = 0;
    int height_ = 0;
    std::string text_;
    std::vector<Line> lines_;
    std::vector<Span> spans_;

    /// One character of a paragraph: bytes [start, start + len) of text_.
    struct Cell {
        uint32_t start;
        uint8_t len;
        bool space;
        int16_t adv;
        const Face* face;
    };

    std::string_view slice(uint32_t a, uint32_t b) const { return std::string_view(text_).substr(a, b - a); }

    int bodyPitch() const { return faces_.lineHeight > 0 ? faces_.lineHeight : text::lineHeight(*faces_.regular); }
    int gap() const { return faces_.paragraphGap >= 0 ? faces_.paragraphGap : bodyPitch() / 2; }

    /// Append @p p's code point at @p i (moving i on) to text_ as a cell in @p f.
    void cell(std::string_view p, size_t& i, const Face* f, std::vector<Cell>& cells) {
        const size_t from = i;
        const uint32_t cp = text::decodeUtf8(p, i);
        cells.push_back({static_cast<uint32_t>(text_.size()), static_cast<uint8_t>(i - from), cp == ' ',
                         static_cast<int16_t>(text::advance(*f, cp)), f});
        text_.append(p.substr(from, i - from));
    }

    /// The emphasis of a body paragraph, one cell a visible character.
    void emphasis(std::string_view p, std::vector<Cell>& cells) {
        const size_t n = p.size();
        const auto star = [&](size_t j) { return j < n && p[j] == '*'; };
        const auto opens = [&](size_t after) { return after < n && p[after] != ' '; };
        const auto closes = [&](size_t at) { return at > 0 && p[at - 1] != ' '; };
        // A closer for a delimiter whose text starts at @p from.
        const auto closerFrom = [&](size_t from, bool dbl) {
            for (size_t j = from; j < n; ++j) {
                if (p[j] != '*' || !closes(j)) continue;
                if (dbl ? star(j + 1) : (!star(j + 1) && p[j - 1] != '*')) return true;
            }
            return false;
        };
        bool bold = false, italic = false;
        size_t i = 0;
        while (i < n) {
            if (p[i] == '*') {
                if (star(i + 1)) {
                    if (bold && closes(i)) { bold = false; i += 2; continue; }
                    if (!bold && opens(i + 2) && closerFrom(i + 3, true)) { bold = true; i += 2; continue; }
                } else {
                    if (italic && closes(i)) { italic = false; ++i; continue; }
                    if (!italic && opens(i + 1) && closerFrom(i + 2, false)) { italic = true; ++i; continue; }
                }
            }
            cell(p, i, bold ? faces_.bold : italic ? faces_.italic : faces_.regular, cells);
        }
    }

    /// Lay out one paragraph (a body's, or a heading's) under the last.
    void paragraph(std::string_view p, bool heading) {
        std::vector<Cell> cells;
        if (heading) {
            for (size_t i = 0; i < p.size();) cell(p, i, faces_.heading, cells);
        } else {
            emphasis(p, cells);
        }
        const Face& base = heading ? *faces_.heading : *faces_.regular;
        breakLines(cells, heading ? std::max(bodyPitch(), text::lineHeight(base)) : bodyPitch(), base.ascent, gap());
    }

    /// The lines of one paragraph under the last, @p space px below it.
    void breakLines(const std::vector<Cell>& cells, int pitch, int ascent, int space) {
        const size_t n = cells.size();
        size_t s = 0;
        while (s < n && cells[s].space) ++s;
        if (s == n) return;

        int top = lines_.empty() ? 0 : height_ + space;
        while (s < n) {
            int w = 0;
            size_t lastBreak = SIZE_MAX, i = s;
            for (; i < n; ++i) {
                if (cells[i].space) lastBreak = i;
                else if (w + cells[i].adv > width_ && i > s) break;
                w += cells[i].adv;
            }
            const size_t e = i == n ? n : (lastBreak != SIZE_MAX && lastBreak > s ? lastBreak : i);
            size_t end = e;
            while (end > s && cells[end - 1].space) --end;

            Line l{top, pitch, ascent, cells[s].start, cells[end - 1].start + cells[end - 1].len,
                   static_cast<uint32_t>(spans_.size()), 0};
            int x = 0;
            for (size_t k = s; k < end; ++k) {
                if (k == s || cells[k].face != cells[k - 1].face)
                    spans_.push_back({cells[k].start, cells[k].start, cells[k].face, x});
                spans_.back().end = cells[k].start + cells[k].len;
                x += cells[k].adv;
            }
            l.endSpan = static_cast<uint32_t>(spans_.size());
            lines_.push_back(l);
            top += pitch;
            height_ = top;

            s = e;
            while (s < n && cells[s].space) ++s;
        }
    }
};

}  // namespace enjin2

#endif  // ENJIN2_GRAPHICS_TEXT_LAYOUT_HPP
