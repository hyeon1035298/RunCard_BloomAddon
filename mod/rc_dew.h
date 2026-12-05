// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: 이슬 (Dew), Bloom's other style (its settings.json "uiStyle": "dew"). The numbers are those of Bloom's own
// Dew windows: a frosted glass, a rim inside it (bright along the top), a dark line outside it, soft shadows under it,
// one corner for every window. A card keeps its layout; a folded one is a capsule in both styles.

#pragma once

#include <algorithm>
#include <cstdint>

namespace rc::dew {

constexpr float kCard = 16;  // an open card's corner: a window's
constexpr float kRow = 7;    // a row or a block inside a card
constexpr float kRimMidAt = 0.35f;  // where the rim's middle stop sits down the card (0 top, 1 bottom)

// One soft shadow under a card, in DIPs: its colour (the alpha is its strength), how far down it lies, and its blur as
// CSS counts it.
struct Shadow {
    uint32_t color;
    float offsetY, blur;
};
// Composition's blur radius for a CSS blur (a CSS blur's deviation is half of it, composition's a third of its radius).
constexpr float kBlurPerCss = 1.5f;

struct Look {
    uint32_t tint;    // the frost over the glass behind the card
    uint32_t ground;  // ... and the card's body where there is no glass
    uint32_t edge;    // the dark line outside
    uint32_t rimTop, rimMid, rimBottom;
    Shadow shadows[2];
    uint32_t dim, faint;           // the quieter words
    uint32_t ctl, ctlHover;        // a raised control: a lighter piece of the same glass
    uint32_t field;                // the box to type in: `ctl` over the ground, opaque (the edit box is a window of its own)
    uint32_t well;                 // a block inside a card (a request's words): lighter than the glass too
    uint32_t ctlTop;               // the light along a raised control's or a block's top (neither has an outline)
    uint32_t selTop, selBottom;    // a filled control's or row's top light and bottom shade
};

constexpr Look kDark{
    .tint = 0xB8202025,
    .ground = 0xFF202025,
    .edge = 0x8C040408,
    .rimTop = 0x3DFFFFFF,
    .rimMid = 0x12FFFFFF,
    .rimBottom = 0x0AFFFFFF,
    .shadows = {{0x80060414, 28, 70}, {0x4D060414, 2, 8}},
    .dim = 0xFFCDCDD5,
    .faint = 0xFFBDBDC7,
    .ctl = 0x1FFFFFFF,
    .ctlHover = 0x2EFFFFFF,
    .field = 0xFF3B3B3F,
    .well = 0x12FFFFFF,
    .ctlTop = 0x1CFFFFFF,
    .selTop = 0x2EFFFFFF,
    .selBottom = 0x1F040408,
};

constexpr Look kLight{
    .tint = 0xBDF2F2F6,
    .ground = 0xFFF2F2F6,
    .edge = 0x21111111,
    .rimTop = 0xF0F8F8F8,
    .rimMid = 0x80F8F8F8,
    .rimBottom = 0x4DF8F8F8,
    .shadows = {{0x3828183C, 28, 70}, {0x1F28183C, 2, 8}},
    .dim = 0xFF3F3F46,
    .faint = 0xFF4C4C55,
    .ctl = 0xD1FAFAFA,
    .ctlHover = 0xFFEEEEF1,
    .field = 0xFFF9F9F9,
    .well = 0x94FAFAFA,
    .ctlTop = 0xE6FAFAFA,
    .selTop = 0x33FAFAFA,
    .selBottom = 0x1A040408,
};

constexpr const Look& For(bool light) { return light ? kLight : kDark; }

// The least contrast a filled row keeps with the dark theme's ground, to read as a row at all (rc::SelectionShade).
constexpr double kSelStandOut = 1.4;

// How far the shadows reach past a card, in DIPs: the same in both themes, so a change of theme moves nothing.
struct Reach {
    float side = 0, up = 0, down = 0;
};
constexpr Reach kReach = [] {
    Reach r;
    for (const Look* look : {&kDark, &kLight})
        for (const Shadow& s : look->shadows) {
            float blur = s.blur * kBlurPerCss;
            r.side = std::max(r.side, blur);
            r.up = std::max(r.up, blur - s.offsetY);
            r.down = std::max(r.down, blur + s.offsetY);
        }
    return r;
}();

}  // namespace rc::dew
