#ifndef ENJIN2_GRAPHICS_COVERAGE_CANVAS_HPP
#define ENJIN2_GRAPHICS_COVERAGE_CANVAS_HPP

// A coverage canvas (ADR-0043): one byte a pixel, a Palette role in the high
// nibble and a coverage in the low one (0 no ink .. 15 full ink). The dynamic
// bar's text is drawn here by TextRenderer in a smooth face; whoever presents
// the canvas turns (role, coverage) into a colour through its own table.
//
// Not an indexed canvas: a byte here is not a Palette index, and an indexed
// canvas (Canvas4, Canvas8) refuses a smooth face.

#include "canvas.hpp"

#include <cstdint>
#include <cstring>

namespace enjin2 {

/// One pixel of a coverage canvas: `role<<4 | coverage`.
struct RoleCoverage {
    uint8_t value = 0;

    constexpr RoleCoverage() = default;
    constexpr explicit RoleCoverage(uint8_t v) : value(v) {}
    constexpr RoleCoverage(uint8_t role, uint8_t coverage)
        : value(static_cast<uint8_t>((role << 4) | (coverage & 0x0F))) {}

    constexpr uint8_t role() const { return value >> 4; }
    constexpr uint8_t coverage() const { return value & 0x0F; }

    constexpr bool operator==(const RoleCoverage& o) const { return value == o.value; }
    constexpr bool operator!=(const RoleCoverage& o) const { return value != o.value; }
};

/**
 * @brief A coverage canvas over bytes someone else owns (row-major, @p width
 *        bytes a row): the bar's canvas, a test's buffer.
 */
class CoverageCanvas : public ICanvas<RoleCoverage> {
public:
    CoverageCanvas(uint8_t* bytes, uint16_t width, uint16_t height)
        : bytes_(bytes), width_(width), height_(height) {}

    uint16_t getWidth() const override { return width_; }
    uint16_t getHeight() const override { return height_; }

    void setPixel(int16_t x, int16_t y, RoleCoverage c) override {
        if (inBounds(x, y)) bytes_[y * width_ + x] = c.value;
    }
    RoleCoverage getPixel(int16_t x, int16_t y) const override {
        return inBounds(x, y) ? RoleCoverage(bytes_[y * width_ + x]) : RoleCoverage();
    }
    void clear(RoleCoverage c = RoleCoverage()) override {
        std::memset(bytes_, c.value, static_cast<size_t>(width_) * height_);
    }
    void fill(const Rect& r, RoleCoverage c) override {
        for (int y = r.y; y < r.y + r.height; ++y)
            for (int x = r.x; x < r.x + r.width; ++x) setPixel(static_cast<int16_t>(x), static_cast<int16_t>(y), c);
    }

    uint8_t* bytes() { return bytes_; }
    const uint8_t* bytes() const { return bytes_; }

private:
    uint8_t* bytes_;
    uint16_t width_, height_;
};

}  // namespace enjin2

#endif  // ENJIN2_GRAPHICS_COVERAGE_CANVAS_HPP
