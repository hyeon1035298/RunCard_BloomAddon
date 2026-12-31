// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: how a card looks in Bloom's themes. The colours, lines, shadows, corners and shapes are bloom_look.h's,
// shared by Bloom's add-ons; here are what the cards make of them (Palette) and a card's own measures (Measures).

#pragma once

#include "bloom_look.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace rc {

using bloom::Style;

// ---- measures, in DIPs ------------------------------------------------------------------------------------------

constexpr float kPillH = 38;      // a folded card
constexpr float kPillMinW = 196;  // ... as wide as its words, at the least
// A pill of a row (card.arrange = row) with pill.width = same: shorter than a card, so folding a card narrows the row.
constexpr float kRowPillW = 220;

// Where the middle of capitals, figures and Hangul lies over the baseline, a part of the type's size. The fonts leave
// more room over the letters than under them, so words are placed by this and not by the middle of their line.
constexpr float kInkMiddle = 0.354f;

// The header: the mark, the headline, the clock at the right. A pill is its header alone, and a card opening from one
// moves every part from the pill's place to its own (Between).
struct Head {
    float y;       // its middle, from the card's top
    float markX;   // the mark's middle
    float mark;    // the plane the mark lies on, across
    float corner;  // that plane's corner
    float logo;    // the logo's width
    float ring;    // the turning ring's radius
    float done;    // ... the finished mark's: the ring round its tick, the round under its square
    float titleX;  // where the headline starts, with no icon before it
    float side;    // the clock's distance from the right edge
};

inline Head Between(const Head& a, const Head& b, float t) {
    auto at = [t](float x, float z) { return x + (z - x) * t; };
    return {at(a.y, b.y),           at(a.markX, b.markX),   at(a.mark, b.mark),
            at(a.corner, b.corner), at(a.logo, b.logo),     at(a.ring, b.ring),
            at(a.done, b.done),     at(a.titleX, b.titleX), at(a.side, b.side)};
}

// One kind of words.
struct Type {
    float size;
    float line;         // a line's height
    bool strong;        // semi-bold
    bool code = false;  // in letters of one width
};

// A request's words on their ground: `x` and `pad` from the ground's edges.
struct RequestType {
    Type type;
    float x, pad;
};

struct Measures {
    float w;     // an open card's width
    float side;  // from its edge to the words in it
    float edge;  // ... to the groups' regions
    Head pill, card;
    float body;    // where the first group of what is under the header starts
    float pad;     // from a group's upper and lower edge to what is in it
    float bottom;  // the room under the buttons

    Type title, task;  // the headline and the line of the task
    float small;       // the step, the clock and the times
    float gaugeGap;    // from the task's words to its gauge
    RequestType request;
    float longLine;  // a longer request uses tighter lines

    float rowH;           // a step's row
    float rowIcon, rowX;  // ... the middle of its icon, and where its words start

    Type question, choice, note;  // a question, a choice's name, the note under it
    float choicePad;              // above and under a choice's words

    float buttonX, buttonGap;  // from the card's sides and from the last group to the buttons
    float buttonH, button;     // a button's height, its words' size
    float buttonPad = 13;      // the room at the sides of its words
    float between;             // between groups, and between buttons
};

// The mark, the groups and the buttons start on one line. A step's icon sits under the mark and its words start
// under the headline. A pill needs only its header, with its own insets. Take shared dimensions from the look.
inline constexpr Measures kCard{
    .side = 24,
    .edge = 12,
    .pill = {.y = 19,
             .markX = 19,
             .mark = 26,
             .corner = 13,
             .logo = 14,
             .ring = 11.6f,
             .done = 11.6f,
             .titleX = 42,
             .side = 16},
    .card = {.y = 30, .markX = 30, .logo = 18, .ring = 15, .done = 15, .titleX = 62, .side = 24},
    .body = 60,
    .pad = 10,
    .bottom = 12,
    .title = {14, 19, true},
    .task = {13, 18, false},
    .small = 12.5f,
    .gaugeGap = 8,
    .request = {{12.5f, 20, false, true}, 12, 10},
    .longLine = 18,
    .rowH = 24,
    .rowIcon = 30,
    .rowX = 62,
    .question = {14, 19, true},
    .choice = {13, 18, false},
    .note = {12.5f, 18, false},
    .choicePad = 8,
    .buttonX = 12,
    .buttonGap = 8,
    .button = 13,
    .between = 8,
};

constexpr Measures MeasuresOf(const bloom::Look& look) {
    Measures z = kCard;
    z.w = look.size.window;
    z.card.mark = look.size.seat;
    z.buttonH = look.size.button;
    z.card.corner = bloom::Corner(look, z.card.mark);
    return z;
}

// ---- colours ----------------------------------------------------------------------------------------------------

// What a card's colours follow. Made once when one of them changes (MakePalette): the accent's shades take a search.
struct LookKey {
    Style style = Style::kDefault;
    bool light = false;
    uint32_t accent = 0;           // the theme's colour of the accent's pair
    int see = -1;                  // Bloom's 유리 투명도 (0 to 100), or -1: no glass
    int cards = bloom::kOwnCards;  // its 카드 투명도
    bool held = true;              // the glass holds back the light of what is behind it (rc_glass.h)
    bloom::UsageShape gauge = bloom::UsageShape::kLine;  // its gauges' shape: a line, or the ruler
    bool operator==(const LookKey&) const = default;
};

struct Palette {
    LookKey key;
    bloom::Look look = bloom::LookFor(Style::kDefault, true);  // the theme's, its glass as the user has it
    bloom::Tones tones;
    Measures size = MeasuresOf(look);

    uint32_t logo = 0, codexLogo = 0, inkLogo = 0;  // on the plane they lie on
    uint32_t done = 0;                              // the finished mark
    uint32_t bad = 0;                               // words beside the buttons that say what went wrong
    uint32_t field = 0;   // the box to type in, opaque: the edit box over it is a window that shows nothing through
    uint32_t mark = 0;    // the accent where it has to be seen by itself: the ring, the dot, the gauge and the focus
    uint32_t picked = 0;  // the line round a choice that is picked

    bool Glass() const { return key.see >= 0; }
    bool Ruler() const { return key.gauge == bloom::UsageShape::kRuler; }
};

// Without the frost the panel's own tint has to hold any window down: it is this strong then.
constexpr double kPlainTint = 0.98;

// The look with the glass at `see` (bloom::GlassAt), or over the backdrop as it is (`held` false).
inline bloom::Look GlassAt(const bloom::Look& look, int see, int cards, bool held) {
    if (held) return bloom::GlassAt(look, see, cards);
    bloom::Look out = look;
    out.panel = {bloom::Faded(look.panel.top, kPlainTint), bloom::Faded(look.panel.bottom, kPlainTint)};
    out.inkOn.panel = out.panel;
    out.frost = {.saturation = 1, .black = 0, .white = 1, .bend = 1};
    return out;
}

inline Palette MakePalette(const LookKey& key) {
    using namespace bloom;
    const Look& own = LookFor(key.style, !key.light);
    Palette p;
    p.key = key;
    p.look = key.see < 0 ? own : GlassAt(own, key.see, key.cards, key.held);
    p.tones = TonesFor(p.look, key.accent);
    p.size = MeasuresOf(p.look);
    Look& k = p.look;
    constexpr On group = On::kRegion, head = On::kPanel;
    p.bad = Readable(k.danger.word, k);
    k.quiet = Readable(k.quiet, k);
    // A question uses one ground across the whole card, including the header.
    const Fill lead = Flat(k.leadPane), choice = Flat(Joined(k.tile, k.leadPane));
    k.faint = Readable(k.faint, k, {}, kWordContrast, head);
    for (Fill on : {Fill{}, lead, choice, Flat(Joined(k.well, k.leadPane))})
        k.faint = Readable(k.faint, k, on, kWordContrast, group);
    k.danger.word = Readable(k.danger.word, k, {}, kWordContrast, group);
    auto onSeat = [&](uint32_t mark) {
        mark = Readable(mark, k, Flat(k.tile), kMarkContrast, head);
        return Readable(mark, k, choice, kMarkContrast, group);
    };
    p.logo = onSeat(k.claude.mark);
    p.codexLogo = onSeat(k.gpt.mark);
    p.inkLogo = onSeat(k.text);
    p.done = Readable(k.ok.mark, k, {}, kMarkContrast, head);
    p.field = Over(At(k.field.fill, 0.5), At(k.solid, 0.5));
    k.faint = Readable(k.faint, p.field);
    p.mark = onSeat(p.tones.accent);
    for (Fill on : {Fill{}, lead}) p.mark = Readable(p.mark, k, on, kMarkContrast, group);
    p.picked = k.faint;
    for (uint32_t on : {0u, k.tileOn, k.tileOnHover})
        p.picked = Readable(p.picked, k, Flat(Joined(on, k.leadPane)), kMarkContrast, group);
    return p;
}

// ---- what lies past a card ----------------------------------------------------------------------------------------

// Composition's blur radius for a CSS blur (a CSS blur's deviation is half of it, composition's a third of its radius).
constexpr float kBlurPerCss = 1.5f;

// How far a look's shadows reach past a card, in DIPs.
struct Reach {
    float side = 0, up = 0, down = 0;
};
inline Reach ReachOf(const bloom::Look& look) {
    Reach r;
    for (const bloom::Cast& c : {look.wide, look.foot}) {
        if (!(c.colour >> 24)) continue;
        float out = c.blur * kBlurPerCss + c.spread;
        r.side = std::max(r.side, out);
        r.up = std::max(r.up, out - c.down);
        r.down = std::max(r.down, out + c.down);
    }
    return r;
}

}  // namespace rc
