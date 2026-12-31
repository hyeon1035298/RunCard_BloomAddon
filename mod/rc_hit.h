// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: what lies under the pointer. Composition moves a card to its new place, size and opacity by itself while
// the card already answers for where it goes, so what it shows on the way is worked out here from the same times and
// the same curve (Stage), and a press is for what is drawn there (HitAt).
//
// One rule holds for all of it: a press does what a button does only if that button was at that place, clear enough to
// see, when the press was made. A press may be handled later than that, the card drawn again and moved in between, so
// each place, and each way a card goes, keeps the time from when that can be said of it (Hit::since, Tween::since).
//
// Plain arithmetic: tools/press-check.cpp checks it.

#pragma once

#include "rc_draw.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace rc {

// Values on their way as composition animates them.
template <size_t N>
struct Tween {
    std::array<float, N> from{}, to{};
    double at = 0, ms = 0;  // when it began, how long it takes (0: there)
    bool even = false;      // at one speed, not along kEase
    double since = 0;       // from when Now is right: before it, another way was gone, no longer known

    bool Moving(double now) const { return now < at + ms; }
    std::array<float, N> Now(double now) const {
        if (!Moving(now)) return to;
        const float part = std::clamp(float((now - at) / ms), 0.0f, 1.0f), k = even ? part : Ease(part);
        std::array<float, N> v;
        for (size_t i = 0; i < N; i++) v[i] = from[i] + (to[i] - from[i]) * k;
        return v;
    }
    void Set(const std::array<float, N>& there, double now) { from = to = there, at = since = now, ms = 0; }
    void Go(const std::array<float, N>& start, const std::array<float, N>& there, double now, double over) {
        // At rest where it starts, it has been there from the end of its way before.
        since = Moving(now) || start != to ? now : at + ms;
        from = start, to = there, at = now, ms = over;
    }
    // From where it is now, as an animation with no first keyframe goes.
    void Go(const std::array<float, N>& there, double now, double over) { Go(Now(now), there, now, over); }
};

// A card on the screen, in the window's pixels: they stay what they are when the cards' scale changes.
struct Stage {
    Tween<2> place;               // its upper left corner
    Tween<3> shape;               // the clip's width, height and corner
    Tween<1> fade{.even = true};  // its opacity

    bool Moving(double now) const { return place.Moving(now) || shape.Moving(now) || fade.Moving(now); }
    double Since() const { return std::max(place.since, shape.since); }
};

struct OnScreen {
    const Stage* stage = nullptr;
    const Laid* laid = nullptr;  // as last drawn
    bool gone = false;           // fading out: it answers nothing
};

struct Found {
    int card = -1;  // -1: none there
    Hit hit;        // Hit::seen under kSeen, and nothing it does: a place that does not answer yet
};

// A place answers once what is drawn there is this opaque: three times as clear as what fades out under it, its blur
// down to a quarter.
constexpr float kSeen = 0.75f;

// A place moved by no more than this, in DIPs, is the same place.
constexpr float kStill = 1;

// The places of a card drawn at `at`, as it was drawn before: one still there, as clear and for the same request, keeps
// the time it has been there from. The header is the card itself, wherever its pill or its row is.
inline void Stamp(Laid& drawn, const Laid& before, double at) {
    for (Hit& hit : drawn.hits) {
        hit.since = at, hit.moved = 0, hit.least = hit.seen;
        if (hit.seen < kSeen || drawn.ask != before.ask) continue;
        for (const Hit& was : before.hits) {
            if (was.act != hit.act || was.q != hit.q || was.choice != hit.choice || was.seen < kSeen) continue;
            const float moved =
                was.moved + std::max({std::fabs(hit.r.left - was.r.left), std::fabs(hit.r.top - was.r.top),
                                      std::fabs(hit.r.right - was.r.right), std::fabs(hit.r.bottom - was.r.bottom)});
            const bool header = hit.act == Act::Header;
            if (!header && (moved > kStill || hit.radius != was.radius)) continue;
            hit.since = was.since, hit.moved = header ? 0 : moved, hit.least = std::min(hit.seen, was.least);
        }
    }
}

// What a press at `x`, `y` (the window's pixels) made at `now` is for. `cards` lie each over the ones before it, drawn
// at `scale` pixels a DIP. A place not seen well enough then answers nothing, nor does what it covers.
inline Found HitAt(const std::vector<OnScreen>& cards, float x, float y, float scale, double now) {
    for (int i = int(cards.size()) - 1; i >= 0; i--) {
        const OnScreen& c = cards[i];
        const auto [left, top] = c.stage->place.Now(now);
        const auto [w, h, radius] = c.stage->shape.Now(now);
        const float opacity = c.stage->fade.Now(now)[0];
        if (opacity <= 1 - kSeen || !Covers({left, top, left + w, top + h}, radius, x, y)) continue;
        if (c.gone) return {};
        Found found{i, {}};
        if (now < c.stage->Since()) {
            found.hit.seen = 0;
            return found;
        }
        const float lx = (x - left) / scale, ly = (y - top) / scale;
        // The buttons first (the header's whole row is the last resort).
        for (bool header : {false, true})
            for (const Hit& hit : c.laid->hits) {
                if ((hit.act == Act::Header) != header || !Covers(hit.r, hit.radius, lx, ly)) continue;
                // The card may itself have been coming in as it was drawn less clear than it is by now.
                const float seen = now >= hit.since ? std::min(hit.seen, hit.least) * opacity : 0;
                if (seen >= kSeen) found.hit = hit;
                found.hit.seen = seen;
                return found;
            }
        return found;
    }
    return {};
}

// What a press made at some time from `from` to `to` is for: a card may have moved another button under it meanwhile,
// and then it is for none.
inline Found PressAt(const std::vector<OnScreen>& cards, float x, float y, float scale, double from, double to) {
    const Found first = HitAt(cards, x, y, scale, from), last = HitAt(cards, x, y, scale, to);
    Found found = first.card < 0 ? last : first;
    if (first.card == last.card && first.hit.act == last.hit.act && first.hit.q == last.hit.q &&
        first.hit.choice == last.hit.choice) {
        found.hit.seen = std::min(first.hit.seen, last.hit.seen);
        return found;
    }
    found.hit = {.seen = 0};
    return found;
}

}  // namespace rc
