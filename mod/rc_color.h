// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: colour arithmetic. WCAG's luminance and contrast, OKLCH, and the shade a filled row or button takes under
// off-white words (Bloom's Accents.SelectionShade, the same numbers, so a card's filled parts match Bloom's).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rc {

// The colours here are 0xAARRGGBB; only R, G and B are read.
inline double Luminance(uint32_t c) {
    auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(uint8_t(c >> 16) / 255.0) + 0.7152 * lin(uint8_t(c >> 8) / 255.0) + 0.0722 * lin(uint8_t(c) / 255.0);
}

inline double Contrast(uint32_t a, uint32_t b) {
    double x = Luminance(a), y = Luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

// `top` as it shows over the opaque `ground`: its own alpha's share of it, the rest the ground's.
inline uint32_t Over(uint32_t top, uint32_t ground) {
    double a = (top >> 24) / 255.0;
    uint32_t out = 0xFF000000u;
    for (int s = 0; s < 24; s += 8)
        out |= uint32_t(std::lround(((top >> s) & 0xFF) * a + ((ground >> s) & 0xFF) * (1 - a))) << s;
    return out;
}

// OKLCH: lightness (0-1), chroma and hue (0-360) in a space where equal steps look equal. A colour darkened here keeps
// the hue it is seen as (in HSL a red darkened turns toward orange).
struct Oklch {
    double l = 0, c = 0, h = 0;
};

namespace color_impl {

inline double Linear(uint8_t v) {
    double x = v / 255.0;
    return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
}

inline uint32_t Byte(double linear) {
    double x = std::clamp(linear, 0.0, 1.0);
    double v = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055;
    return uint32_t(std::lround(v * 255));
}

// The linear sRGB channels of (l, c, h), and whether all three are inside sRGB (a slack for the matrices' rounding).
inline bool Fits(double l, double c, double h, double rgb[3]) {
    constexpr double kPi = 3.14159265358979323846, kSlack = 1e-6;
    double rad = h * kPi / 180, a = c * std::cos(rad), b = c * std::sin(rad);
    auto cube = [](double v) { return v * v * v; };
    double l3 = cube(l + 0.3963377774 * a + 0.2158037573 * b);
    double m3 = cube(l - 0.1055613458 * a - 0.0638541728 * b);
    double s3 = cube(l - 0.0894841775 * a - 1.2914855480 * b);
    rgb[0] = 4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3;
    rgb[1] = -1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3;
    rgb[2] = -0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3;
    return std::all_of(rgb, rgb + 3, [](double v) { return v >= -kSlack && v <= 1 + kSlack; });
}

}  // namespace color_impl

inline Oklch ToOklch(uint32_t color) {
    using color_impl::Linear;
    constexpr double kPi = 3.14159265358979323846;
    double r = Linear(uint8_t(color >> 16)), g = Linear(uint8_t(color >> 8)), b = Linear(uint8_t(color));
    double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    double bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    double hue = std::atan2(bb, a) * 180 / kPi;
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, std::sqrt(a * a + bb * bb), hue < 0 ? hue + 360 : hue};
}

// The opaque sRGB colour at `k`. Where its chroma is past what sRGB shows at that lightness, the most chroma it
// shows (hue and lightness kept), found by halving (20 times: far under one step of a byte).
inline uint32_t FromOklch(Oklch k) {
    double rgb[3];
    if (!color_impl::Fits(k.l, k.c, k.h, rgb)) {
        double lo = 0, hi = k.c;
        for (int i = 0; i < 20; i++) {
            double mid = (lo + hi) / 2;
            (color_impl::Fits(k.l, mid, k.h, rgb) ? lo : hi) = mid;
        }
        color_impl::Fits(k.l, lo, k.h, rgb);
    }
    return 0xFF000000u | color_impl::Byte(rgb[0]) << 16 | color_impl::Byte(rgb[1]) << 8 | color_impl::Byte(rgb[2]);
}

// The words on a filled row or button: off-white in both themes (Bloom's Palette.OffWhite), at 4.5:1 or more.
constexpr uint32_t kOffWhite = 0xFFFAFAFA;
constexpr double kShadeContrast = 4.5;
constexpr double kShadeStep = 0.01;  // one step of the OKLCH lightness

// The accent as a fill under off-white words: one too light for them is darkened a step at a time along its own hue
// until they reach kShadeContrast (rose #E04E78 becomes #CB3967); one dark enough already stays as it is.
inline uint32_t SelectionShade(uint32_t accent) {
    uint32_t c = 0xFF000000u | (accent & 0x00FFFFFF);
    if (Contrast(c, kOffWhite) >= kShadeContrast) return c;
    Oklch k = ToOklch(c);
    for (int n = 1; k.l - n * kShadeStep > 0; n++) {
        c = FromOklch({k.l - n * kShadeStep, k.c, k.h});
        if (Contrast(c, kOffWhite) >= kShadeContrast) return c;
    }
    return 0xFF000000u;  // never reached: any hue clears 4.5:1 well before black
}

// ... on `ground` in the dark theme: a shade that barely differs from the ground (under `standOut`: gray's #2E2E2E, a
// dark colour of one's own) is lifted along its own hue to the lightest colour the words still read on.
inline uint32_t SelectionShade(uint32_t accent, uint32_t ground, double standOut) {
    uint32_t c = SelectionShade(accent);
    if (Contrast(c, ground) >= standOut) return c;
    Oklch k = ToOklch(c);
    uint32_t best = c;
    for (int n = 1; k.l + n * kShadeStep < 1; n++) {
        uint32_t lighter = FromOklch({k.l + n * kShadeStep, k.c, k.h});
        if (Contrast(lighter, kOffWhite) < kShadeContrast) break;
        best = lighter;
    }
    return best;
}

}  // namespace rc
