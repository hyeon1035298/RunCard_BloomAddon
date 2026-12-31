// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: a card drawn with Direct2D and DirectWrite, in whichever of Bloom's themes its Palette is (rc_look.h),
// with Segoe UI then Malgun Gothic, and Segoe Fluent Icons. A header (the mark, what is under way, the turn's clock),
// the line of the task with the step, the last steps or what is asked, a row of buttons. Folded, the card is its
// header alone, a pill.
//
// One routine lays the card out and draws it: given no device context it only measures, so the size and the places
// the buttons answer clicks at always match the picture. The spinning ring round the mark is not drawn here (the
// window turns a Composition shape for it, so a turning ring draws nothing again) unless `ring` asks for a still one.

#pragma once

#include "rc_look.h"
#include "rc_model.h"
#include "si/si_draw.h"

#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dwrite_3.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rc {

using Microsoft::WRL::ComPtr;

// ---- what the themes share, in DIPs -----------------------------------------------------------------------------

constexpr float kClockIn = 40;     // the clock of a card opening from its mark alone fades in over this much room
constexpr int kRows = 5;           // steps shown
constexpr int kSegments = 10;      // the pieces of the steps' gauge, at the most
constexpr int kRequestLines = 16;  // source lines of a permission request; a longer one goes to Bloom's card
constexpr int kShortLines = 3;     // a command of so many lines at the most keeps its terminal glyph
constexpr float kRingW = 2;        // the spinning ring round the mark, its thickness
constexpr float kIcon = 16;        // the box of an icon before words

// Anthropic's logo, for the sessions of Claude Code (a trademark of Anthropic, see THIRD_PARTY.md), its path in a
// 24 × 24 box as Simple Icons draws it.
constexpr const char* kClaudeLogo =
    "M17.3041 3.541h-3.6718l6.696 16.918H24Zm-10.6082 0L0 20.459h3.7442l1.3693-3.5527h7.0052l1.3693 "
    "3.5528h3.7442L10.5363 "
    "3.5409Zm-.3712 10.2232 2.2914-5.9456 2.2914 5.9456Z";
// OpenAI's mark in Bloom's 180 by 180 view box. See THIRD_PARTY.md.
constexpr const char* kOpenAiLogo =
    "M101.228 164.247C96.2776 164.247 91.5751 163.307 87.1201 161.426C82.6651 159.545 78.7051 156.921 75.2401 1"
    "53.555C71.4781 154.842 67.5676 155.486 63.5086 155.486C56.8756 155.486 50.7376 153.852 45.0946 150.585C39."
    "4516 147.318 34.8976 142.863 31.4326 137.22C28.0666 131.577 26.3836 125.291 26.3836 118.361C26.3836 115.49"
    " 26.7796 112.371 27.5716 109.005C23.6116 105.342 20.5426 101.135 18.3646 96.3828C16.1866 91.5318 15.0976 8"
    "6.4828 15.0976 81.2358C15.0976 75.8898 16.2361 70.7418 18.5131 65.7918C20.7901 60.8418 23.9581 56.5848 28."
    "0171 53.0208C32.1751 49.3578 36.9766 46.8333 42.4216 45.4473C43.5106 39.8043 45.7876 34.7553 49.2526 30.30"
    "03C52.8166 25.7463 57.1726 22.1823 62.3206 19.6083C67.4686 17.0343 72.9631 15.7473 78.8041 15.7473C83.7541"
    " 15.7473 88.4566 16.6878 92.9116 18.5688C97.3666 20.4498 101.327 23.0733 104.792 26.4393C108.554 25.1523 1"
    "12.464 24.5088 116.523 24.5088C123.156 24.5088 129.294 26.1423 134.937 29.4093C140.58 32.6763 145.085 37.1"
    "313 148.451 42.7743C151.916 48.4173 153.648 54.7038 153.648 61.6338C153.648 64.5048 153.252 67.6233 152.46"
    " 70.9893C156.42 74.6523 159.489 78.9093 161.667 83.7603C163.845 88.5123 164.934 93.5118 164.934 98.7588C16"
    "4.934 104.105 163.796 109.253 161.519 114.203C159.242 119.153 156.024 123.459 151.866 127.122C147.807 130."
    "686 143.055 133.161 137.61 134.547C136.521 140.19 134.195 145.239 130.631 149.694C127.166 154.248 122.859 "
    "157.812 117.711 160.386C112.563 162.96 107.069 164.247 101.228 164.247ZM64.5481 145.685C69.4981 145.685 73"
    ".8046 144.645 77.4676 142.566L105.386 126.528C106.376 125.835 106.871 124.895 106.871 123.707V110.936L70.9"
    "336 131.577C68.7556 132.864 66.5776 132.864 64.3996 131.577L36.3331 115.391C36.3331 115.688 36.2836 116.03"
    "4 36.1846 116.43C36.1846 116.826 36.1846 117.42 36.1846 118.212C36.1846 123.261 37.3726 127.914 39.7486 13"
    "2.171C42.2236 136.329 45.6391 139.596 49.9951 141.972C54.3511 144.447 59.2021 145.685 64.5481 145.685ZM66."
    "0331 121.479C66.6271 121.776 67.1716 121.925 67.6666 121.925C68.1616 121.925 68.6566 121.776 69.1516 121.4"
    "79L80.2891 115.094L44.5006 94.3038C42.3226 93.0168 41.2336 91.0863 41.2336 88.5123V56.2878C36.2836 58.4658"
    " 32.3236 61.8318 29.3536 66.3858C26.3836 70.8408 24.8986 75.7908 24.8986 81.2358C24.8986 86.0868 26.1361 9"
    "0.7398 28.6111 95.1948C31.0861 99.6498 34.3036 103.016 38.2636 105.293L66.0331 121.479ZM101.228 154.446C10"
    "6.475 154.446 111.227 153.258 115.484 150.882C119.741 148.506 123.107 145.239 125.582 141.081C128.057 136."
    "923 129.294 132.27 129.294 127.122V95.0463C129.294 93.8583 128.799 92.9673 127.809 92.3733L116.523 85.8393"
    "V127.271C116.523 129.845 115.434 131.775 113.256 133.062L85.1896 149.249C90.0406 152.714 95.3866 154.446 1"
    "01.228 154.446ZM106.871 100.095V79.8993L90.09 70.3953L73.1611 79.8993V100.095L90.09 109.599L106.871 100.09"
    "5ZM63.5086 52.7238C63.5086 50.1498 64.5976 48.2193 66.7756 46.9323L94.8421 30.7458C89.9911 27.2808 84.6451"
    " 25.5483 78.8041 25.5483C73.5571 25.5483 68.8051 26.7363 64.5481 29.1123C60.2911 31.4883 56.9251 34.7553 5"
    "4.4501 38.9133C52.0741 43.0713 50.8861 47.7243 50.8861 52.8723V84.7998C50.8861 85.9878 51.3811 86.9283 52."
    "3711 87.6213L63.5086 94.1553V52.7238ZM138.947 123.707C143.897 121.529 147.807 118.163 150.678 113.609C153."
    "648 109.055 155.133 104.105 155.133 98.7588C155.133 93.9078 153.896 89.2548 151.421 84.7998C148.946 80.344"
    "8 145.728 76.9788 141.768 74.7018L113.999 58.6638C113.405 58.2678 112.86 58.1193 112.365 58.2183C111.87 58"
    ".2183 111.375 58.3668 110.88 58.6638L99.7426 64.9008L135.68 85.8393C136.769 86.4333 137.561 87.2253 138.05"
    "6 88.2153C138.65 89.1063 138.947 90.1953 138.947 91.4823V123.707ZM109.098 48.2688C111.276 46.8828 113.454 "
    "46.8828 115.632 48.2688L143.847 64.7523C143.847 64.0593 143.847 63.1683 143.847 62.0793C143.847 57.3273 14"
    "2.659 52.8228 140.283 48.5658C138.006 44.2098 134.69 40.7448 130.334 38.1708C126.077 35.5968 121.127 34.30"
    "98 115.484 34.3098C110.534 34.3098 106.227 35.3493 102.564 37.4283L74.6461 53.4663C73.6561 54.1593 73.1611"
    " 55.0998 73.1611 56.2878V69.0588L109.098 48.2688Z";
// A running step's segment fills toward the end without reaching it: half after this long.
constexpr double kHalfFillMs = 2500;

// An open card's corner, and a row's inside it, `h` tall.
inline float CardRadius(const Palette& p) {
    return p.look.corner.panel;
}
inline float RowRadius(const Palette& p, float h) {
    return std::min(p.look.corner.row, h / 2);
}

enum class View : uint8_t { Pill, Card };

// What a click at a place does.
// Reply opens the row to type in; Field is that box (the window's edit box goes over it), Say its send button.
// Page turns to another question (Hit::q) when there are several.
enum class Act : uint8_t { None, Open, Allow, Deny, Send, Pick, Header, Stop, Close, Reply, Field, Say, Page };
struct Hit {
    D2D1_RECT_F r{};
    Act act = Act::None;
    int q = -1, choice = -1;
    float radius = 0;  // the corners of what is drawn there
    float seen = 1;    // how opaque it is drawn: under 1 while it comes in
    double since = 0;  // from when it has been there, clear enough to answer (Stamp, rc_hit.h)
    float moved = 0;   // ... and how far it has moved since
    float least = 1;   // ... and how faint it was drawn since then at the most
};

// Whether a point lies in a rounded rectangle.
inline bool Covers(const D2D1_RECT_F& r, float radius, float x, float y) {
    if (x < r.left || y < r.top || x >= r.right || y >= r.bottom) return false;
    radius = std::min({radius, (r.right - r.left) / 2, (r.bottom - r.top) / 2});
    const float dx = std::max({r.left + radius - x, x - (r.right - radius), 0.0f});
    const float dy = std::max({r.top + radius - y, y - (r.bottom - radius), 0.0f});
    return dx * dx + dy * dy <= radius * radius;
}

// What the mouse button went down on: the card, the button, the question and choice it is of, and the request the card
// showed (Ask::number; 0: none). Let go, it does what it says only on the same: a request that came or went meanwhile
// has its buttons in the same place, and is not the one the press was for.
struct Press {
    std::string card;
    uint64_t ask = 0;
    Act act = Act::None;
    int q = -1, choice = -1;
    Press(const std::string& on, const Ask* shown, const Hit& hit)
        : card(on), ask(shown ? shown->number : 0), act(hit.act), q(hit.q), choice(hit.choice) {}
    bool operator==(const Press&) const = default;
};

struct Laid {
    float w = 0, h = 0;
    uint64_t ask = 0;        // the request on it (Ask::number; 0: none)
    D2D1_POINT_2F markAt{};  // the mark's centre (the window puts the ring there)
    float ring = 0;          // ... and the ring's radius
    std::vector<Hit> hits;
    D2D1_RECT_F title{};     // the headline's words
    float titleSize = 0;     // ... their size
    std::wstring titleText;
    bool shine = false;      // drawn for the window's light (Motion::shine, a working headline at rest)
    D2D1_RECT_F field{};     // where the typed words go in the row to type in (the window's edit box), when composing
};

// The interaction state the picture shows.
struct Pointer {
    Act hover = Act::None;
    int q = -1, choice = -1;
    bool pressed = false;
    bool on = false;  // the pointer is on the card: it shows what it keeps to itself at rest
    bool operator==(const Pointer&) const = default;
};

// ---- motion: as the run-status card the design came from moves ------------------------------------------------

// Fluent decelerate (PillTaskbar's kIslandEase): a card opening out of its pill or folding back, the stack moving.
constexpr float kEase[4] = {0.1f, 0.9f, 0.2f, 1.0f};
// Out-cubic as a cubic Bézier: the parts that change in place (headline, buttons).
constexpr float kSettle[4] = {0.33f, 1.0f, 0.68f, 1.0f};
// A card opening, folding, changing size (rows, a pill's words): with kEase over the stack's own move, so a card's far
// edge stays put as the window moves it and its clip.
constexpr double kOpenMs = 320, kFoldMs = 320, kRowsMs = 320;
constexpr double kTitleMs = 220;  // the headline changing
constexpr double kButtonsMs = 200;              // the buttons changing
constexpr double kDotMs = 220, kCheckMs = 260;  // the asking dot popping in, the done check growing in
constexpr double kShineMs = 1820;               // one sweep of the light over a working headline, and its pause
constexpr float kTitleRise = 8, kRowRise = 6, kButtonRise = 4;  // how far the parts rise as they change (DIPs)
constexpr float kOpenBlur = 6, kButtonBlur = 4;                  // their blur, a standard deviation (DIPs)
// 보내기 opening the row to type in, and the row folding back into it unsent:
// the button's shape growing into the box, and the other buttons going (and coming back) with a slight shrink.
constexpr float kSayEase[4] = {0.2f, 0.9f, 0.25f, 1.0f};
constexpr float kSayFade[4] = {0.2f, 0.8f, 0.2f, 1.0f};
constexpr double kSayOpenMs = 260, kSayFoldMs = 240;
constexpr float kSayShrink = 0.94f, kSayBlur = 2;

// A CSS cubic-bezier(b) at x (0-1), as Composition's cubic Bézier easing gives it.
inline float Bezier(const float (&b)[4], float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    auto at = [](float p1, float p2, float t) {
        float u = 1 - t;
        return 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t;
    };
    float lo = 0, hi = 1, t = x;
    for (int i = 0; i < 30; i++) {
        float v = at(b[0], b[2], t);
        if (std::fabs(v - x) < 1e-5f) break;
        (v < x ? lo : hi) = t;
        t = (lo + hi) / 2;
    }
    return at(b[1], b[3], t);
}
// The x (0-1) at which Bezier(b, x) is y: where on its way an eased change is when it has gone y of it.
inline float BezierInv(const float (&b)[4], float y) {
    if (y <= 0) return 0;
    if (y >= 1) return 1;
    float lo = 0, hi = 1;
    for (int i = 0; i < 30; i++) ((Bezier(b, (lo + hi) / 2) < y) ? lo : hi) = (lo + hi) / 2;
    return (lo + hi) / 2;
}

// 보내기's fades (SayMorph): the other buttons' (1 shown) and its word's, at `k` of the opening or (`back`) the folding.
// The others go in the first part of the opening and come back once the box has started shrinking; the word fades
// where it is, early in the opening, late in the folding.
struct SayFade {
    float others = 1, word = 1;
};
inline SayFade SayFades(bool back, float k) {
    auto part = [](float x, float from, float to) { return std::clamp((x - from) / (to - from), 0.0f, 1.0f); };
    if (back) return {Bezier(kSayFade, part(k, 0.2f, 1)), part(k, 0.55f, 1)};
    return {1 - Bezier(kSayFade, part(k, 0, 0.625f)), 1 - part(k, 0, 0.375f)};
}
// ... on a way that began turned back halfway at `turn` (its k then; < 0: not turned) from the fades `was`: they go on
// from those and settle onto the way's own over kSayTurn of it (by its end at the latest), so nothing jumps.
constexpr float kSayTurn = 0.4f;
inline SayFade SayFades(bool back, float k, float turn, SayFade was) {
    SayFade f = SayFades(back, k);
    if (turn < 0 || turn >= 1) return f;
    SayFade at = SayFades(back, turn);
    float left = 1 - Bezier(kSayFade, std::clamp((k - turn) / (std::min(1.0f, turn + kSayTurn) - turn), 0.0f, 1.0f));
    f.others = std::clamp(f.others + (was.others - at.others) * left, 0.0f, 1.0f);
    f.word = std::clamp(f.word + (was.word - at.word) * left, 0.0f, 1.0f);
    return f;
}
// 보내기's change turned back at `k` of its way (`back`: it was folding; `turn`, `was`: how that way began): the new
// way's k with the shape where it is, and the fades there for it to go on from.
struct SayTurned {
    float k;
    SayFade was;
};
inline SayTurned SayTurn(bool back, float k, float turn, SayFade was) {
    return {BezierInv(kSayEase, 1 - Bezier(kSayEase, k)), SayFades(back, k, turn, was)};
}
inline float Settle(float x) { return Bezier(kSettle, x); }
inline float Ease(float x) { return Bezier(kEase, x); }
// Past 1 a little and back: a dot popping in.
inline float Pop(float x) {
    float u = std::clamp(x, 0.0f, 1.0f) - 1;
    return 1 + 2.4f * u * u * u + 1.4f * u * u;
}

// One moment of the card's changes. Each progress runs from 0 to 1 over its time from when that change began, and is
// 1 at rest; the cards and requests a change began from are the window's, kept while it lasts.
struct Motion {
    float open = 1;  // how far the card is open, eased (kEase): its body under the header shows out of a blur
    float title = 1;  // the headline: the new one rises in as the old one (titleWas's) rises out
    const Card* titleWas = nullptr;
    const Ask* titleAsk = nullptr;
    float rows = 1;  // rows coming in (and the oldest shown going) and the row before turning done, from rowsWas's
    const Card* rowsWas = nullptr;
    float buttons = 1;  // the buttons: the new ones come up out of a blur as buttonsWas's go up into one
    const Card* buttonsWas = nullptr;
    const Ask* buttonsAsk = nullptr;
    // 보내기 pressed: the buttons' row (sayWas's) turning into the row to type in; sayBack: that row (sayWas's) folding
    // back into the buttons unsent. Linear in time; the parts ease on their own (SayMorph).
    float say = 1;
    bool sayBack = false;
    const Card* sayWas = nullptr;
    float sayTurn = -1;  // ... the way began turned back halfway, at this `say` (< 0: it did not; SayFades)
    SayFade sayTurnWas;  // ... from these fades
    float dot = 1, check = 1;  // the asking dot popping in; the done check growing in over the fading mark
    float size = 1;            // a pill going from wasW wide to its own width
    float wasW = 0;
    float pillW = 0;  // the pill a card opens from or folds into: the clock keeps to the clip's right edge
    bool shine = false;  // a working headline is drawn in its resting tone: the window sweeps the light over it
};

// Thrown by a drawing that can't be made: it ends there, and what it drew is not to be shown.
struct DrawFailed : std::exception {
    HRESULT hr;
    explicit DrawFailed(HRESULT why) : hr(why) {}
};

class Painter {
public:
    Painter(ID2D1Factory* d2d, IDWriteFactory* dwrite) : d2d_(d2d), dwrite_(dwrite) {
        fallback_ = si::draw_impl::MakeFallback(dwrite);
        tabular_ = si::draw_impl::Tabular(dwrite);
        ComPtr<IDWriteFontCollection> fonts;
        dwrite->GetSystemFontCollection(&fonts);
        auto has = [&](const wchar_t* family) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            return fonts && SUCCEEDED(fonts->FindFamilyName(family, &index, &exists)) && exists;
        };
        codeFont_ = has(L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas";
        icons_ = has(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    }

    // Whether the card can show Bloom's request whole: every line of a permission request, every question and
    // choice in full. One that can't goes back to Bloom (`none`), whose own card shows it: nothing the user allows or
    // picks stays out of sight. (A T3 session's question is not asked this: Ask::Lines.)
    bool Fits(const Ask& a, const Palette& p, bool ko) {
        ko_ = ko;
        p_ = &p;
        const Measures& z = p.size;
        if (a.questions.empty())
            return std::count(a.body.begin(), a.body.end(), L'\n') < kRequestLines && PlanOf(a).lines <= RequestRows();
        float tw = z.w - 2 * z.side;
        float pager = a.questions.size() > 1 ? PagerW(a, int(a.questions.size()) - 1) + kPagerGap : 0;
        for (const Question& q : a.questions) {
            if (Lines(q.text, tw, z.question) > kWholeLines.question) return false;
            if (TextW(QuestionTop(q), kTopSize, DWRITE_FONT_WEIGHT_SEMI_BOLD) > tw - pager) return false;
            for (const Choice& ch : q.choices) {
                if (Lines(ch.label, tw, z.choice) > kWholeLines.label) return false;
                if (Lines(ch.description, tw, z.note) > kWholeLines.about) return false;
            }
        }
        return true;
    }

    // The card's height with Bloom's request on it: with several questions, shown one at a time, its tallest page.
    float AskH(const Card& c, const Ask& a, const Palette& p, Ms now, bool ko) {
        Ask page = a;
        float h = 0;
        for (size_t i = 0; i < std::max<size_t>(a.questions.size(), 1); i++) {
            page.page = int(i);
            h = std::max(h, Run(nullptr, c, &page, View::Card, p, now, {}, ko).h);
        }
        return h;
    }

    // Lays the card out and, with a dc, draws it at the dc's transform (DIPs). `ask` is Bloom's request for this
    // session (Phase::Approve), `now` the clock the times are read at, `motion` the changes under way (none: at rest).
    // `knownBodyH`: the card's height as laid out with these same arguments, when the caller has it (else measured).
    // The card's ground is a plain rectangle: whoever shows the picture cuts it to the card's shape (the window's
    // clip, which cuts the glass under it too, so that both thin out together along a corner).
    Laid Run(ID2D1DeviceContext* dc, const Card& c, const Ask* ask, View view, const Palette& p, Ms now,
             const Pointer& ptr, bool ko, bool ring = false, const Motion* motion = nullptr, float knownBodyH = -1) {
        static const Motion kRest;
        const Motion& m = motion ? *motion : kRest;
        // The card's body goes under everything and its height is known only once laid out: measure first.
        float bodyH = view != View::Card || !dc ? kPillH
                      : knownBodyH >= 0     ? knownBodyH
                                            : Run(nullptr, c, ask, view, p, now, ptr, ko, false, motion).h;
        dc_ = dc;
        p_ = &p;
        ptr_ = ptr;
        ko_ = ko;
        alpha_ = 1;
        const Measures& z = p.size;
        Laid L;
        L.ask = ask ? ask->number : 0;
        if (dc_) Begin();
        Phase phase = ask ? Phase::Approve : c.phase;
        // The header goes from a pill's place to a card's as the card opens.
        float opened = view == View::Pill ? 0 : std::clamp(m.open, 0.0f, 1.0f);
        const Head head = opened <= 0 ? z.pill : opened >= 1 ? z.card : Between(z.pill, z.card, opened);
        // The dot says the session waits for the person; a card that shows what is asked says it by that.
        const bool waiting = Dotted(c, ask);
        const bool dot = waiting && !(view == View::Card && ask);
        const bool asking = waiting && view == View::Card;
        L.ring = head.ring;
        if (view == View::Pill && iconPill_) {
            // The mark alone, in a circle the pill's height: its ring, dot or tick says how the session stands.
            L.w = L.h = kPillH;
            if (m.size < 1 && m.wasW > 0) L.w = m.wasW + (L.w - m.wasW) * Ease(m.size);
            L.markAt = {kPillH / 2, kPillH / 2};
            if (dc_) {
                Body(L.w, kPillH, kPillH / 2);
                Mark(L.markAt, head, c.company, phase, dot, ring, m);
            }
            if (c.openable || ask) L.hits.push_back({{0, 0, L.w, kPillH}, Act::Header});
            return L;
        }
        std::wstring headline = Headline(c, ask, phase);
        // The clock runs while the turn or the work past it goes on; then it says how long it all took.
        std::wstring clock = Clock((!c.turnEnd || WorksOn(c) ? now : std::max(*c.turnEnd, c.subsEnd)) - c.turnStart);

        // The pill, and the card's header: [mark] [icon] what is under way ............ 0:13
        float clockW = TextW(clock, z.small, DWRITE_FONT_WEIGHT_NORMAL, true);
        float textX = TitleX(head, c, ask, phase);
        if (view == View::Pill) {
            float want = textX + TextW(headline, z.title.size, WeightOf(z.title)) + 14 + clockW + head.side;
            L.w = samePill_ > 0 ? samePill_ : std::clamp(std::ceil(want), std::min(kPillMinW, z.w), z.w);
            // A pill whose words changed width goes to its new width with the window's clip.
            if (m.size < 1 && m.wasW > 0) L.w = m.wasW + (L.w - m.wasW) * Ease(m.size);
            L.h = kPillH;
        } else {
            L.w = z.w;
        }
        L.markAt = {head.markX, head.y};
        // Opening or folding, the card shows as wide as its clip: the clock stays at the clip's right edge.
        float edge = view == View::Card && m.open < 1 && m.pillW > 0 ? m.pillW + (L.w - m.pillW) * m.open : L.w;
        float clockX = edge - head.side - clockW;
        const float half = z.title.line / 2;
        L.title = {textX, head.y - half, clockX - 10, head.y + half};
        L.titleText = headline;
        L.titleSize = z.title.size;
        if (dc_) {
            Body(L.w, view == View::Pill ? kPillH : bodyH, view == View::Pill ? kPillH / 2 : CardRadius(p), asking);
            // The mark pointed at is the card's close button (an X), on the pill too.
            if (ptr_.hover == Act::Close)
                CloseMark(L.markAt, head);
            else
                Mark(L.markAt, head, c.company, phase, dot, ring, m);
            // The headline: a new one rises in as the old one rises out, inside the header's band. At rest a working
            // one is drawn in its resting tone for the light the window sweeps over it.
            const uint32_t ink = p.look.text;
            float titleLeft = head.titleX - 3;
            dc_->PushAxisAlignedClip(
                {titleLeft, head.y - kPillH / 2, std::max(titleLeft, clockX - 6), head.y + kPillH / 2},
                D2D1_ANTIALIAS_MODE_ALIASED);
            float changed = m.title < 1 && m.titleWas ? Settle(m.title) : 1;
            if (changed < 1) {
                Phase was = m.titleAsk ? Phase::Approve : m.titleWas->phase;
                Faded(1 - changed, -kTitleRise * changed, 0,
                      [&] { Title(head, *m.titleWas, m.titleAsk, was, clockX, ink); });
                Faded(changed, kTitleRise * (1 - changed), 0, [&] { Title(head, c, ask, phase, clockX, ink); });
            } else {
                // The light waits while the header's width moves (a pill resizing, a card opening or folding). A pill
                // folded back from a card (Motion::open left at 0) is at rest, so it has the light too.
                bool moving = m.size < 1 || (view == View::Card && m.open < 1);
                L.shine = m.shine && !moving && phase == Phase::Work && !c.asking && !headline.empty();
                Title(head, c, ask, phase, clockX, L.shine ? p.look.quiet : ink);
            }
            dc_->PopAxisAlignedClip();
            // A card opening from the mark alone has no room for the clock at first: it comes in as the clip clears
            // the headline's start. Beside what is asked it shows only while the pointer is on the card.
            float clockIn = std::clamp((clockX - textX) / kClockIn, 0.0f, 1.0f);
            auto shows = [&](const Ask* a) { return !a || ptr_.on ? 1.0f : 0.0f; };
            clockIn *= changed < 1 ? shows(m.titleAsk) * (1 - changed) + shows(ask) * changed : shows(ask);
            if (clockIn > 0)
                Faded(clockIn, 0, 0, [&] {
                    Text(clock, clockX, head.y - 9, clockW + 1, 18, z.small, DWRITE_FONT_WEIGHT_NORMAL, p.look.faint,
                         true);
                });
        }
        float reach = head.mark / 2 + 3;
        L.hits.push_back({{head.markX - reach, head.y - reach, head.markX + reach, head.y + reach}, Act::Close});
        if (view == View::Pill) {
            if (c.openable || ask) L.hits.push_back({{0, 0, L.w, kPillH}, Act::Header});
            return L;
        }
        if (c.openable || ask) L.hits.push_back({{0, head.y - reach, L.w, head.y + reach}, Act::Header});

        // The body under the header comes out of a blur as the card opens, and goes back into it as it folds.
        float y = z.body;
        float shown = std::clamp((m.open - 0.35f) / 0.65f, 0.0f, 1.0f);
        const size_t body = L.hits.size();
        Faded(shown, 0, kOpenBlur * (1 - shown), [&] {
            const bool request = phase == Phase::Approve && ask && ask->questions.empty();
            y = Group(y, L, asking, true, false, [&](Laid&, float at) { return TaskLine(c, ask, at, L.w, now, m); });
            y += z.between;
            y = Group(y, L, asking, false, true, [&](Laid& laid, float at) {
                // A sub's request or question: a line saying whose it is, over it.
                std::wstring whose = SubLine(c, ask);
                if (!whose.empty()) {
                    if (dc_) {
                        Glyph(IconGlyph(Icon::Agent), z.side, at + 1, kIcon, kIcon, p.look.faint, 12);
                        Text(whose, z.side + 22, at, L.w - 2 * z.side - 22, 18, 12, DWRITE_FONT_WEIGHT_NORMAL,
                             p.look.faint);
                    }
                    at += 18 + 4;
                }
                if (request) return Request(*ask, at, L.w);
                if (phase == Phase::Approve && ask) return Questions(*ask, at, laid);
                return Rows(c, at, L.w, now, m);
            });

            // The buttons: changing, the new ones come up out of a blur as the old ones go up into one.
            if (!c.openable && !ask && c.note.empty()) return;
            y += z.buttonGap;
            if (auto said = m.say < 1 && m.sayWas ? SayMorph(L, y, c, ask, m) : std::nullopt) {
                y = *said;  // 보내기's own change (SayMorph drew it)
            } else if (m.buttons < 1 && m.buttonsWas) {
                float k = Settle(m.buttons);
                Phase was = m.buttonsAsk ? Phase::Approve : m.buttonsWas->phase;
                Laid gone;  // the buttons going answer no clicks
                gone.w = L.w;
                Faded(1 - k, -kButtonRise * k, kButtonBlur * k, [&] { Buttons(gone, y, was, *m.buttonsWas, m.buttonsAsk); });
                float under = y;
                const size_t coming = L.hits.size();
                Faded(k, kButtonRise * (1 - k), kButtonBlur * (1 - k), [&] { under = Buttons(L, y, phase, c, ask); });
                Drawn(L, coming, k, kButtonRise * (1 - k));
                y = under;
            } else {
                y = Buttons(L, y, phase, c, ask);
            }
        });
        Drawn(L, body, shown, 0);
        L.h = y + z.bottom;
        return L;
    }

    // The headline as the card shows it (the window starts its change when it differs).
    std::wstring TitleOf(const Card& c, const Ask* ask, bool ko) {
        ko_ = ko;
        return Headline(c, ask, ask ? Phase::Approve : c.phase);
    }

    // Which buttons the card shows (the window animates a change between these).
    static int ButtonsOf(const Card& c, const Ask* ask) {
        Phase phase = ask ? Phase::Approve : c.phase;
        if (phase == Phase::Approve && ask && !ask->inRow) return ask->questions.empty() ? 1 : 2;
        if (c.composing) return 4;
        if (!c.note.empty()) return 5;
        // Stop stops the turn: none once it is over, though its subs work on.
        return (c.openable ? 0 : 16) + (phase == Phase::Work && c.stoppable && !c.turnEnd ? 3 : 0) + (c.canSay ? 8 : 0);
    }

    // Whether the mark carries the dot of a session waiting for the person.
    static bool Dotted(const Card& c, const Ask* ask) {
        Phase phase = ask ? Phase::Approve : c.phase;
        return phase == Phase::Approve || phase == Phase::Ask || c.asking || !c.subAsk.empty();
    }

    // The line over a sub's request or question saying whose it is (the row open for a sub's question Bloom passed no
    // choices for says it too); empty for the card's own.
    static std::wstring SubLine(const Card& c, const Ask* ask) {
        if (ask) return ask->sub;
        return c.composing ? c.subAsk : std::wstring();
    }

    // How high the line of the task is, with the gauge under it.
    static float TaskH(const Palette& p) {
        const Measures& z = p.size;
        return z.task.line + z.gaugeGap + (p.Ruler() ? kRuler : p.look.size.bar + kRailUnder);
    }

    // A short command starts past the terminal glyph, never to the left of the steps' words.
    static float CommandX(const Measures& z) {
        float x = z.side + z.request.x;
        return std::max(z.rowX, x + kButtonGlyph + kGlyphGap);
    }

    // The headline's words alone at (0, 0), as Run draws them in Laid::title (the window's light, drawn bright).
    void Words(ID2D1DeviceContext* dc, const Palette& p, const Laid& at, uint32_t argb) {
        dc_ = dc;
        p_ = &p;
        alpha_ = 1;
        Begin();
        Text(at.titleText, 0, 0, at.title.right - at.title.left, at.title.bottom - at.title.top, at.titleSize,
             WeightOf(p.size.title), argb);
        dc_ = nullptr;
    }

    // The shadows a card w × h throws, drawn round it at the dc's transform: for a picture of a card outside the
    // window, which has composition cast them.
    void Shadows(ID2D1DeviceContext* dc, const Palette& p, float w, float h, float radius) {
        dc_ = dc;
        p_ = &p;
        alpha_ = 1;
        Begin();
        for (const bloom::Cast& cast : {p.look.wide, p.look.foot}) Outside({0, 0, w, h}, radius, cast);
        dc_ = nullptr;
    }

    // Every pill as wide as `w` (pill.width = same: an open card's width, so opening one changes only its height; a
    // row's kRowPillW); 0: a pill is as wide as its words (kPillMinW to a card's width).
    void SamePill(float w) { samePill_ = w; }
    // A folded card as its mark alone, in a circle (pill.width = icon): no words and no clock until it opens.
    void IconPill(bool on) { iconPill_ = on; }

    // Lets go of what it keeps between draws, all made again as needed: after a lost device.
    void Reset() {
        formats_.clear();
        round_.Reset();
        cuts_.clear();
        Forget();
    }

private:
    ID2D1Factory* d2d_;
    IDWriteFactory* dwrite_;
    ComPtr<IDWriteFontFallback> fallback_;
    ComPtr<IDWriteTypography> tabular_;
    ComPtr<ID2D1SolidColorBrush> brush_;

    // Kept between draws, as a card draws the same few on every frame. What a device made (gradients, shadows) goes
    // with it (Begin); a list that a shape changing its size on every frame fills up starts over.
    static constexpr size_t kKept = 48;
    ComPtr<ID2D1Device> device_;
    struct KeptGradient {
        std::vector<bloom::Rim> stops;
        ComPtr<ID2D1LinearGradientBrush> brush;
    };
    std::vector<KeptGradient> gradients_;
    // All that lies round a rounded rectangle at (0, 0).
    struct KeptCut {
        float w, h, radius;
        ComPtr<ID2D1Geometry> shape;
    };
    std::vector<KeptCut> cuts_;
    // A soft shadow of a rounded rectangle at (0, 0), as a picture: its place, and how much of each end is its own.
    // What lies between the ends is the same all along, so a long shape's picture is a short one's drawn stretched.
    struct KeptCast {
        float w, h, radius;
        bloom::Cast cast;
        ComPtr<ID2D1Bitmap> picture;
        float left, top, width, height;
        float end;
    };
    std::vector<KeptCast> casts_;

    ID2D1DeviceContext* dc_ = nullptr;
    const Palette* p_ = nullptr;
    Pointer ptr_;
    bool ko_ = true;
    float samePill_ = bloom::LookFor(Style::kDefault, true).size.window;
    bool iconPill_ = false;
    float alpha_ = 1;  // every colour's opacity, for a part fading (Faded)
    // The buttons' row drawn round 보내기 growing into the box (SayMorph): without the button it grows from, each of
    // the others shrunk about its middle by `shrink_`.
    Act skip_ = Act::None;
    float shrink_ = 1;
    const wchar_t *icons_, *codeFont_;
    static constexpr const wchar_t* kWordFont = L"Segoe UI";
    ComPtr<ID2D1PathGeometry> claude_;  // kClaudeLogo, made at the first draw
    ComPtr<ID2D1PathGeometry> openAi_;
    ComPtr<ID2D1StrokeStyle> round_;  // round caps and joins, made at the first use (RoundEnds)
    // Text formats as Format makes them, kept: a card is laid out and drawn many times with the same few. A wrapping
    // one and a centred one are formats of their own (each is set once, when made); `dots` is the ellipsis for the
    // plain one's layouts.
    enum class Fmt { Plain, Wrap, Centre };
    struct Kept {
        std::wstring family;
        float size;
        DWRITE_FONT_WEIGHT weight;
        Fmt kind;
        ComPtr<IDWriteTextFormat> f;
        ComPtr<IDWriteInlineObject> dots;
        bool dotsTried = false;
    };
    std::deque<Kept> formats_;  // (a deque: a Kept stays where it is as more come)

    // The start of a drawing: the brush for flat colours, and what another device made forgotten.
    void Begin() {
        ComPtr<ID2D1Device> device;
        dc_->GetDevice(&device);
        if (device != device_) {
            Forget();
            device_ = device;
        }
        HRESULT hr = dc_->CreateSolidColorBrush(D2D1::ColorF(0, 0), brush_.ReleaseAndGetAddressOf());
        if (FAILED(hr)) throw DrawFailed(hr);  // everything is drawn with it
        dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }

    void Forget() {
        gradients_.clear();
        casts_.clear();
        device_.Reset();
    }

    // ---- words ----

    std::wstring Headline(const Card& c, const Ask* ask, Phase phase) const {
        bool ko = ko_;
        if (phase == Phase::Approve && ask) {
            if (!ask->questions.empty() && !ask->sub.empty())
                return ask->questions.size() == 1 ? Tr(ko, L"하위의 질문", L"Question from subtask")
                                                  : Tr(ko, L"하위의 질문 " + Num(ask->questions.size()) + L"개",
                                                       Num(ask->questions.size()) + L" questions from subtask");
            if (!ask->questions.empty()) {
                std::wstring who = c.company == "codex" ? L"Codex"
                                   : c.company == "omp" ? L"omp"
                                   : c.company == "pi"  ? L"pi"
                                                        : L"Claude";
                return ask->questions.size() == 1 ? Tr(ko, who + L"의 질문", L"Question from " + who)
                                                  : Tr(ko, who + L"의 질문 " + Num(ask->questions.size()) + L"개",
                                                       Num(ask->questions.size()) + L" questions from " + who);
            }
            if (IsCommand(*ask)) return Tr(ko, L"명령을 실행해도 될까요", L"Run this command?");
            return Tr(ko, ask->tool + L" 도구 사용을 허용할까요", L"Allow the " + ask->tool + L" tool?");
        }
        // The turn is over but subs it started still work: the card works on (WorkOn), or stays stopped, saying so.
        if (int subs = SubsAtWork(c); c.turnEnd && subs > 0 && phase != Phase::Ask) {
            std::wstring n = Num(subs);
            std::wstring en = n + (subs == 1 ? L" subtask running" : L" subtasks running");
            return phase == Phase::Stopped ? Tr(ko, L"중단됨, 하위 " + n + L"개 진행 중", L"Stopped, " + en)
                                           : Tr(ko, L"하위 " + n + L"개 진행 중", en);
        }
        if (phase == Phase::Done) {
            // How long it all took: the turn, and its subs' work after it.
            Ms took = std::max(c.turnEnd.value_or(c.turnStart), c.subsEnd) - c.turnStart;
            std::wstring done = Tr(ko, Duration(true, took, true) + L" 만에 완료", L"Completed in " + Duration(false, took, true));
            if (c.filesChanged > 0)
                done += Tr(ko, L", 파일 " + Num(c.filesChanged) + L"개 바뀜",
                           L", " + Num(c.filesChanged) + (c.filesChanged == 1 ? L" file changed" : L" files changed"));
            return done;
        }
        if (c.failed) return Tr(ko, L"실패", L"Failed");
        if (phase == Phase::Stopped) return Tr(ko, L"중단됨", L"Stopped");
        const Step* s = Under(c);
        // Claude Code waits for the person in its own window (a permission Bloom did not pass on).
        if (phase == Phase::Ask && !(s && (s->icon == Icon::Question || s->icon == Icon::Plan)))
            return Tr(ko, L"승인을 기다리는 중", L"Waiting for approval");
        if (s) return s->running;
        return Tr(ko, L"생각하는 중…", L"Thinking…");
    }

    // The icon before the headline: what is under way. None beside what is asked, nor once the turn is over (the mark
    // says it).
    static std::optional<Icon> HeadIcon(const Card& c, const Ask* ask, Phase phase) {
        if ((phase == Phase::Approve && ask) || phase == Phase::Done || phase == Phase::Stopped) return std::nullopt;
        if (c.turnEnd && SubsAtWork(c) > 0) return Icon::Agent;  // "하위 2개 진행 중"
        if (const Step* s = Under(c)) return s->icon;
        return Icon::Think;
    }

    // Where the headline's words start: after the icon when there is one.
    static float TitleX(const Head& head, const Card& c, const Ask* ask, Phase phase) {
        return head.titleX + (HeadIcon(c, ask, phase) ? kIcon + 7 : 0);
    }

    // The headline and the icon before it, the words up to the clock at clockX.
    void Title(const Head& head, const Card& c, const Ask* ask, Phase phase, float clockX, uint32_t ink) {
        if (auto icon = HeadIcon(c, ask, phase))
            Glyph(IconGlyph(*icon), head.titleX, head.y - kIcon / 2, kIcon, kIcon, p_->look.dim, 14);
        const Type& title = p_->size.title;
        const float x = TitleX(head, c, ask, phase);
        Text(Headline(c, ask, phase), x, head.y - title.line / 2, clockX - 10 - x, title.line, title.size,
             WeightOf(title), ink);
    }

    // A group of what is under the header, from `y`: the look's region under it, as round in the corners of all the
    // groups together as the look wants it there (`first`, `last`: whether it has the upper ones, the lower ones), and
    // what `lay` puts on it, which is given where to start and returns where it ended. Returns the group's lower edge.
    template <class F>
    float Group(float y, Laid& L, bool asking, bool first, bool last, F&& lay) {
        const bloom::Look& k = p_->look;
        const float gap = p_->size.edge, pad = p_->size.pad;
        if (dc_ && !asking) {
            Laid measured;
            measured.w = L.w;
            ID2D1DeviceContext* dc = std::exchange(dc_, nullptr);
            const float bottom = lay(measured, y + pad) + pad;
            dc_ = dc;
            const D2D1_RECT_F r{gap, y, L.w - gap, bottom};
            const float middle = std::round((y + bottom) / 2);
            for (bool upper : {true, false}) {
                dc_->PushAxisAlignedClip(
                    {r.left - 1, upper ? r.top - 1 : middle, r.right + 1, upper ? middle : r.bottom + 1},
                    D2D1_ANTIALIAS_MODE_ALIASED);
                Plane(r, (upper ? first : last) ? k.corner.outer : k.corner.region, k.region);
                dc_->PopAxisAlignedClip();
            }
        }
        return lay(L, y + pad) + pad;
    }

    // The task, its step and the gauge. Under the pointer the tool and model share the task's line.
    float TaskLine(const Card& c, const Ask* ask, float y, float w, Ms now, const Motion& m) {
        const Palette& p = *p_;
        const bloom::Look& k = p.look;
        const Measures& z = p.size;
        const float bottom = y + TaskH(p);
        if (!dc_) return bottom;
        constexpr float kApart = 12;
        const Pieces steps = PiecesOf(c, now, m);
        float start = z.side, end = w - z.side;
        const float under = y + z.task.line + z.gaugeGap;
        p.Ruler() ? Ruler(steps, start, under, end - start) : Rail(steps, start, under, end - start);
        const float middle = y + z.task.line / 2;

        int n = int(c.steps.size());
        std::wstring step = Over(c) ? (ko_ ? Num(n) + L"단계" : Num(n) + (n == 1 ? L" step" : L" steps"))
                                    : (ko_ ? L"단계 " + Num(std::max(n, 1)) : L"Step " + Num(std::max(n, 1)));
        constexpr float kStepH = 30;
        if (auto l = Layout(step, 4000, kStepH, z.small, DWRITE_FONT_WEIGHT_NORMAL, true)) {
            DWRITE_TEXT_METRICS size{};
            l->GetMetrics(&size);
            end -= std::ceil(size.widthIncludingTrailingWhitespace);
            Color(k.faint);
            dc_->DrawTextLayout({end, middle - kStepH / 2 + Centred(l.Get(), z.small)}, l.Get(), brush_.Get());
            end -= kApart;
        }
        std::wstring task = c.title.empty() ? c.model : c.title;
        if (ptr_.on) {
            std::wstring more;
            auto add = [&](const std::wstring& s) {
                if (!s.empty()) more += (more.empty() ? L"" : L", ") + s;
            };
            if (ask && ask->questions.empty()) add(ask->tool);
            if (!c.title.empty()) add(c.model);
            if (!c.statusFiles && c.context)
                add(Num(std::llround(*c.context)) + L"%");
            else if (c.contextTokens > 0)
                add(Num(c.contextTokens) + Tr(ko_, L" 토큰", L" tokens"));
            if (!more.empty()) {
                float mw = std::min(TextW(more, z.small, DWRITE_FONT_WEIGHT_NORMAL, true), (end - start) * 0.75f);
                Text(more, end - mw, y, mw + 1, z.task.line, z.small, DWRITE_FONT_WEIGHT_NORMAL, k.faint, true);
                end -= mw + kApart;
            }
        }
        Text(task, start, y, end - start, z.task.line, z.task.size, DWRITE_FONT_WEIGHT_NORMAL, k.dim);
        return bottom;
    }

    // Segoe Fluent Icons (the same code points in Segoe MDL2 Assets).
    static wchar_t IconGlyph(Icon i) {
        switch (i) {
            case Icon::Read: return L'\xE8A5';      // Document
            case Icon::Search: return L'\xE721';    // Search
            case Icon::Edit: return L'\xE70F';      // Edit
            case Icon::Shell: return L'\xE756';     // CommandPrompt
            case Icon::Web: return L'\xE774';       // Globe
            case Icon::Agent: return L'\xE99A';     // Robot
            case Icon::Skill: return L'\xE82F';     // Lightbulb
            case Icon::Question: return L'\xE897';  // Help
            case Icon::Plan: return L'\xE8FD';      // BulletedList
            case Icon::Mcp: return L'\xE943';       // Code
            case Icon::Todo: return L'\xE9D5';      // CheckList
            case Icon::Think: return L'\xE945';     // LightningBolt... a spark
            case Icon::Wait: return L'\xE72E';      // Lock
            default: return L'\xE9CE';              // Unknown... a dot
        }
    }

    // ---- drawing helpers ----

    void Color(uint32_t argb, float opacity = 1) {
        brush_->SetColor(si::draw_impl::Color(argb, opacity * alpha_));
    }

    // Direct2D's Gaussian blur (CLSID_D2D1GaussianBlur; its first property is the standard deviation, in DIPs).
    static constexpr GUID kBlurEffect{0x1feb6d69, 0x2fe6, 0x4ac9, {0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5}};

    // Whatever `draw` draws, at `alpha`, `dy` lower and blurred by `blur` (a part changing). Blurred, it is recorded
    // in the card's own space and drawn through the blur at the dc's transform. Without a dc it only lays out.
    template <class F>
    void Faded(float alpha, float dy, float blur, F&& draw) {
        if (!dc_) {
            draw();
            return;
        }
        float was = alpha_;
        alpha_ = was * std::clamp(alpha, 0.0f, 1.0f);
        D2D1_MATRIX_3X2_F t;
        dc_->GetTransform(&t);
        ComPtr<ID2D1Image> target;
        ComPtr<ID2D1CommandList> list;
        ComPtr<ID2D1Effect> fx;
        if (blur >= 0.05f && SUCCEEDED(dc_->CreateEffect(kBlurEffect, &fx)) && SUCCEEDED(dc_->CreateCommandList(&list))) {
            dc_->GetTarget(&target);
            dc_->SetTarget(list.Get());
            dc_->SetTransform(D2D1::Matrix3x2F::Translation(0, dy));
            draw();
            dc_->SetTarget(target.Get());
            dc_->SetTransform(t);
            if (SUCCEEDED(list->Close())) {
                fx->SetInput(0, list.Get());
                fx->SetValue(0u, blur);
                dc_->DrawImage(fx.Get());
            }
        } else {
            dc_->SetTransform(D2D1::Matrix3x2F::Translation(0, dy) * t);
            draw();
            dc_->SetTransform(t);
        }
        alpha_ = was;
    }

    void Fill(D2D1_RECT_F r, float radius, uint32_t argb) {
        Color(argb);
        dc_->FillRoundedRectangle({r, radius, radius}, brush_.Get());
    }

    // A gradient's brush, its stops' places still to be set (none when it can't be made).
    ComPtr<ID2D1LinearGradientBrush> Gradient(const std::vector<bloom::Rim>& stops) {
        std::vector<D2D1_GRADIENT_STOP> ramp;
        for (const bloom::Rim& s : stops) ramp.push_back({s.at, si::draw_impl::Color(s.colour)});
        ComPtr<ID2D1GradientStopCollection> made;
        ComPtr<ID2D1LinearGradientBrush> brush;
        if (SUCCEEDED(dc_->CreateGradientStopCollection(ramp.data(), UINT32(ramp.size()), &made)))
            dc_->CreateLinearGradientBrush({{0, 0}, {0, 1}}, made.Get(), &brush);
        return brush;
    }

    // The brush for colours running down from `top` to `bottom` (the flat colours' brush when they are one, or the
    // gradient can't be made).
    ID2D1Brush* Down(const std::vector<bloom::Rim>& stops, float top, float bottom) {
        auto same = [](const bloom::Rim& a, const bloom::Rim& b) { return a.at == b.at && a.colour == b.colour; };
        auto other = [&](const bloom::Rim& s) { return s.colour != stops[0].colour; };
        if (std::any_of(stops.begin(), stops.end(), other)) {
            auto kept = std::find_if(gradients_.begin(), gradients_.end(), [&](const KeptGradient& k) {
                return std::equal(k.stops.begin(), k.stops.end(), stops.begin(), stops.end(), same);
            });
            if (kept == gradients_.end())
                if (auto brush = Gradient(stops)) {
                    if (gradients_.size() >= kKept) gradients_.clear();
                    gradients_.push_back({stops, brush});
                    kept = gradients_.end() - 1;
                }
            if (kept != gradients_.end()) {
                kept->brush->SetStartPoint({0, top});
                kept->brush->SetEndPoint({0, bottom});
                kept->brush->SetOpacity(alpha_);
                return kept->brush.Get();
            }
        }
        Color(stops[0].colour);
        return brush_.Get();
    }

    // The card's ground, its glass's tint or the solid panel, and the line inside its outline.
    void Body(float w, float h, float radius, bool asking = false) {
        const bloom::Look& k = p_->look;
        dc_->FillRectangle({0, 0, w, h}, Down(bloom::FillStops(p_->Glass() ? k.panel : k.solid), 0, h));
        if (asking) {
            // One surface under the header, the question and its actions, even where leadPane is transparent.
            const bloom::Fill pane{bloom::Joined(k.leadPane, k.region.fill.top),
                                   bloom::Joined(k.leadPane, k.region.fill.bottom)};
            dc_->FillRectangle({0, 0, w, h}, Down(bloom::FillStops(pane), 0, h));
        }
        Edge({0, 0, w, h}, radius, bloom::RimStops(k, h, radius));
    }

    // The places from the `from`th on, as Faded draws what is there: `dy` lower and at `alpha`.
    static void Drawn(Laid& L, size_t from, float alpha, float dy) {
        for (size_t i = from; i < L.hits.size(); i++) {
            L.hits[i].seen *= alpha;
            L.hits[i].r.top += dy, L.hits[i].r.bottom += dy;
        }
    }

    // Something that lies on the card, as its look has it: its shadows round it, its fill (`over` instead: the one it
    // has under the pointer), then the line inside its edge.
    void Plane(D2D1_RECT_F r, float radius, const bloom::Surface& s, const bloom::Fill* over = nullptr) {
        const float w = r.right - r.left, h = r.bottom - r.top;
        if (w <= 0 || h <= 0) return;
        radius = std::min({radius, w / 2, h / 2});
        for (const bloom::Cast& c : s.outside) Outside(r, radius, c);
        dc_->FillRoundedRectangle({r, radius, radius}, Down(bloom::FillStops(over ? *over : s.fill), r.top, r.bottom));
        if (s.Lined()) Edge(r, radius, bloom::RimStops(s.rim, h, radius));
    }

    // A line `thick` DIPs wide just inside the edge, its colours from the shape's top to its bottom.
    void Edge(D2D1_RECT_F r, float radius, const std::vector<bloom::Rim>& stops, float thick = 1) {
        ID2D1Brush* brush = Down(stops, r.top, r.bottom);
        const float half = thick / 2, in = std::max(radius - half, 0.0f);
        dc_->DrawRoundedRectangle({{r.left + half, r.top + half, r.right - half, r.bottom - half}, in, in}, brush,
                                  thick);
    }
    // ... in one colour: the quiet line round a plane that has no surface of its own in the look.
    void Outline(D2D1_RECT_F r, float radius, uint32_t argb, float thick = 1) {
        Edge(r, std::min({radius, (r.right - r.left) / 2, (r.bottom - r.top) / 2}), {{0, argb}}, thick);
    }

    // The shadow `r` throws, round it only: nothing darkens what shows through it.
    void Outside(D2D1_RECT_F r, float radius, const bloom::Cast& c) {
        if (!(c.colour >> 24)) return;
        ID2D1Geometry* shape = Around(r.right - r.left, r.bottom - r.top, radius);
        if (!shape) return;
        dc_->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                              D2D1::Matrix3x2F::Translation(r.left, r.top)),
                       nullptr);
        Shade(r, radius, c);
        dc_->PopLayer();
    }

    // All that lies round the rounded rectangle w × h at (0, 0), kept (cuts_).
    ID2D1Geometry* Around(float w, float h, float radius) {
        for (const KeptCut& k : cuts_)
            if (k.w == w && k.h == h && k.radius == radius) return k.shape.Get();
        constexpr float kFar = 400;  // past any shadow
        ComPtr<ID2D1RoundedRectangleGeometry> own;
        ComPtr<ID2D1RectangleGeometry> all;
        ComPtr<ID2D1PathGeometry> path;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(d2d_->CreateRoundedRectangleGeometry({{0, 0, w, h}, radius, radius}, &own)) ||
            FAILED(d2d_->CreateRectangleGeometry({-kFar, -kFar, w + kFar, h + kFar}, &all)) ||
            FAILED(d2d_->CreatePathGeometry(&path)) || FAILED(path->Open(&sink)))
            return nullptr;
        HRESULT hr = all->CombineWithGeometry(own.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.Get());
        if (FAILED(sink->Close()) || FAILED(hr)) return nullptr;
        if (cuts_.size() >= kKept) cuts_.clear();
        cuts_.push_back({w, h, radius, path});
        return cuts_.back().shape.Get();
    }

    // The picture of the shadow `r` throws, at its place.
    void Shade(D2D1_RECT_F r, float radius, const bloom::Cast& c) {
        const float w = r.right - r.left;
        const KeptCast* k = CastOf(w, r.bottom - r.top, radius, c);
        if (!k) return;
        // The ends as they are, the part between them stretched over what the shape has more. Drawn without softened
        // edges, so that no seam shows between the parts.
        const float x = r.left + k->left, y = r.top + k->top, more = w - k->w;
        D2D1_ANTIALIAS_MODE was = dc_->GetAntialiasMode();
        dc_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        auto part = [&](float from, float to, float at, float till) {
            D2D1_RECT_F dst{x + at, y, x + till, y + k->height}, src{from, 0, to, k->height};
            dc_->DrawBitmap(k->picture.Get(), &dst, alpha_, D2D1_INTERPOLATION_MODE_LINEAR, &src);
        };
        if (more <= 0) {
            part(0, k->width, 0, k->width);
        } else {
            part(0, k->end, 0, k->end);
            part(k->end, k->width - k->end, k->end, k->width - k->end + more);
            part(k->width - k->end, k->width, k->width - k->end + more, k->width + more);
        }
        dc_->SetAntialiasMode(was);
    }

    // ... made once for a height and corner: how much of each pixel the shape covers, blurred along both ways.
    const KeptCast* CastOf(float w, float h, float radius, const bloom::Cast& c) {
        const float past = std::ceil(c.blur * 1.5f) + 1;  // three deviations
        const float grow = c.spread;
        const float r = std::max(0.0f, radius + grow), end = std::ceil(2 * past + r);
        const float reach = past + grow;  // from the shape's edge to the picture's
        const float all = w + 2 * reach, enough = 2 * end + 2;
        if (all > enough) w -= all - enough;
        for (const KeptCast& k : casts_)
            if (k.w == w && k.h == h && k.radius == radius && k.cast.down == c.down && k.cast.blur == c.blur &&
                k.cast.spread == c.spread && k.cast.colour == c.colour)
                return &k;
        if (w + 2 * grow <= 0 || h + 2 * grow <= 0) return nullptr;  // smaller than nothing: no shadow

        const float dense = c.blur < 8 ? 2.0f : 1.0f;  // pixels a DIP: a small blur needs more
        const float left = -reach, top = -reach + c.down;
        const int pw = int(std::ceil((w + 2 * reach) * dense)), ph = int(std::ceil((h + 2 * reach) * dense));
        const float halfW = w / 2 + grow, halfH = h / 2 + grow, round = std::min({r, halfW, halfH});
        std::vector<float> cover(size_t(pw) * ph), line(size_t(std::max(pw, ph)));
        for (int y = 0; y < ph; y++)
            for (int x = 0; x < pw; x++) {
                float dx = std::fabs(left + (x + 0.5f) / dense - w / 2) - (halfW - round);
                float dy = std::fabs(top + (y + 0.5f) / dense - h / 2 - c.down) - (halfH - round);
                float away =
                    std::min(std::max(dx, dy), 0.0f) + std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) - round;
                cover[size_t(y) * pw + x] = std::clamp(0.5f - away * dense, 0.0f, 1.0f);
            }
        const float deviation = c.blur / 2 * dense;
        const int span = int(std::ceil(3 * deviation));
        std::vector<float> weight(size_t(span) + 1);
        float sum = 0;
        for (int i = 0; i <= span; i++) {
            weight[i] = std::exp(-float(i * i) / (2 * deviation * deviation));
            sum += i ? 2 * weight[i] : weight[i];
        }
        auto blur = [&](size_t start, size_t step, int n) {
            for (int i = 0; i < n; i++) line[i] = cover[start + i * step];
            for (int i = 0; i < n; i++) {
                float v = line[i] * weight[0];
                for (int j = 1; j <= span; j++)
                    v += weight[j] * ((i >= j ? line[i - j] : 0) + (i + j < n ? line[i + j] : 0));
                cover[start + i * step] = v / sum;
            }
        };
        if (span > 0) {
            for (int y = 0; y < ph; y++) blur(size_t(y) * pw, 1, pw);
            for (int x = 0; x < pw; x++) blur(size_t(x), size_t(pw), ph);
        }
        std::vector<uint32_t> pixels(cover.size());
        const float strength = float(c.colour >> 24) / 255;
        for (size_t i = 0; i < cover.size(); i++) {
            float a = strength * std::clamp(cover[i], 0.0f, 1.0f);
            uint32_t out = uint32_t(std::lround(255 * a)) << 24;
            for (int s = 0; s < 24; s += 8) out |= uint32_t(std::lround(float((c.colour >> s) & 0xFF) * a)) << s;
            pixels[i] = out;
        }
        ComPtr<ID2D1Bitmap> picture;
        D2D1_BITMAP_PROPERTIES as{{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96 * dense, 96 * dense};
        if (FAILED(dc_->CreateBitmap(D2D1::SizeU(pw, ph), pixels.data(), UINT32(pw) * 4, as, &picture))) return nullptr;
        if (casts_.size() >= kKept) casts_.clear();
        casts_.push_back({w, h, radius, c, picture, left, top, pw / dense, ph / dense, end});
        return &casts_.back();
    }

    // The format for the words (kept: formats_). Plain: one line, centred in its height; Wrap: lines wrapped from the
    // top; Centre: plain and centred across too (a glyph).
    Kept* Format(float size, DWRITE_FONT_WEIGHT weight, const wchar_t* family = kWordFont, Fmt kind = Fmt::Plain) {
        for (Kept& k : formats_)
            if (k.size == size && k.weight == weight && k.kind == kind && k.family == family) return &k;
        ComPtr<IDWriteTextFormat> f;
        dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                  L"", &f);
        if (!f) return nullptr;
        si::draw_impl::SetFallback(f.Get(), fallback_.Get());
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if (kind == Fmt::Wrap) {
            if (FAILED(f->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK))) f->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        } else if (kind == Fmt::Centre) {
            f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        formats_.push_back({family, size, weight, kind, std::move(f)});
        return &formats_.back();
    }

    ComPtr<IDWriteTextLayout> Layout(const std::wstring& s,
                                     float w,
                                     float h,
                                     float size,
                                     DWRITE_FONT_WEIGHT weight,
                                     bool tabular,
                                     bool wrap = false,
                                     bool code = false) {
        Kept* k = Format(size, weight, code ? codeFont_ : kWordFont, wrap ? Fmt::Wrap : Fmt::Plain);
        ComPtr<IDWriteTextLayout> l;
        if (!k) return l;
        dwrite_->CreateTextLayout(s.c_str(), UINT32(s.size()), k->f.Get(), std::max(w, 1.0f), std::max(h, 1.0f), &l);
        if (!l) return l;
        DWRITE_TEXT_RANGE all{0, UINT32(s.size())};
        if (tabular && tabular_) l->SetTypography(tabular_.Get(), all);
        if (!wrap) {
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            if (!k->dotsTried) {
                k->dotsTried = true;
                dwrite_->CreateEllipsisTrimmingSign(k->f.Get(), &k->dots);
            }
            if (k->dots) l->SetTrimming(&trim, k->dots.Get());
        }
        return l;
    }

    static DWRITE_FONT_WEIGHT WeightOf(const Type& t) {
        return t.strong ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
    }

    float TextW(const std::wstring& s, float size, DWRITE_FONT_WEIGHT weight, bool tabular = false) {
        auto l = Layout(s, 4000, 40, size, weight, tabular);
        DWRITE_TEXT_METRICS m{};
        if (!l || FAILED(l->GetMetrics(&m))) return 0;
        return std::ceil(m.widthIncludingTrailingWhitespace);
    }

    // The lines a text takes wrapped at `w`.
    int Lines(const std::wstring& s, float w, const Type& t) {
        if (s.empty()) return 0;
        auto l = Layout(s, w, 4000, t.size, WeightOf(t), false, true, t.code);
        DWRITE_TEXT_METRICS m{};
        if (!l || FAILED(l->GetMetrics(&m))) return 1 << 20;
        return int(m.lineCount);
    }

    // The height a wrapped text takes, at most `lines` lines.
    float TextH(const std::wstring& s, float w, const Type& t, int lines) {
        return float(std::clamp(Lines(s, w, t), 1, std::max(lines, 1))) * t.line;
    }

    // How far down a line of words laid out in the middle of its height has to go for its letters to be there,
    // whichever font they fell back to.
    static float Centred(IDWriteTextLayout* line, float size) {
        DWRITE_LINE_METRICS m{};
        UINT32 count = 0;
        line->GetLineMetrics(&m, 1, &count);
        return m.height > 0 ? m.height / 2 - m.baseline + size * kInkMiddle : 0;
    }

    void Text(const std::wstring& s,
              float x,
              float y,
              float w,
              float h,
              float size,
              DWRITE_FONT_WEIGHT weight,
              uint32_t argb,
              bool tabular = false) {
        if (!dc_ || s.empty() || w <= 0) return;
        auto l = Layout(s, w, h, size, weight, tabular);
        if (!l) return;
        Color(argb);
        dc_->DrawTextLayout({x, y + Centred(l.Get(), size)}, l.Get(), brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Wrapped text in at most `lines` lines: a longer one ends in an ellipsis on its last line (Fits keeps Bloom's
    // request from needing more; a T3 session's question may).
    void Wrapped(const std::wstring& s, float x, float y, float w, const Type& t, int lines, uint32_t argb) {
        if (!dc_ || s.empty() || lines <= 0) return;
        auto l = Layout(s, w, lines * t.line + 1, t.size, WeightOf(t), false, true, t.code);
        if (!l) return;
        // Each line's letters in the middle of its height.
        l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, t.line, t.line / 2 + t.size * kInkMiddle);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> dots;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(l.Get(), &dots))) l->SetTrimming(&trim, dots.Get());
        Color(argb);
        dc_->PushAxisAlignedClip({x, y, x + w, y + lines * t.line}, D2D1_ANTIALIAS_MODE_ALIASED);
        dc_->DrawTextLayout({x, y}, l.Get(), brush_.Get());
        dc_->PopAxisAlignedClip();
    }

    void Glyph(wchar_t g, float x, float y, float w, float h, uint32_t argb, float size) {
        if (!dc_) return;
        Kept* k = Format(size, DWRITE_FONT_WEIGHT_NORMAL, icons_, Fmt::Centre);
        if (!k) return;
        Color(argb);
        wchar_t s[2] = {g, 0};
        dc_->DrawText(s, 1, k->f.Get(), {x, y, x + w, y + h}, brush_.Get());
    }

    static D2D1_RECT_F About(D2D1_POINT_2F at, float half) {
        return {at.x - half, at.y - half, at.x + half, at.y + half};
    }

    // ---- the mark ----
    // The logo, on a plane of its own; a check when done, a square when stopped; a dot when the session waits for the
    // person.

    // The mark as a close button: a control in its plane's shape, an X in it.
    void CloseMark(D2D1_POINT_2F at, const Head& head) {
        const Palette& p = *p_;
        Plane(About(at, head.mark / 2), head.corner, p.look.control, &p.look.controlOver);
        ID2D1StrokeStyle* round = RoundEnds();
        Color(p.look.text);
        float r = 3.9f;
        dc_->DrawLine({at.x - r, at.y - r}, {at.x + r, at.y + r}, brush_.Get(), 1.6f, round);
        dc_->DrawLine({at.x - r, at.y + r}, {at.x + r, at.y - r}, brush_.Get(), 1.6f, round);
    }

    void Mark(D2D1_POINT_2F at,
              const Head& head,
              std::string_view company,
              Phase phase,
              bool dot,
              bool ring,
              const Motion& m) {
        const Palette& p = *p_;
        auto piece = [&] {
            const D2D1_RECT_F seat = About(at, head.mark / 2);
            Fill(seat, head.corner, p.look.tile);
            Outline(seat, head.corner, p.look.line);
        };
        if (phase == Phase::Done) {
            // The check grows in (a little past its size and back) over the working mark fading.
            float k = std::clamp(m.check, 0.0f, 1.0f);
            if (k < 1)
                Faded(1 - std::min(1.0f, 2 * k), 0, 0, [&] {
                    piece();
                    Logo(at, head.logo, company);
                });
            D2D1_MATRIX_3X2_F was;
            dc_->GetTransform(&was);
            float s = 0.6f + 0.4f * Pop(k);
            dc_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, at) * was);
            Faded(std::min(1.0f, 2 * k), 0, 0, [&] { Check(at, head.done); });
            dc_->SetTransform(was);
            return;
        }
        piece();
        if (phase == Phase::Stopped) {
            Fill(About(at, 4), 1.5f, p.look.quiet);
            return;
        }
        Logo(at, head.logo, company);
        if (ring && phase == Phase::Work) {
            // A still ring, as the window's turning one looks at one moment (a quarter and a bit of the circle).
            ComPtr<ID2D1PathGeometry> arc;
            ComPtr<ID2D1GeometrySink> sink;
            const float r = head.ring;
            if (SUCCEEDED(d2d_->CreatePathGeometry(&arc)) && SUCCEEDED(arc->Open(&sink))) {
                double a0 = -2.4, a1 = -0.6;
                sink->BeginFigure({at.x + float(std::cos(a0)) * r, at.y + float(std::sin(a0)) * r},
                                  D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddArc({{at.x + float(std::cos(a1)) * r, at.y + float(std::sin(a1)) * r},
                              {r, r},
                              0,
                              D2D1_SWEEP_DIRECTION_CLOCKWISE,
                              D2D1_ARC_SIZE_SMALL});
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                sink->Close();
                Color(p.mark);
                dc_->DrawGeometry(arc.Get(), brush_.Get(), kRingW, RoundEnds());
            }
        }
        if (dot) {
            // The dot pops in: a little past its size and back. Round it a rim in the card's own ground.
            float k = std::clamp(m.dot, 0.0f, 1.0f), s = std::max(0.0f, Pop(k)), out = head.mark / 2 * 0.74f;
            D2D1_POINT_2F d{at.x + out, at.y - out};
            Faded(std::min(1.0f, 3 * k), 0, 0, [&] {
                Color(p.look.solid.top);
                dc_->FillEllipse({d, 5 * s, 5 * s}, brush_.Get());
                Color(p.mark);
                dc_->FillEllipse({d, 3.5f * s, 3.5f * s}, brush_.Get());
            });
        }
    }

    // Round caps and joins (kept: round_).
    ID2D1StrokeStyle* RoundEnds() {
        if (!round_)
            d2d_->CreateStrokeStyle({D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND,
                                     10, D2D1_DASH_STYLE_SOLID, 0},
                                    nullptr, 0, &round_);
        return round_.Get();
    }

    void Logo(D2D1_POINT_2F at, float size, std::string_view company) {
        const bool openAi = company == "codex";
        Color(company == "claude" ? p_->logo : openAi ? p_->codexLogo : p_->inkLogo);
        if (company == "omp" || company == "pi") {
            // Bloom's terminal prompt, in the same box as the other marks.
            if (auto word = Layout(company == "pi" ? L"pi" : L">_", size * 2, size * 2, size * .82f,
                                   DWRITE_FONT_WEIGHT_BOLD, false)) {
                word->SetFontFamilyName(L"Cascadia Mono", {0, 2});
                word->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                word->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                dc_->DrawTextLayout({at.x - size, at.y - size}, word.Get(), brush_.Get());
            }
            return;
        }
        auto& geometry = openAi ? openAi_ : claude_;
        if (!geometry) geometry = si::draw_impl::ParsePath(d2d_, openAi ? kOpenAiLogo : kClaudeLogo);
        if (!geometry) return;
        const float side = openAi ? 180 : 24;
        const float k = size / (openAi ? 150 : 24);
        D2D1_MATRIX_3X2_F was;
        dc_->GetTransform(&was);
        dc_->SetTransform(D2D1::Matrix3x2F::Scale(k, k) *
                          D2D1::Matrix3x2F::Translation(at.x - side * k / 2, at.y - side * k / 2) * was);
        dc_->FillGeometry(geometry.Get(), brush_.Get());
        dc_->SetTransform(was);
    }

    // The done mark: a ring where the turning one was, and a tick, in the ok colour.
    void Check(D2D1_POINT_2F at, float r) {
        Color(p_->done);
        dc_->DrawEllipse({at, r, r}, brush_.Get(), 1.5f);
        ComPtr<ID2D1PathGeometry> tick;
        ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(d2d_->CreatePathGeometry(&tick)) && SUCCEEDED(tick->Open(&sink))) {
            const float k = r / 9.5f;
            sink->BeginFigure({at.x - 4.2f * k, at.y + 0.2f * k}, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine({at.x - 1.2f * k, at.y + 3.1f * k});
            sink->AddLine({at.x + 4.4f * k, at.y - 3.0f * k});
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            dc_->DrawGeometry(tick.Get(), brush_.Get(), 1.6f, RoundEnds());
        }
    }

    // ---- the steps ----

    // The pieces the gauge of the steps is made of: one each (the oldest folded into the first when there are more than
    // kSegments), how wide each is beside the others and how far it is filled. None for steps not yet taken: their
    // number is not known. A step coming in grows its piece from nothing as the one before fills up.
    struct Pieces {
        int n = 0;
        float width[kSegments], filled[kSegments], all = 0;
        float gaps = 0;  // how many gaps there are between them, one still growing counted as far as it is
    };
    static Pieces PiecesOf(const Card& c, Ms now, const Motion& m) {
        Pieces s;
        int n = int(c.steps.size());
        s.n = std::clamp(n, 1, kSegments);
        const Card* was = RowsWas(c, m);
        float k = Ease(m.rows);
        int had = was ? std::clamp(int(was->steps.size()), 1, kSegments) : s.n;
        const Step* wasCur = was && int(was->steps.size()) <= kSegments && !Over(*was) ? Current(*was) : nullptr;
        const Step* cur = Current(c);
        bool over = Over(c);
        for (int i = 0; i < s.n; i++) {
            s.width[i] = i >= had ? k : 1;
            s.all += s.width[i];
            if (i > 0) s.gaps += s.width[i];
            float part = 1;
            if (n == 0) part = over ? 1.0f : 0.0f;
            else if (i == s.n - 1 && cur && !over)
                part = Filling(now - cur->startedAt);
            else if (wasCur && i == had - 1) part = Filling(now - wasCur->startedAt) * (1 - k) + k;
            s.filled[i] = part;
        }
        return s;
    }

    // A slim rail, its two ends round, cut into the pieces by gaps of kRailGap. The end of what is filled is round too
    // while its step runs. The cuts and the rail's height are whole pixels, so that every gap looks alike at any scale.
    // One path per ink.
    static constexpr float kRailGap = 2;
    static constexpr float kRailUnder = 4;  // so that it is as far from its group's edge as the letters over it are
    void Rail(const Pieces& steps, float x, float y, float w) {
        D2D1_MATRIX_3X2_F t;
        dc_->GetTransform(&t);
        if (w <= 0 || t._11 <= 0 || t._22 <= 0) return;
        auto across = [&](float v) { return (std::round(v * t._11 + t._31) - t._31) / t._11; };
        const float h = std::max(1.0f, std::round(p_->look.size.bar * t._22)) / t._22;
        const float top = (std::round(y * t._22 + t._32) - t._32) / t._22, bottom = top + h;
        const float gap = std::max(1.0f, std::round(kRailGap * t._11)) / t._11;
        const float unit = std::max(w - gap * steps.gaps, 0.0f) / std::max(steps.all, 0.001f);
        for (bool lit : {false, true}) {
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            float at = x;
            for (int i = 0; i < steps.n; i++) {
                if (i > 0) at += gap * steps.width[i];
                const float end = at + unit * steps.width[i], part = std::clamp(steps.filled[i], 0.0f, 1.0f);
                const float left = across(at), whole = across(end), right = lit ? left + (whole - left) * part : whole;
                at = end;
                if (right <= left || (!lit && part >= 1)) continue;
                if (!sink) {
                    HRESULT hr = d2d_->CreatePathGeometry(&path);
                    if (SUCCEEDED(hr)) hr = path->Open(&sink);
                    if (FAILED(hr)) throw DrawFailed(hr);
                }
                const bool first = i == 0, last = i == steps.n - 1 || (lit && part < 1);
                const float bend = std::min(h / 2, (right - left) / (first && last ? 2 : 1));
                const float from = left + (first ? bend : 0), to = right - (last ? bend : 0);
                auto turn = [&](float to_x, float to_y) {
                    sink->AddArc({{to_x, to_y}, {bend, h / 2}, 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL});
                };
                sink->BeginFigure({from, top}, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddLine({to, top});
                last ? turn(to, bottom) : sink->AddLine({to, bottom});
                sink->AddLine({from, bottom});
                if (first) turn(from, top);
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }
            if (!sink) continue;
            HRESULT hr = sink->Close();
            if (FAILED(hr)) throw DrawFailed(hr);
            Color(lit ? p_->mark : p_->look.track);
            dc_->FillGeometry(path.Get(), brush_.Get());
        }
    }

    // A ruler that stays still as the pieces grow over it. Each piece starts with a taller tick. Snap the left
    // edge and the width separately so neighbours have equal weight even at fractional scales. One path per ink.
    static constexpr float kRuler = 14, kShortTick = 10, kTick = 2, kTickStep = 6;
    void Ruler(const Pieces& steps, float x, float y, float w) {
        D2D1_MATRIX_3X2_F t;
        dc_->GetTransform(&t);
        if (w < kTick || t._11 <= 0 || t._22 <= 0) return;
        const float width = std::max(1.0f, std::round(kTick * t._11)) / t._11;
        const float unit = w / std::max(steps.all, 0.001f);
        const int last = int(std::lround((w - kTick) / kTickStep));
        for (bool lit : {false, true}) {
            ComPtr<ID2D1PathGeometry> path;
            ComPtr<ID2D1GeometrySink> sink;
            float start = x;
            int tick = 0;
            for (int i = 0; i < steps.n; i++) {
                const float end = start + unit * steps.width[i], part = steps.filled[i];
                for (bool first = true; tick <= last; tick++, first = false) {
                    const float at = x + tick * kTickStep, middle = at + kTick / 2;
                    if (middle >= end) break;
                    const bool on = part > 0 && (first || middle - start <= part * (end - start));
                    if (on != lit) continue;
                    if (!sink) {
                        HRESULT hr = d2d_->CreatePathGeometry(&path);
                        if (SUCCEEDED(hr)) hr = path->Open(&sink);
                        if (FAILED(hr)) throw DrawFailed(hr);
                    }
                    const float h = first ? kRuler : kShortTick;
                    const float left = (std::round(at * t._11 + t._31) - t._31) / t._11;
                    const float top = (std::round((y + (kRuler - h) / 2) * t._22 + t._32) - t._32) / t._22;
                    const float bottom = top + std::round(h * t._22) / t._22;
                    sink->BeginFigure({left, top}, D2D1_FIGURE_BEGIN_FILLED);
                    const D2D1_POINT_2F corners[]{{left + width, top}, {left + width, bottom}, {left, bottom}};
                    sink->AddLines(corners, 3);
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                }
                start = end;
            }
            if (!sink) continue;
            HRESULT hr = sink->Close();
            if (FAILED(hr)) throw DrawFailed(hr);
            Color(lit ? p_->mark : p_->look.track);
            dc_->FillGeometry(path.Get(), brush_.Get());
        }
    }

    // How far a running step's segment is filled after `t`.
    static float Filling(Ms t) {
        double d = double(std::max<Ms>(t, 0));
        return float(d / (d + kHalfFillMs));
    }

    static bool Over(const Card& c) { return c.phase == Phase::Done || c.phase == Phase::Stopped; }

    // Whether a step's row shows it running: under way in a turn that runs, or a sub's while subs work on past the
    // card's turn.
    static bool Running(const Card& c, const Step& s) { return !s.endedAt && (!Over(c) || (s.sub && SubsAtWork(c) > 0)); }

    // The card the rows' change began from, while it lasts (none for another turn's, with more steps).
    static const Card* RowsWas(const Card& c, const Motion& m) {
        return m.rows < 1 && m.rowsWas && m.rowsWas->steps.size() <= c.steps.size() ? m.rowsWas : nullptr;
    }

    // The last steps: icon, words, time. Rows that came in grow from nothing as they rise in, the oldest shown
    // shrinks away above them, and a row that finished turns from its running words to its done ones.
    float Rows(const Card& c, float y, float w, Ms now, const Motion& m) {
        const Palette& p = *p_;
        const float rowH = p.size.rowH;
        int n = int(c.steps.size());
        if (n == 0) {
            if (dc_)
                Text(!Over(c) ? Tr(ko_, L"첫 단계를 준비하는 중", L"Preparing first step")
                              : Tr(ko_, L"도구를 쓰지 않은 답", L"Replied without using tools"),
                     p.size.rowX, y + (rowH - kRowLine) / 2, w - p.size.side - p.size.rowX, kRowLine, kRowSize,
                     DWRITE_FONT_WEIGHT_NORMAL, p.look.faint);
            return y + rowH;
        }
        const Card* was = RowsWas(c, m);
        float k = Ease(m.rows);
        int had = was ? int(was->steps.size()) : n;
        int from = std::max(0, n - kRows), wasFrom = std::max(0, had - kRows);
        for (int i = std::min(from, wasFrom); i < n; i++) {
            const Step& s = c.steps[i];
            bool running = Running(c, s);
            bool leaving = i < from, coming = i >= had;
            float h = leaving ? rowH * (1 - k) : coming ? rowH * k : rowH;
            if (dc_ && h > 0.05f) {
                if (h < rowH) dc_->PushAxisAlignedClip({0, y, w, y + h}, D2D1_ANTIALIAS_MODE_ALIASED);
                const Step* before = was && i < had ? &was->steps[i] : nullptr;
                bool ran = before && Running(*was, *before);
                if (leaving) {
                    Faded(1 - k, h - rowH, 0, [&] { Row(s, running, y, w, now); });
                } else if (coming) {
                    Faded(k, kRowRise * (1 - k), 0, [&] { Row(s, running, y, w, now); });
                } else if (ran && !running) {
                    Faded(1 - k, 0, 0, [&] { Row(*before, true, y, w, now); });
                    Faded(k, 0, 0, [&] { Row(s, false, y, w, now); });
                } else {
                    Row(s, running, y, w, now);
                }
                if (h < rowH) dc_->PopAxisAlignedClip();
            }
            y += h;
        }
        return y;
    }

    // One step's row at `y`: its icon, its words (running or done), its time. A sub's step is set in, its words led by
    // the sub's tag ("[S1]", faint).
    static constexpr float kSubIndent = 11, kRowSize = 12.5f, kRowLine = 18;
    void Row(const Step& s, bool running, float y, float w, Ms now) {
        const bloom::Look& k = p_->look;
        const Measures& z = p_->size;
        std::wstring time = Duration(ko_, (s.endedAt ? *s.endedAt : now) - s.startedAt, running);
        if (!s.endedAt && !running) time.clear();
        float tw = TextW(time, z.small, DWRITE_FONT_WEIGHT_NORMAL, true);
        float in = s.sub ? kSubIndent : 0;
        const float top = y + (z.rowH - kRowLine) / 2;
        uint32_t ic = s.failed ? k.danger.mark : running ? k.text : k.faint;
        Glyph(IconGlyph(s.icon), z.rowIcon - kIcon / 2 + in, y + (z.rowH - kIcon) / 2, kIcon, kIcon, ic, 14);
        float tx = z.rowX + in, tr = w - z.side - tw - 10;
        if (s.sub && s.subNo > 0) {
            std::wstring tag = L"[S" + Num(s.subNo) + L"]";
            float gw = TextW(tag, kRowSize, DWRITE_FONT_WEIGHT_NORMAL, true);
            Text(tag, tx, top, gw + 1, kRowLine, kRowSize, DWRITE_FONT_WEIGHT_NORMAL, k.faint, true);
            tx += gw + 5;
        }
        Text(running ? s.running : s.done, tx, top, tr - tx, kRowLine, kRowSize, DWRITE_FONT_WEIGHT_NORMAL,
             running    ? k.text
             : s.failed ? k.danger.word
                        : k.faint);
        Text(time, w - z.side - tw, top, tw + 1, kRowLine, z.small, DWRITE_FONT_WEIGHT_NORMAL, k.faint, true);
    }

    // ---- the buttons ----

    static constexpr wchar_t kReplyGlyph = L'\xE8BD', kSendGlyph = L'\xE724', kStopGlyph = L'\xEE95';  // Message, Send
    static constexpr wchar_t kWindowGlyph = L'\xE8A7', kTerminalGlyph = L'\xE756';  // OpenInNewWindow, CommandPrompt
    static constexpr float kButtonGlyph = 14, kGlyphGap = 8;
    std::wstring ReplyWord() const { return Tr(ko_, L"보내기", L"Send"); }

    // Stop and Reply on the left, Open on the right. A request ends with its primary action instead. Typing, the
    // row is the box to type in alone. Returns the row's bottom.
    float Buttons(Laid& L, float y, Phase phase, const Card& c, const Ask* ask) {
        const Palette& p = *p_;
        const Measures& z = p.size;
        bool ko = ko_;
        float x = z.buttonX;
        bool request = phase == Phase::Approve && ask && !ask->inRow;
        if (!request && c.composing) {
            Field(L, y, phase, c, ask);
            return y + z.buttonH;
        }
        const bool note = !request && !c.note.empty();
        if (request) {
            const bool permission = ask->questions.empty();
            const auto primary = permission ? Tr(ko, L"허용", L"Allow") : Tr(ko, L"보내기", L"Send");
            const auto deny = Tr(ko, L"거절", L"Deny");
            const float end = L.w - z.buttonX;
            const float mainX = end - TextW(primary, z.button, DWRITE_FONT_WEIGHT_SEMI_BOLD) - 2 * z.buttonPad;
            x = permission ? mainX - z.between - TextW(deny, z.button, DWRITE_FONT_WEIGHT_NORMAL) - 2 * z.buttonPad
                           : mainX;
            // Keep the decision together on a second line if it will not fit beside the terminal link.
            if (OpenButton(L, z.buttonX, y, true) + z.between > x) y += z.buttonH + z.between;
            if (permission) Button(L, x, y, deny, 0, Act::Deny, false, true);
            Button(L, x, y, primary, 0, permission ? Act::Allow : Act::Send, true, permission || ask->Answered());
            return y + z.buttonH;
        }
        if (!note) {
            // Where the design has Pause: Claude Code has no pause, Stop is its Esc.
            if (phase == Phase::Work && c.stoppable)
                Button(L, x, y, Tr(ko, L"정지", L"Stop"), kStopGlyph, Act::Stop, false, !c.stopping);
            if (c.canSay) Button(L, x, y, ReplyWord(), kReplyGlyph, Act::Reply, false, true);
        }
        float open = c.openable ? OpenButton(L, x, y, false) : L.w - z.side;
        // What came of a send, where its button was.
        if (note)
            Text(c.note, z.side, y, open - 8 - z.side, z.buttonH, 13, DWRITE_FONT_WEIGHT_NORMAL,
                 c.noteBad ? p.bad : p.look.dim);
        return y + z.buttonH;
    }

    // Open at the end of the row (under the other buttons when too narrow), or In terminal at the start.
    // Returns the edge facing the other buttons.
    float OpenButton(Laid& L, float x, float& y, bool request) {
        const Palette& p = *p_;
        const Measures& z = p.size;
        std::wstring word = request ? Tr(ko_, L"터미널에서", L"In terminal") : Tr(ko_, L"열기", L"Open");
        const float ww = TextW(word, z.button, DWRITE_FONT_WEIGHT_NORMAL);
        const float width = 2 * z.buttonPad + ww + kButtonGlyph + kGlyphGap;
        const float left = request ? z.buttonX : L.w - z.buttonX - width;
        if (x > z.buttonX && left < x) y += z.buttonH + z.between;
        D2D1_RECT_F o{left, y, left + width, y + z.buttonH};
        const float radius = bloom::Corner(p.look, z.buttonH);
        L.hits.push_back({o, Act::Open, -1, -1, radius});
        if (dc_)
            Shrunk(o, [&] {
                bool hot = ptr_.hover == Act::Open;
                uint32_t ink = hot ? p.look.text : p.look.dim;
                if (hot) Fill(o, radius, p.look.plane1);
                Text(word, o.left + z.buttonPad, y, ww + 1, z.buttonH, z.button, DWRITE_FONT_WEIGHT_NORMAL, ink);
                Glyph(kWindowGlyph, o.right - z.buttonPad - kButtonGlyph, y, kButtonGlyph, z.buttonH, ink,
                      kButtonGlyph);
            });
        return request ? o.right : o.left;
    }

    // A button at `x` on the line at `y`, its glyph before its words (0: none), or on the next line when that one has
    // no room left for it. `x` goes on to where the one after it starts.
    void
    Button(Laid& L, float& x, float& y, const std::wstring& label, wchar_t glyph, Act act, bool main, bool enabled) {
        const Palette& p = *p_;
        const Measures& z = p.size;
        const DWRITE_FONT_WEIGHT weight = main ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
        const float ww = TextW(label, z.button, weight), pad = z.buttonPad;
        const float in = glyph ? kButtonGlyph + kGlyphGap : 0, w = 2 * pad + in + ww;
        if (x > z.buttonX && x + w > L.w - z.buttonX) {
            x = z.buttonX;
            y += z.buttonH + z.between;
        }
        D2D1_RECT_F r{x, y, x + w, y + z.buttonH};
        x = r.right + z.between;
        if (act == skip_) return;
        const float radius = bloom::Corner(p.look, z.buttonH);
        if (enabled) L.hits.push_back({r, act, -1, -1, radius});
        if (dc_)
            Shrunk(r, [&] {
                bool hot = enabled && ptr_.hover == act;
                if (main && !enabled)
                    Fill(r, radius, p.look.plane1);
                else if (main)
                    Plane(r, radius, p.tones.main, hot ? &p.tones.mainOver : nullptr);
                else
                    Plane(r, radius, p.look.piece, hot ? &p.look.pieceOver : nullptr);
                uint32_t ink = !enabled ? p.look.quiet : main ? p.tones.mainInk : p.look.text;
                if (glyph)
                    Glyph(glyph, r.left + pad, r.top + (z.buttonH - kButtonGlyph) / 2, kButtonGlyph, kButtonGlyph, ink,
                          kButtonGlyph);
                Text(label, r.left + pad + in, r.top, ww + 1, z.buttonH, z.button, weight, ink);
            });
    }

    // The row to type in's box at `y`, and its send button at the end of a box `r`.
    D2D1_RECT_F FieldBox(float w, float y) const { return {p_->size.edge, y, w - p_->size.edge, y + p_->size.buttonH}; }
    D2D1_RECT_F SendBox(D2D1_RECT_F r) const {
        const float side = p_->look.size.iconButton, pad = (r.bottom - r.top - side) / 2;
        return {r.right - pad - side, r.top + pad, r.right - pad, r.bottom - pad};
    }
    // Whether the send button is lit: words typed, or a choice picked for every question of the T3 question over it.
    static bool Lit(const Card& c, const Ask* ask) { return c.typed || (ask && ask->inRow && ask->Answered()); }

    // The box to type in: one colour through and through, as the edit box over it is.
    void FieldPlane(D2D1_RECT_F r) {
        bloom::Surface s = p_->look.field;
        s.fill = bloom::Flat(p_->field);
        Plane(r, bloom::Corner(p_->look, r.bottom - r.top), s);
    }
    // ... with the keys in it: a line all round it, in the accent.
    void FieldFocus(D2D1_RECT_F r) { Outline(r, bloom::Corner(p_->look, r.bottom - r.top), p_->mark, 1.5f); }

    // The send button in `send`.
    void SendButton(D2D1_RECT_F send, bool lit) {
        const Palette& p = *p_;
        const float go = send.right - send.left, radius = bloom::Corner(p.look, go);
        if (lit)
            Plane(send, radius, p.tones.main, ptr_.hover == Act::Say ? &p.tones.mainOver : nullptr);
        else
            Fill(send, radius, p.look.track);
        Glyph(kSendGlyph, send.left, send.top, go, go, lit ? p.tones.mainInk : p.look.faint, kButtonGlyph);
    }

    // The row to type in: a box the width of the row, the window's edit box over its words (the words drawn here
    // while that box is elsewhere), a send button at its end, lit once there are words, or a choice picked for
    // every question of the T3 question above it (`ask`: words typed answer it as Other).
    void Field(Laid& L, float y, Phase phase, const Card& c, const Ask* ask) {
        const Palette& p = *p_;
        const Measures& z = p.size;
        bool ko = ko_;
        bool choices = ask && ask->inRow;
        bool lit = Lit(c, ask);
        D2D1_RECT_F r = FieldBox(L.w, y);
        D2D1_RECT_F send = SendBox(r);
        L.field = {r.left + 14, y + 3, send.left - 6, r.bottom - 3};
        L.hits.push_back({{r.left, r.top, send.left - 1, r.bottom}, Act::Field});
        if (lit) L.hits.push_back({send, Act::Say, -1, -1, bloom::Corner(p.look, send.bottom - send.top)});
        if (!dc_) return;
        FieldPlane(r);
        if (c.focused) FieldFocus(r);
        SendButton(send, lit);
        if (c.focused) return;  // the edit box shows the words
        std::wstring words = c.draft;
        std::replace(words.begin(), words.end(), L'\n', L' ');
        if (words.empty())
            words = choices                ? Tr(ko, L"기타, 직접 답하기…", L"Other, type an answer…")
                    : !c.subAsk.empty()    ? Tr(ko, L"하위에 직접 답하기…", L"Reply to subtask…")
                    : phase == Phase::Ask  ? Tr(ko, L"직접 답하기…", L"Type an answer…")
                    : phase == Phase::Work ? Tr(ko, L"지금 턴에 끼워 넣기…", L"Steer current turn…")
                                           : Tr(ko, L"이어서 보내기…", L"Send follow-up…");
        Text(words, L.field.left, y, L.field.right - L.field.left, z.buttonH, z.button, DWRITE_FONT_WEIGHT_NORMAL,
             c.draft.empty() ? p.look.faint : p.look.text);
    }

    // ---- what is asked ----

    // A request comes from Bloom as one text, each of its fields as "name: value" on a line of its own. A command may
    // have such lines in it too, so nothing tells what else was passed with it (its description, a time limit) from
    // the command: it is all shown alike, and only the name the text begins with is left out.
    static constexpr std::wstring_view kCommandField = L"command: ";
    static bool IsCommand(const Ask& a) {
        return KindOf(std::string(a.tool.begin(), a.tool.end())) == Icon::Shell && a.body.starts_with(kCommandField);
    }

    // How a request is set: a command of a few lines in one way, a longer one or another tool's fields in the other.
    struct RequestPlan {
        std::wstring text;
        RequestType kind;
        float x, w;  // the words' left edge on the card, their width
        bool glyph;  // the terminal's before it
        int lines;
    };
    RequestPlan PlanOf(const Ask& a) {
        const Measures& z = p_->size;
        const bool command = IsCommand(a);
        RequestPlan plan{command ? a.body.substr(kCommandField.size()) : a.body, z.request, 0, 0, false, 0};
        auto set = [&](bool glyph) {
            plan.glyph = glyph;
            plan.x = glyph ? CommandX(z) : z.side + z.request.x;
            plan.w = z.w - z.side - z.request.x - plan.x;
            plan.lines = std::max(1, Lines(plan.text, plan.w, plan.kind.type));
        };
        if (command) set(true);
        if (!command || plan.lines > kShortLines) {
            plan.kind.type.line = z.longLine;
            set(false);
        }
        return plan;
    }

    // Allow for a second row of monospaced text per line at full width. A screen too narrow for the card has
    // only the compact budget. Whole also checks the actual height against the monitor before any action is offered.
    int RequestRows() const { return p_->size.w < p_->look.size.window ? kRequestLines : 2 * kRequestLines; }

    // A permission request: what the tool would do, whole (wrapped; Fits sends a longer one to Bloom's card). Returns
    // its bottom.
    float Request(const Ask& a, float y, float w) {
        const Palette& p = *p_;
        const Measures& z = p.size;
        RequestPlan plan = PlanOf(a);
        int lines = std::min(plan.lines, RequestRows());
        float h = 2 * plan.kind.pad + lines * plan.kind.type.line;
        if (dc_) {
            const D2D1_RECT_F ground{z.side, y, w - z.side, y + h};
            Fill(ground, p.look.corner.note, p.look.well);
            Outline(ground, p.look.corner.note, p.look.line);
            float ty = y + plan.kind.pad;
            if (plan.glyph)
                Glyph(kTerminalGlyph, z.side + plan.kind.x, ty, kButtonGlyph, plan.kind.type.line, p.look.faint,
                      kButtonGlyph);
            Wrapped(plan.text, plan.x, ty, plan.w, plan.kind.type, lines, p.look.text);
        }
        return y + h;
    }

    // The small line over a question: its header, and that any number may be picked.
    std::wstring QuestionTop(const Question& q) const {
        std::wstring top = q.header;
        if (q.multi) top += (top.empty() ? L"" : L", ") + Tr(ko_, L"여러 개 선택", L"Select multiple");
        return top;
    }
    static constexpr float kTopSize = 12.5f, kTopLine = 18;
    static constexpr float kChoiceGap = 6;

    // Several questions are shown one at a time: on the shown one's top line, at its right, ‹ 2 / 4 ›. The arrows are
    // round buttons standing out past the text's edge by kPagerOut; the count between them.
    static constexpr float kPagerOut = 6, kPagerGap = 8;
    std::wstring PageWords(const Ask& a, int page) const {
        return Num(page + 1) + L" / " + Num(static_cast<long long>(a.questions.size()));
    }
    float PageCountW(const Ask& a, int page) {
        return std::max(34.0f, TextW(PageWords(a, page), kTopSize, DWRITE_FONT_WEIGHT_NORMAL, true) + 10);
    }
    // Its width from the text's right edge leftward.
    float PagerW(const Ask& a, int page) { return 2 * p_->look.size.iconButton + PageCountW(a, page) - kPagerOut; }

    // The pager at the top line starting at `y` when paging, its right edge at `right`.
    void Pager(const Ask& a, float right, float y, Laid& L) {
        const bloom::Look& k = p_->look;
        int n = int(a.questions.size()), page = a.page;
        const float kPageBtn = k.size.iconButton;
        float cw = PageCountW(a, page), top = y + (kTopLine - kPageBtn) / 2;
        D2D1_RECT_F next{right + kPagerOut - kPageBtn, top, right + kPagerOut, top + kPageBtn};
        D2D1_RECT_F prev{next.left - cw - kPageBtn, top, next.left - cw, top + kPageBtn};
        auto arrow = [&](D2D1_RECT_F r, int to, wchar_t glyph) {
            bool can = to >= 0 && to < n;
            if (can) L.hits.push_back({r, Act::Page, to, -1, bloom::Corner(k, kPageBtn)});
            if (!dc_) return;
            bool hot = can && ptr_.hover == Act::Page && ptr_.q == to;
            if (hot) Fill(r, bloom::Corner(k, kPageBtn), k.plane1);
            Glyph(glyph, r.left, r.top, kPageBtn, kPageBtn,
                  !can  ? bloom::Faded(k.faint, 0.4)
                  : hot ? k.text
                        : k.dim,
                  10);
        };
        arrow(prev, page - 1, L'\xE76B');  // ChevronLeft
        arrow(next, page + 1, L'\xE76C');  // ChevronRight
        if (dc_) {
            std::wstring words = PageWords(a, page);
            float ww = TextW(words, kTopSize, DWRITE_FONT_WEIGHT_NORMAL, true);
            Text(words, prev.right + (cw - ww) / 2, y, ww + 1, kTopLine, kTopSize, DWRITE_FONT_WEIGHT_NORMAL, k.faint,
                 true);
        }
    }

    // A question and its choices. A choice is one plane with its words under the question's, and all of it answers the
    // press; a picked one has a stronger plane and a stronger line all round it.
    float Questions(const Ask& a, float y, Laid& L) {
        const Palette& p = *p_;
        const Measures& z = p.size;
        const bloom::Look& k = p.look;
        float w = L.w, tw = w - 2 * z.side;
        const AskLines cap = a.Lines();
        bool paged = a.questions.size() > 1;
        size_t from = paged ? size_t(std::clamp(a.page, 0, int(a.questions.size()) - 1)) : 0;
        size_t to = paged ? from + 1 : a.questions.size();
        for (size_t qi = from; qi < to; qi++) {
            const Question& q = a.questions[qi];
            if (qi > from) y += 6;
            std::wstring top = QuestionTop(q);
            if (paged || !top.empty()) {
                float room = tw - (paged ? PagerW(a, a.page) + kPagerGap : 0);
                if (dc_ && !top.empty())
                    Text(top, z.side, y, room, kTopLine, kTopSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, k.faint);
                if (paged) Pager(a, w - z.side, y, L);
                y += kTopLine + 6;
            }
            float th = TextH(q.text, tw, z.question, cap.question);
            if (dc_) Wrapped(q.text, z.side, y, tw, z.question, cap.question, k.text);
            y += th + 6;
            const std::vector<int>* picked = qi < a.picks.size() ? &a.picks[qi] : nullptr;
            for (size_t ci = 0; ci < q.choices.size(); ci++) {
                const Choice& ch = q.choices[ci];
                bool on = picked && std::find(picked->begin(), picked->end(), int(ci)) != picked->end();
                bool about = cap.about > 0 && !ch.description.empty() && ch.description != ch.label;
                float labelH = TextH(ch.label, tw, z.choice, cap.label);
                float aboutH = about ? TextH(ch.description, tw, z.note, cap.about) : 0;
                const float height = std::max(k.size.row, 2 * z.choicePad + labelH + aboutH);
                D2D1_RECT_F r{z.edge, y, w - z.edge, y + height};
                const float radius = RowRadius(p, height);
                L.hits.push_back({r, Act::Pick, int(qi), int(ci), radius});
                if (dc_) {
                    bool hot = ptr_.hover == Act::Pick && ptr_.q == int(qi) && ptr_.choice == int(ci);
                    Fill(r, radius,
                         on    ? (hot ? k.tileOnHover : k.tileOn)
                         : hot ? bloom::Joined(k.plane1, k.tile)
                               : k.tile);
                    Outline(r, radius, on ? p.picked : k.line);
                    const float ty = y + (height - labelH - aboutH) / 2;
                    Wrapped(ch.label, z.side, ty, tw, z.choice, cap.label, k.text);
                    if (about)
                        Wrapped(ch.description, z.side, ty + labelH, tw, z.note, cap.about,
                                on    ? k.text
                                : hot ? k.dim
                                      : k.faint);
                }
                y = r.bottom + kChoiceGap;
            }
        }
        return y - kChoiceGap;
    }

    // Whatever `draw` draws, shrunk by shrink_ about the middle of `r` (a button going, SayMorph).
    template <class F>
    void Shrunk(D2D1_RECT_F r, F&& draw) {
        if (shrink_ >= 1) {
            draw();
            return;
        }
        D2D1_MATRIX_3X2_F was;
        dc_->GetTransform(&was);
        D2D1_POINT_2F mid{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        dc_->SetTransform(D2D1::Matrix3x2F::Scale(shrink_, shrink_, mid) * was);
        draw();
        dc_->SetTransform(was);
    }

    // 보내기 pressed: the button's shape grows left and right into the row to type in, its word fading
    // where it is, its glyph going along to the row's end, where it turns into the send button; the other
    // buttons go with a slight shrink and blur. m.sayBack: the row folded unsent, the same played back (the box
    // shrinking into the button, the others coming back). No words in the box while it moves: the window's edit box
    // comes once the box has arrived and goes before it folds. The row has the height it ends at throughout; the
    // places are those of the end it is nearer, where and as clear as they are drawn. Returns its bottom; none (nothing
    // drawn) when the card is not between those two rows.
    std::optional<float> SayMorph(Laid& L, float y, const Card& c, const Ask* ask, const Motion& m) {
        const Card& row = m.sayBack ? c : *m.sayWas;  // the buttons' row
        const Card& box = m.sayBack ? *m.sayWas : c;  // the row to type in
        if (row.composing || !box.composing) return std::nullopt;
        Phase rowPhase = ask ? Phase::Approve : row.phase, boxPhase = ask ? Phase::Approve : box.phase;
        // Both ends laid out (no picture), and where 보내기 is among the buttons.
        Laid rowL, boxL;
        rowL.w = boxL.w = L.w;
        ID2D1DeviceContext* dc = dc_;
        dc_ = nullptr;
        const float rowEnd = Buttons(rowL, y, rowPhase, row, ask);
        Field(boxL, y, boxPhase, box, ask);
        dc_ = dc;
        auto reply = std::find_if(rowL.hits.begin(), rowL.hits.end(), [](const Hit& h) { return h.act == Act::Reply; });
        if (reply == rowL.hits.end()) return std::nullopt;
        float k = std::clamp(m.say, 0.0f, 1.0f);
        float g = m.sayBack ? 1 - Bezier(kSayEase, k) : Bezier(kSayEase, k);  // 0 the button, 1 the box
        const Laid& nearer = g >= 0.5f ? boxL : rowL;
        L.field = nearer.field;
        const float bottom = m.sayBack ? rowEnd : y + p_->size.buttonH;

        const Palette& p = *p_;
        const Measures& z = p.size;
        auto lerp = [g](float a, float b) { return a + (b - a) * g; };
        auto part = [](float x, float from, float to) { return std::clamp((x - from) / (to - from), 0.0f, 1.0f); };
        // The shape: the button's rect to the box's, and the send button at its end.
        D2D1_RECT_F from = reply->r, to = FieldBox(L.w, y);
        const float top = lerp(from.top, to.top);
        D2D1_RECT_F r{lerp(from.left, to.left), top, lerp(from.right, to.right), top + z.buttonH};
        D2D1_RECT_F send = SendBox(r);
        // The fades (SayFades), from where they were when the change was turned back halfway.
        SayFade fades = SayFades(m.sayBack, k, m.sayTurn, m.sayTurnWas);
        const float others = fades.others, word = fades.word;
        const float button = std::min(1.0f, 2 * (1 - g)), field = std::min(1.0f, 2 * g), lands = part(g, 0.8f, 1);
        for (Hit hit : nearer.hits) {
            switch (hit.act) {
                case Act::Reply:
                    hit.r = r, hit.seen = std::min(button, word);
                    break;
                case Act::Field:
                    hit.r = {r.left, r.top, send.left - 1, r.bottom}, hit.seen = field;
                    break;
                case Act::Say:
                    hit.r = send, hit.seen = lands;
                    break;
                default:
                    hit.seen = others;
            }
            L.hits.push_back(hit);
        }
        if (!dc_) return bottom;

        if (others > 0.002f) {
            Laid gone;  // their clicks are rowL's
            gone.w = L.w;
            skip_ = Act::Reply;
            shrink_ = kSayShrink + (1 - kSayShrink) * others;
            Faded(others, 0, kSayBlur * (1 - others), [&] { Buttons(gone, y, rowPhase, row, ask); });
            skip_ = Act::None;
            shrink_ = 1;
        }
        // The box comes in over the button, which goes once it is under it.
        if (g < 1)
            Faded(button, 0, 0, [&] {
                Plane(r, bloom::Corner(p.look, z.buttonH), p.look.piece,
                      ptr_.hover == Act::Reply ? &p.look.pieceOver : nullptr);
            });
        if (g > 0) Faded(field, 0, 0, [&] { FieldPlane(r); });
        if (g > 0 && box.focused) Faded(g, 0, 0, [&] { FieldFocus(r); });
        const float glyphX = from.left + z.buttonPad, wordX = glyphX + kButtonGlyph + kGlyphGap;
        if (word > 0.002f)
            Faded(word, 0, 0, [&] {
                Text(ReplyWord(), wordX, top, from.right - wordX, z.buttonH, z.button, DWRITE_FONT_WEIGHT_NORMAL,
                     p.look.text);
            });
        // The send button grows in at the box's end as the glyph lands in it.
        if (lands > 0.002f) {
            D2D1_MATRIX_3X2_F was;
            dc_->GetTransform(&was);
            float s = 0.8f + 0.2f * lands;
            if (s < 1)
                dc_->SetTransform(D2D1::Matrix3x2F::Scale(s, s, {(send.left + send.right) / 2, (send.top + send.bottom) / 2}) * was);
            Faded(lands, 0, 0, [&] { SendButton(send, Lit(box, ask)); });
            dc_->SetTransform(was);
        }
        // The glyph slides from the button to the send button's middle, fading as it lands.
        float glyph = 1 - part(g, 0.5f, 1);
        if (glyph > 0.002f) {
            D2D1_RECT_F end = SendBox(to);
            D2D1_POINT_2F at{lerp(glyphX + kButtonGlyph / 2, (end.left + end.right) / 2), top + z.buttonH / 2};
            D2D1_RECT_F g14 = About(at, kButtonGlyph / 2);
            Faded(glyph, 0, 0, [&] {
                Glyph(kReplyGlyph, g14.left, g14.top, kButtonGlyph, kButtonGlyph, p.look.text, kButtonGlyph);
            });
        }
        return bottom;
    }
};

}  // namespace rc
