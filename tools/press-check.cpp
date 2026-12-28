// SPDX-License-Identifier: GPL-3.0-only
//
// Checks what a press on a card is for (../mod/rc_hit.h) against what the card shows at that moment, in every theme: on
// a card gliding to a new place, growing, or set to a new scale, on buttons changing, a card coming in or opening, at
// the corners of a button, and for a press handled after the card has changed. Where things are on their way is worked
// out here apart from the code under test. No window, and nothing is drawn: the cards are only laid out.
//   bash tools/build-press-check.sh

#include "../mod/rc_hit.h"

#include <cstdio>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;
using rc::Act;

namespace {

int g_failed = 0, g_checks = 0;

void Check(bool ok, const std::string& what) {
    g_checks++;
    if (ok) return;
    g_failed++;
    std::printf("FAIL %s\n", what.c_str());
}

constexpr rc::Ms kT0 = 1795400000000;
constexpr double kStart = 5000;                  // the tick the changes begin at
constexpr double kGlideMs = 320, kComeMs = 160;  // the window's: a card's glide and size, its fades
constexpr double kButtonsMs = 200, kOpeningMs = 320;

// A CSS cubic-bezier at x, by halving.
double Curve(double x1, double y1, double x2, double y2, double x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    auto at = [](double a, double b, double t) {
        return 3 * (1 - t) * (1 - t) * t * a + 3 * (1 - t) * t * t * b + t * t * t;
    };
    double lo = 0, hi = 1;
    for (int i = 0; i < 50; i++) (at(x1, x2, (lo + hi) / 2) < x ? lo : hi) = (lo + hi) / 2;
    return at(y1, y2, lo);
}
double Glide(double ms) {
    return Curve(0.1, 0.9, 0.2, 1, ms / kGlideMs);
}
double Come(double ms) {
    return Curve(0.33, 1, 0.68, 1, ms / kButtonsMs);
}

struct Spot {
    double x, y;
};
Spot Middle(const D2D1_RECT_F& r) {
    return {(r.left + r.right) / 2.0, (r.top + r.bottom) / 2.0};
}

const char* NameOf(rc::Style s) {
    return s == rc::Style::kGlass ? "glass" : "default";
}

// One theme at one scale, with the cards the checks are on.
struct Bench {
    rc::Painter& painter;
    ID2D1Factory* d2d;
    rc::Palette p;
    float scale;
    std::string in;
    rc::Card work, talk;
    rc::Ask request, question;

    rc::Laid Lay(const rc::Card& c, const rc::Ask* ask, const rc::Motion* m = nullptr) {
        return painter.Run(nullptr, c, ask, rc::View::Card, p, kT0 + 10500, {}, true, false, m);
    }
    float CardCorner() const { return rc::CardRadius(p) * scale; }
    rc::Stage At(double x, double y, const rc::Laid& l) const {
        rc::Stage s;
        s.place.Set({float(x), float(y)}, 0);
        s.shape.Set({l.w * scale, l.h * scale, CardCorner()}, 0);
        s.fade.Set({1}, 0);
        return s;
    }
    rc::Found Press(const std::vector<rc::OnScreen>& cards, double x, double y, double now) const {
        return rc::HitAt(cards, float(x), float(y), scale, now);
    }
};

const rc::Hit* Find(const rc::Laid& l, Act act) {
    for (const rc::Hit& h : l.hits)
        if (h.act == act) return &h;
    return nullptr;
}

// ---- a card on its way ----

void Glides(Bench& b) {
    const rc::Laid l = b.Lay(b.work, &b.request);
    const Spot allow = Middle(Find(l, Act::Allow)->r), deny = Middle(Find(l, Act::Deny)->r);
    // Sideways by as much as takes Allow to where Deny is seen, and back; and down a stack.
    const double side = (deny.x - allow.x) * b.scale;
    for (Spot by : {Spot{side, 0}, Spot{-side, 0}, Spot{0, 120.0 * b.scale}, Spot{0, -20.0 * b.scale}}) {
        rc::Stage s = b.At(600, 400, l);
        s.place.Go({float(600 + by.x), float(400 + by.y)}, kStart, kGlideMs);
        bool right = true;
        for (double ms = 0; ms <= kGlideMs + 40; ms += 4) {
            const double k = Glide(ms), x = 600 + by.x * k, y = 400 + by.y * k;
            for (auto [at, act] : {std::pair{allow, Act::Allow}, std::pair{deny, Act::Deny}}) {
                const rc::Found f = b.Press({{&s, &l}}, x + at.x * b.scale, y + at.y * b.scale, kStart + ms);
                right = right && f.card == 0 && f.hit.act == act;
            }
        }
        Check(right, b.in + "a gliding card's Allow and Deny answer where they are seen");
    }

    // Sent elsewhere halfway: on from where it is.
    rc::Stage s = b.At(600, 400, l);
    s.place.Go({600, float(400 + 300 * b.scale)}, kStart, kGlideMs);
    s.place.Go({600, 100}, kStart + 60, kGlideMs);
    const double from = 400 + 300 * b.scale * Glide(60);
    bool right = true;
    for (double ms = 0; ms <= kGlideMs; ms += 4) {
        const double y = from + (100 - from) * Glide(ms);
        right = right && b.Press({{&s, &l}}, 600 + deny.x * b.scale, y + deny.y * b.scale, kStart + 60 + ms).hit.act ==
                             Act::Deny;
    }
    Check(right, b.in + "a card sent elsewhere halfway answers where it is seen");

    // Two of them moving up by one: each answers for itself, not for the one whose place it takes.
    const double step = (l.h + 10) * b.scale;
    rc::Stage first = b.At(600, 900, l), second = b.At(600, 900 + step, l);
    first.place.Go({600, float(900 - step)}, kStart, kGlideMs);
    second.place.Go({600, 900}, kStart, kGlideMs);
    right = true;
    for (double ms = 0; ms <= kGlideMs + 40; ms += 4)
        for (int i : {0, 1}) {
            const double y = 900 + (i - Glide(ms)) * step;
            const rc::Found f =
                b.Press({{&first, &l}, {&second, &l}}, 600 + allow.x * b.scale, y + allow.y * b.scale, kStart + ms);
            right = right && f.card == i && f.hit.act == Act::Allow;
        }
    Check(right, b.in + "one of two moving cards answers for itself");

    // The time of a press is known to some 16 ms either way. Fast enough, the card has two buttons under it in that
    // time.
    s = b.At(600, 400, l);
    s.place.Go({float(600 + 4 * side), 400}, kStart, kGlideMs);
    bool one = true, rests = true;
    int none = 0;
    for (double ms = 0; ms <= kGlideMs + 40; ms += 2)
        for (double dx = 2; dx < l.w - 2; dx += 4) {
            const double from = kStart + ms, to = from + 32, x = 600 + 4 * side * Glide(ms) + dx * b.scale;
            const auto press = [&](double made) {
                return b.Press({{&s, &l}}, x, 400 + deny.y * b.scale, made).hit.act;
            };
            const Act act = rc::PressAt({{&s, &l}}, float(x), float(400 + deny.y * b.scale), b.scale, from, to).hit.act;
            if (act != Act::None)
                for (double made = from; made <= to; made += 4) one = one && press(made) == act;
            none += act == Act::None && press(from) != Act::None;
            if (ms >= kGlideMs) rests = rests && act == press(from);
        }
    Check(one && none > 0, b.in + "a press on a fast card is for a button only if that was under it all the time");
    Check(rests, b.in + "a press on a card come to rest is for the button there");
}

void Grows(Bench& b) {
    const rc::Laid l = b.Lay(b.work, &b.request);
    const D2D1_RECT_F deny = Find(l, Act::Deny)->r;
    const Spot at = Middle(deny);
    const double pill = rc::kPillH;
    rc::Stage s = b.At(600, 400, l);
    s.shape.Set({float(l.w * b.scale), float(pill * b.scale), b.CardCorner()}, 0);
    s.shape.Go({l.w * b.scale, l.h * b.scale, b.CardCorner()}, kStart, kGlideMs);
    bool shut = true, open = true;
    for (double ms = 0; ms <= kGlideMs + 40; ms += 4) {
        const double h = pill + (l.h - pill) * Glide(ms);
        const rc::Found f = b.Press({{&s, &l}}, 600 + at.x * b.scale, 400 + at.y * b.scale, kStart + ms);
        if (h < at.y - 1) shut = shut && f.card < 0;
        if (h > at.y + 1) open = open && f.card == 0 && f.hit.act == Act::Deny;
    }
    Check(shut, b.in + "a growing card's button answers nothing before the card reaches it");
    Check(open, b.in + "a growing card's button answers once the card has reached it");

    // Getting smaller, the card is still there past where it ends.
    s = b.At(600, 400, l);
    s.shape.Go({l.w * b.scale, float(pill * b.scale), b.CardCorner()}, kStart, kGlideMs);
    Check(b.Press({{&s, &l}}, 600 + at.x * b.scale, 400 + at.y * b.scale, kStart).hit.act == Act::Deny,
          b.in + "a card getting smaller answers as far as it is seen");
}

// Another scale: the card is drawn at the new one at once, and glides there from where it was on the screen.
void Rescales(Bench& b) {
    const rc::Laid l = b.Lay(b.work, &b.request);
    rc::Stage s = b.At(700, 500, l);
    const double x = 700 * 1.25, y = 500 * 1.25;
    s.place.Go({float(x), float(y)}, kStart, kGlideMs);
    bool right = true;
    for (Act act : {Act::Allow, Act::Deny})
        for (double ms = 0; ms <= kGlideMs + 40; ms += 4) {
            const Spot at = Middle(Find(l, act)->r);
            const double k = Glide(ms);
            right = right && b.Press({{&s, &l}}, 700 + (x - 700) * k + at.x * b.scale,
                                     500 + (y - 500) * k + at.y * b.scale, kStart + ms)
                                     .hit.act == act;
        }
    Check(right, b.in + "a card at a new scale answers where it is seen");
}

// ---- what is drawn faint ----

// Presses all over the row of buttons, at `opacity` of the buttons coming in: those answer nothing while they are not
// clearer than what they come over, answer in full once nearly there, and what goes never does.
struct Seen {
    bool gated = true, answers = true, strays = false;
    double from = -1;  // the first opacity a request's button answered at
    void Row(Bench& b, const rc::Laid& l, const rc::OnScreen& card, double x, double y, double now, double opacity) {
        const rc::Laid rest = b.Lay(b.work, &b.request);
        const D2D1_RECT_F allow = Find(rest, Act::Allow)->r, deny = Find(rest, Act::Deny)->r;
        for (double dx = 2; dx < l.w - 2; dx += 6)
            for (double dy : {8.0, (allow.bottom - allow.top) / 2.0, allow.bottom - allow.top - 8.0}) {
                const double at = allow.top + dy;
                const Act act = b.Press({card}, x + dx * b.scale, y + at * b.scale, now).hit.act;
                if (act != Act::None && act != Act::Allow && act != Act::Deny && act != Act::Open) strays = true;
                if (act != Act::None && opacity <= 0.5) gated = false;
                if ((act == Act::Allow || act == Act::Deny) && from < 0) from = opacity;
            }
        if (opacity >= 0.9)
            for (auto [r, act] : {std::pair{allow, Act::Allow}, std::pair{deny, Act::Deny}}) {
                const Spot m = Middle(r);
                answers = answers && b.Press({card}, x + m.x * b.scale, y + m.y * b.scale, now).hit.act == act;
            }
    }
};

void Changes(Bench& b) {
    rc::Card done = b.work;
    done.phase = rc::Phase::Done, done.turnEnd = kT0 + 9000;
    struct From {
        const char* what;
        const rc::Card* card;
        const rc::Ask* ask;
    };
    for (const From& was : {From{"Stop, Send and Open", &b.talk, nullptr}, From{"Open", &done, nullptr},
                            From{"a question's Send", &b.work, &b.question}}) {
        Seen seen;
        for (double ms = 0; ms <= kButtonsMs + 40; ms += 4) {
            rc::Motion m;
            m.buttons = float(std::min(1.0, ms / kButtonsMs));
            m.buttonsWas = was.card, m.buttonsAsk = was.ask;
            const rc::Laid l = b.Lay(b.work, &b.request, &m);
            const rc::Stage s = b.At(600, 400, l);
            seen.Row(b, l, {&s, &l}, 600, 400, kStart + ms, Come(ms));
        }
        const std::string over = b.in + "a request's buttons over " + was.what;
        Check(seen.gated, over + " answer nothing while those are as clear");
        Check(seen.answers, over + " answer once nearly there");
        Check(!seen.strays, over + ": what goes answers nothing, nor does what lies under");
        if (seen.gated && was.ask)
            std::printf("     %sa request's buttons answer from %.2f on\n", b.in.c_str(), seen.from);
    }

    // A press that waited while the request came: it was for what was there when it was made.
    rc::Laid l = b.Lay(b.work, &b.request);
    rc::Stamp(l, b.Lay(b.talk, nullptr), kStart);
    const rc::Stage s = b.At(600, 400, l);
    const Spot at = Middle(Find(l, Act::Allow)->r);
    Check(b.Press({{&s, &l}}, 600 + at.x * b.scale, 400 + at.y * b.scale, kStart - 5).hit.act == Act::None,
          b.in + "a press made before the request came does not allow it");
}

void ComesIn(Bench& b) {
    const rc::Laid l = b.Lay(b.work, &b.request);
    rc::Stage s = b.At(600, 400, l);
    s.fade = {.from = {0}, .to = {0}, .even = true};
    s.fade.Go({1}, kStart, kComeMs);
    Seen fades;
    for (double ms = 0; ms <= kComeMs + 40; ms += 4)
        fades.Row(b, l, {&s, &l}, 600, 400, kStart + ms, std::min(1.0, ms / kComeMs));
    Check(fades.gated, b.in + "a card fading in answers nothing while it is faint");
    Check(fades.answers, b.in + "a card fading in answers once nearly there");

    Seen opens;
    for (double ms = 0; ms <= kOpeningMs + 40; ms += 4) {
        rc::Motion m;
        m.open = float(Curve(0.1, 0.9, 0.2, 1, ms / kOpeningMs)), m.pillW = 200;
        const rc::Laid part = b.Lay(b.work, &b.request, &m);
        const rc::Stage still = b.At(600, 400, part);
        opens.Row(b, part, {&still, &part}, 600, 400, kStart + ms, std::clamp((m.open - 0.35) / 0.65, 0.0, 1.0));
    }
    Check(opens.gated, b.in + "a card opening answers nothing while its body is faint");
    Check(opens.answers, b.in + "a card opening answers once its body is nearly there");

    // A request coming to a card that itself still fades in, drawn at times of its own: a press is for a button once
    // the two together are clear enough, handled after a clearer picture too.
    for (double asked : {20.0, 54.0, 110.0})
        for (double frame : {16.0, 49.0}) {
            rc::Laid before = b.Lay(b.talk, nullptr);
            rc::Stamp(before, {}, kStart);
            std::vector<std::pair<double, double>> drawn;  // when, and how clear the buttons were
            bool faint = true, clear = true;
            for (double ms = asked; ms <= asked + kButtonsMs + 2 * frame; ms += frame) {
                rc::Motion m;
                m.buttons = float(std::min(1.0, (ms - asked) / kButtonsMs)), m.buttonsWas = &b.talk;
                rc::Laid now = b.Lay(b.work, &b.request, &m);
                rc::Stamp(now, before, kStart + ms);
                before = now;
                drawn.emplace_back(ms, Come(ms - asked));
                for (double made = asked; made <= ms; made += 3) {
                    double buttons = 0;
                    for (auto [at, seen] : drawn)
                        if (at <= made) buttons = seen;
                    const double seen = buttons * std::min(1.0, made / kComeMs);
                    const Spot at = Middle(Find(l, Act::Allow)->r);
                    const Act act =
                        b.Press({{&s, &now}}, 600 + at.x * b.scale, 400 + at.y * b.scale, kStart + made).hit.act;
                    if (seen < rc::kSeen - 0.01) faint = faint && act == Act::None;
                    if (buttons >= 1 && made >= kComeMs) clear = clear && act == Act::Allow;
                }
            }
            Check(faint, b.in + "a request on a card fading in answers nothing before both are clear");
            Check(clear, b.in + "a request on a card come in answers");
        }

    // One fading out over another: neither answers while it is what is seen there.
    rc::Stage under = b.At(600, 400, l), out = b.At(600, 400, l);
    out.fade.Go({0}, kStart, kComeMs);
    const Spot at = Middle(Find(l, Act::Allow)->r);
    auto act = [&](double ms) {
        return b
            .Press({{&under, &l}, {.stage = &out, .laid = &l, .gone = true}}, 600 + at.x * b.scale,
                   400 + at.y * b.scale, kStart + ms)
            .hit.act;
    };
    Check(act(20) == Act::None, b.in + "a card fading out keeps presses from the one under it");
    Check(act(kComeMs) == Act::Allow, b.in + "a card gone keeps none");
}

// ---- a press handled later than it was made ----

// Whether a press anywhere on a card `w` by `h` seen at `x`, `y` does nothing.
bool Nothing(Bench& b, const rc::OnScreen& card, double x, double y, float w, float h, double now) {
    for (double dy = 1; dy < h; dy += 3)
        for (double dx = 1; dx < w; dx += 3)
            if (b.Press({card}, x + dx * b.scale, y + dy * b.scale, now).hit.act != Act::None) return false;
    return true;
}

void Late(Bench& b) {
    const rc::Laid drawn = b.Lay(b.work, &b.request);
    const Spot allow = Middle(Find(drawn, Act::Allow)->r), deny = Middle(Find(drawn, Act::Deny)->r);
    auto act = [&](const rc::Stage& s, const rc::Laid& l, Spot at, double now) {
        return b.Press({{&s, &l}}, 600 + at.x * b.scale, 400 + at.y * b.scale, now).hit.act;
    };

    // Every theme and another scale over it: a press on the card as it was is for none of the new one's buttons.
    for (rc::Style style : {rc::Style::kDefault, rc::Style::kGlass})
        for (float scale : {b.scale, b.scale * 1.25f}) {
            if (style == b.p.key.style && scale == b.scale) continue;
            Bench after = b;
            after.p = rc::MakePalette({.style = style, .accent = 0xFF4C8DFF}), after.scale = scale;
            rc::Laid l = after.Lay(b.work, &b.request);
            rc::Stamp(l, drawn, kStart);
            rc::Stage s = b.At(600, 400, drawn);
            s.shape.Set({l.w * scale, l.h * scale, after.CardCorner()}, kStart);
            s.place.Go({700, 300}, kStart, kGlideMs);
            Check(Nothing(after, {&s, &l}, 600, 400, l.w, l.h, kStart - 20),
                  b.in + "a press made before " + NameOf(style) + (scale == b.scale ? "" : " and another scale") +
                      " came does nothing");
        }

    // Sent elsewhere halfway: where it was before that is not known any more.
    rc::Stage s = b.At(600, 400, drawn);
    s.place.Go({float(600 + (allow.x - deny.x) * b.scale * 4), 400}, kStart, kGlideMs);
    s.place.Go({600, 900}, kStart + 60, kGlideMs);
    Check(Nothing(b, {&s, &drawn}, 600 + (allow.x - deny.x) * b.scale * 4 * Glide(20), 400, drawn.w, drawn.h,
                  kStart + 20),
          b.in + "a press made on a glide since given up does nothing");

    // At rest, then moved, or drawn again and again: the press was on a button seen there.
    s = b.At(600, 400, drawn);
    s.place.Go({600, 700}, kStart, kGlideMs);
    s.shape.Go({drawn.w * b.scale, drawn.h * b.scale, b.CardCorner()},
               {drawn.w * b.scale, drawn.h * b.scale + 40, b.CardCorner()}, kStart, kGlideMs);
    Check(act(s, drawn, allow, kStart - 20) == Act::Allow && act(s, drawn, deny, kStart - 20) == Act::Deny,
          b.in + "a press on a card at rest counts though it moved before the press was handled");
    rc::Laid again = b.Lay(b.work, &b.request);
    for (int i = 0; i < 5; i++) {
        rc::Laid next = b.Lay(b.work, &b.request);
        rc::Stamp(next, again, kStart + 100 * i);
        again = next;
    }
    s = b.At(600, 400, drawn);
    Check(act(s, again, allow, kStart - 20) == Act::Allow && act(s, again, deny, kStart - 20) == Act::Deny,
          b.in + "a press on a card at rest counts though it was drawn again before the press was handled");

    // A pill opens as the pointer comes on it: a press made on it just before is still the card's.
    rc::Laid pill = b.painter.Run(nullptr, b.work, nullptr, rc::View::Pill, b.p, kT0 + 10500, {}, true);
    rc::Laid open = b.Lay(b.work, nullptr);
    rc::Stamp(open, pill, kStart);
    rc::Stage opens = b.At(600, 400, open);
    opens.shape.Set({pill.w * b.scale, pill.h * b.scale, rc::kPillH / 2 * b.scale}, 0);
    opens.shape.Go({open.w * b.scale, open.h * b.scale, b.CardCorner()}, kStart, kGlideMs);
    Check(act(opens, open, {100, 25}, kStart - 20) == Act::Header,
          b.in + "a press on a pill counts though it opened since");

    // Another request in the same words has its buttons in the same places.
    rc::Ask other = b.request;
    other.number++;
    rc::Laid l = b.Lay(b.work, &other);
    rc::Stamp(l, drawn, kStart);
    Check(act(s, l, allow, kStart - 5) == Act::None && act(s, l, allow, kStart + 1) == Act::Allow,
          b.in + "a press made on another request does not answer this one");

    // The buttons changing, a frame every 16 ms: a press handled after a later frame is for what it was made on.
    bool early = true, kept = true;
    rc::Laid before = b.Lay(b.talk, nullptr);
    double clear = 0;  // the first frame that shows them clear enough
    for (int frame = 0; frame <= 16; frame++) {
        const double ms = 16 * frame;
        rc::Motion m;
        m.buttons = float(std::min(1.0, ms / kButtonsMs)), m.buttonsWas = &b.talk;
        rc::Laid now = b.Lay(b.work, &b.request, &m);
        rc::Stamp(now, before, kStart + ms);
        before = now;
        if (!clear && Come(ms) >= rc::kSeen) clear = ms;
        for (double made = 0; made <= ms; made += 5)
            for (auto [at, a] : {std::pair{allow, Act::Allow}, std::pair{deny, Act::Deny}}) {
                const Act got = act(s, now, at, kStart + made);
                if (!clear || made < clear)
                    early = early && got == Act::None;
                else
                    kept = kept && got == a;
            }
    }
    Check(early, b.in + "a press made before a request's buttons were clear does nothing, handled later too");
    Check(kept, b.in + "a press made since they are clear counts, handled later too");
}

// The row to type in folding back into the buttons, unsent: a button answers once it is seen.
void Folds(Bench& b) {
    rc::Card typing = b.talk;
    typing.composing = true;
    const rc::Laid rest = b.Lay(b.talk, nullptr);
    const rc::Stage s = b.At(600, 400, rest);
    const double foldMs = 240;
    bool gated = true, answers = true;
    for (double ms = 0; ms <= foldMs + 20; ms += 4) {
        rc::Motion m;
        m.say = float(std::min(1.0, ms / foldMs)), m.sayBack = true, m.sayWas = &typing;
        const rc::Laid l = b.Lay(b.talk, nullptr, &m);
        // The buttons beside the row's come back in the last four fifths, the row's own word later still.
        const double beside = Curve(0.2, 0.8, 0.2, 1, (ms / foldMs - 0.2) / 0.8), word = (ms / foldMs - 0.55) / 0.45;
        for (auto [a, opacity] :
             {std::pair{Act::Stop, beside}, std::pair{Act::Open, beside}, std::pair{Act::Reply, word}}) {
            const Spot at = Middle(Find(rest, a)->r);
            const Act got = b.Press({{&s, &l}}, 600 + at.x * b.scale, 400 + at.y * b.scale, kStart).hit.act;
            if (opacity < 0.74 && got == a) gated = false;
            if (opacity >= 1 && got != a) answers = false;
        }
    }
    Check(gated, b.in + "the row folding, a button answers nothing before it is seen");
    Check(answers, b.in + "the row folded, its buttons answer");
}

// ---- shapes ----

// The area of a button is the shape it is drawn in, as Direct2D has it; so is a card's.
void Shapes(Bench& b) {
    const rc::Laid ask = b.Lay(b.work, &b.request), send = b.Lay(b.work, &b.question);
    const float radius = bloom::Corner(b.p.look, b.p.size.buttonH);
    for (auto [l, act, what] : {std::tuple{&ask, Act::Allow, "Allow"}, std::tuple{&ask, Act::Deny, "Deny"},
                                std::tuple{&ask, Act::Open, "Open"}, std::tuple{&send, Act::Send, "Send"}}) {
        const D2D1_RECT_F r = Find(*l, act)->r;
        ComPtr<ID2D1RoundedRectangleGeometry> shape;
        b.d2d->CreateRoundedRectangleGeometry({r, radius, radius}, &shape);
        const rc::Stage s = b.At(600, 400, *l);
        int past = 0, short_ = 0;
        for (float y = r.top - 1; y <= r.bottom + 1; y += 0.5f)
            for (float x = r.left - 1; x <= r.right + 1; x += 0.5f) {
                BOOL inside = FALSE, edge = FALSE;
                shape->FillContainsPoint({x, y}, D2D1::IdentityMatrix(), &inside);
                shape->StrokeContainsPoint({x, y}, 0.3f, nullptr, D2D1::IdentityMatrix(), &edge);
                if (edge) continue;
                const bool on = b.Press({{&s, l}}, 600 + x * b.scale, 400 + y * b.scale, kStart).hit.act == act;
                past += on && !inside, short_ += !on && inside;
            }
        Check(past == 0, b.in + what + " answers nothing in its clear corners (" + std::to_string(past) + " points)");
        Check(short_ == 0, b.in + what + " answers all over its shape (" + std::to_string(short_) + " points)");
    }
    const rc::Stage s = b.At(600, 400, ask);
    Check(b.Press({{&s, &ask}}, 600.5, 400.5, kStart).card < 0, b.in + "a card's clear corner is not the card");
}

}  // namespace

int main() {
    ComPtr<ID2D1Factory> d2d;
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf());
    ComPtr<IDWriteFactory> dwrite;
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                        reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));
    if (!d2d || !dwrite) return std::printf("FAIL no Direct2D or DirectWrite\n"), 1;
    rc::Painter painter(d2d.Get(), dwrite.Get());

    rc::Card work;
    work.id = "s1", work.title = L"결제 시험 고치기", work.model = L"Claude", work.turnStart = kT0;
    work.steps = {{.icon = rc::Icon::Shell, .done = L"명령 실행", .running = L"명령 실행 중", .startedAt = kT0}};
    rc::Card talk = work;
    talk.stoppable = talk.canSay = true;
    rc::Ask request;
    request.id = "a1", request.number = 1, request.tool = L"Bash", request.body = L"command: npm test";
    rc::Ask question;
    question.id = "q1", question.number = 2, question.tool = L"AskUserQuestion";
    question.questions = {
        {.header = L"반올림", .text = L"어떻게 반올림할까요?", .choices = {{L"올림", L""}, {L"내림", L""}}}};
    question.picks = {{0}};

    for (rc::Style style : {rc::Style::kDefault, rc::Style::kGlass})
        for (float scale : {1.0f, 1.5f}) {
            char in[32];
            std::snprintf(in, sizeof in, "%s ×%.1f: ", NameOf(style), scale);
            Bench b{painter, d2d.Get(), rc::MakePalette({.style = style, .accent = 0xFF4C8DFF}), scale, in, work, talk,
                    request, question};
            Glides(b);
            Grows(b);
            Rescales(b);
            Changes(b);
            ComesIn(b);
            Late(b);
            Folds(b);
            Shapes(b);
        }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
