// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: what lies under the cards, their glass (what is behind the window, blurred, under the look's frost:
// bloom_frost.h) and their shadows, which reach past a card's own picture and so are drawn in a window under the cards'
// (Chrome).

#pragma once

#include <windows.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "bloom_frost.h"
#include "rc_look.h"

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/base.h>

namespace rc::glass {

namespace wuc = winrt::Windows::UI::Composition;

// ---- what lies under the cards ------------------------------------------------------------------------------------

// What lies past a card's own picture: under every card its soft shadows, over those the glass behind each card. Two
// layers, so no card's shadow falls on another's glass. They are the root of a window of their own under the cards'
// (the cards' window is cut to the cards; this one reaches past them and lets every click through).
//
// A card's part (Piece) follows the card's own visual and clip by expressions (where it is, how far it has faded in,
// its size and corner as they are animated), so nothing here is laid out or animated a second time. A shadow is cast
// by a sprite that draws nothing itself, cut to the shadow's rounded shape by a mask: a picture of that shape kept off
// the screen (a caster that is drawn shows out of place in screen captures).
class Chrome {
public:
    class Piece;

    explicit Chrome(const wuc::Compositor& comp) : comp_(comp) {
        root_ = comp_.CreateContainerVisual();
        root_.RelativeSizeAdjustment({1, 1});
        for (wuc::ContainerVisual* layer : {&shadows_, &glasses_}) {
            *layer = comp_.CreateContainerVisual();
            layer->RelativeSizeAdjustment({1, 1});
            root_.Children().InsertAtTop(*layer);
        }
    }

    wuc::Visual Root() const { return root_; }

    // The part for the card whose visual is `card` and whose clip is `clip` (pixels), at `scale` pixels a DIP.
    std::unique_ptr<Piece> Add(const wuc::Visual& card, const wuc::CompositionRoundedRectangleGeometry& clip, float scale);

    // The look's shadows and the glass every card wears (none: the cards' bodies are solid).
    void Paint(const bloom::Look& look, const wuc::CompositionBrush& glass);

private:
    wuc::Compositor comp_;
    wuc::ContainerVisual root_{nullptr}, shadows_{nullptr}, glasses_{nullptr};
    wuc::CompositionBrush glass_{nullptr};
    float haze_ = 1;  // bloom::Look::haze
    bloom::Cast casts_[2]{};
    std::vector<Piece*> pieces_;
};

class Chrome::Piece {
public:
    Piece(Chrome& chrome, const wuc::Visual& card, const wuc::CompositionRoundedRectangleGeometry& clip, float scale)
        : chrome_(chrome), card_(card), clip_(clip), scale_(scale) {
        const wuc::Compositor& comp = chrome.comp_;
        for (Thrown& t : thrown_) {
            // The shape the shadow is cut to, filled, pictured off the screen.
            t.shapes = comp.CreateShapeVisual();
            t.shape = comp.CreateRoundedRectangleGeometry();
            auto filled = comp.CreateSpriteShape(t.shape);
            filled.FillBrush(comp.CreateColorBrush({255, 0, 0, 0}));  // only its alpha counts
            t.shapes.Shapes().Append(filled);
            t.picture = comp.CreateVisualSurface();
            t.picture.SourceVisual(t.shapes);
            t.shadow = comp.CreateDropShadow();
            t.shadow.Mask(comp.CreateSurfaceBrush(t.picture));
            t.caster = comp.CreateSpriteVisual();
            t.caster.Shadow(t.shadow);
            Bind(t.caster, L"Opacity", L"card.Opacity");
        }
        auto cut = comp.CreateRoundedRectangleGeometry();
        Bind(cut, L"Size", L"clip.Size");
        Bind(cut, L"CornerRadius", L"clip.CornerRadius");
        glass_ = comp.CreateSpriteVisual();
        glass_.Clip(comp.CreateGeometricClip(cut));
        Bind(glass_, L"Offset", L"card.Offset");
        Bind(glass_, L"Size", L"clip.Size");
        Paint();
        // All of it made (any of the calls above may throw): into the layers.
        for (Thrown& t : thrown_) chrome.shadows_.Children().InsertAtTop(t.caster);
        chrome.glasses_.Children().InsertAtTop(glass_);
        chrome.pieces_.push_back(this);
    }

    ~Piece() {
        std::erase(chrome_.pieces_, this);
        for (Thrown& t : thrown_) chrome_.shadows_.Children().Remove(t.caster);
        chrome_.glasses_.Children().Remove(glass_);
    }

    Piece(const Piece&) = delete;
    Piece& operator=(const Piece&) = delete;

    void Paint() {
        for (int i = 0; i < 2; i++) {
            const bloom::Cast& c = chrome_.casts_[i];
            Thrown& t = thrown_[i];
            // The shape a shadow is of is the card's, larger or smaller all round by the look's spread.
            const float grow = c.spread * scale_;
            constexpr PCWSTR kSize = L"Max(clip.Size + Vector2(2 * k, 2 * k), Vector2(1, 1))";
            Bind(t.shapes, L"Size", kSize, grow);
            Bind(t.shape, L"Size", kSize, grow);
            Bind(t.shape, L"CornerRadius", L"Max(clip.CornerRadius + Vector2(k, k), Vector2(0, 0))", grow);
            Bind(t.picture, L"SourceSize", kSize, grow);
            Bind(t.caster, L"Size", kSize, grow);
            Bind(t.caster, L"Offset", L"card.Offset - Vector3(k, k, 0)", grow);
            // The strength goes in the colour's alpha. A shadow lies under the whole card, so through glass that is
            // clear itself it would show as a stain: it goes as the haze does.
            const uint32_t shade = bloom::Faded(c.colour, (c.colour >> 24) / 255.0 * chrome_.haze_);
            t.shadow.Color({uint8_t(shade >> 24), uint8_t(shade >> 16), uint8_t(shade >> 8), uint8_t(shade)});
            t.shadow.BlurRadius(c.blur * kBlurPerCss * scale_);
            t.shadow.Offset({0, c.down * scale_, 0});
            t.caster.IsVisible(c.colour >> 24);
        }
        glass_.Brush(chrome_.glass_);
        glass_.IsVisible(chrome_.glass_ != nullptr);
        Bind(glass_, L"Opacity", L"card.Opacity * k", chrome_.haze_);
    }

private:
    // One soft shadow: the shape it is of, the picture of that shape, and the sprite that casts it.
    struct Thrown {
        wuc::ShapeVisual shapes{nullptr};
        wuc::CompositionRoundedRectangleGeometry shape{nullptr};
        wuc::CompositionVisualSurface picture{nullptr};
        wuc::DropShadow shadow{nullptr};
        wuc::SpriteVisual caster{nullptr};
    };

    // `target`'s property following `expression` of the card's visual (`card`), its clip (`clip`) and `k`.
    template <class T>
    void Bind(const T& target, winrt::param::hstring const& property, winrt::param::hstring const& expression, float k = 0) {
        auto e = chrome_.comp_.CreateExpressionAnimation(expression);
        e.SetReferenceParameter(L"card", card_);
        e.SetReferenceParameter(L"clip", clip_);
        e.SetScalarParameter(L"k", k);
        target.StartAnimation(property, e);
    }

    Chrome& chrome_;
    wuc::Visual card_;
    wuc::CompositionRoundedRectangleGeometry clip_;
    float scale_;
    Thrown thrown_[2];
    wuc::SpriteVisual glass_{nullptr};
};

inline std::unique_ptr<Chrome::Piece> Chrome::Add(const wuc::Visual& card,
                                                  const wuc::CompositionRoundedRectangleGeometry& clip, float scale) {
    return std::make_unique<Piece>(*this, card, clip, scale);
}

inline void Chrome::Paint(const bloom::Look& look, const wuc::CompositionBrush& glass) {
    casts_[0] = look.wide;
    casts_[1] = look.foot;
    haze_ = look.haze;
    glass_ = glass;
    for (Piece* p : pieces_) p->Paint();
}

}  // namespace rc::glass
