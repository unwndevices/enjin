#pragma once

// The three pixel faces every host has (ADR-0029): monogram (the default), body
// and display. One copy of each face's data: the tables are inline variables.
// Only pixel faces are listed here, and so by Lua's gfx.setFont; a smooth face
// (ADR-0043) is the Shell's, drawn on a coverage canvas and included by what
// draws it: the dynamic bar's rubik19.h and rubik22.h; the high-res Shell's
// rubik28.h (the Manual's body, with rubik28b.h, its upright bold, and
// rubik28i.h and rubik28bi.h, Rubik Italic), rubik32.h (a Menu sheet row, a card's name) and rubik46.h (the
// Settings list). The Shell's strip draws its clock in rubik19 and its tab
// names and the room's labels in rubik22.

#include "enjin2/graphics/faces/body.h"
#include "enjin2/graphics/faces/display.h"
#include "enjin2/graphics/faces/monogram.h"

#include <cstring>

namespace enjin2::faces {

/// Every pixel face, the default first.
inline constexpr const Face* all[] = {&monogram, &body, &display};
inline constexpr int count = 3;

constexpr bool allPixelFaces() {
    for (const Face* f : all)
        if (f->bits != 1) return false;
    return true;
}
static_assert(allPixelFaces(), "gfx.setFont lists pixel faces only; a smooth face is not one of faces::all");
/// Their names, in the same order (Lua's Font enum).
inline constexpr const char* kNames[] = {"monogram", "body", "display"};

/// The face named @p name, or nullptr.
inline const Face* find(const char* name) {
    if (!name) return nullptr;
    for (const Face* f : all)
        if (std::strcmp(f->name, name) == 0) return f;
    return nullptr;
}

}  // namespace enjin2::faces
