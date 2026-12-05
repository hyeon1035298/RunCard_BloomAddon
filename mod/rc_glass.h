// SPDX-License-Identifier: GPL-3.0-only
//
// Run card: the glass's luminosity layer, as Windows' acrylic has one. The host backdrop (what is behind the window,
// blurred) gets a grey's luminosity mixed in while keeping its own hue and saturation, so a bright window behind a
// dark card comes out dark (and a dark one behind a light card light) and the card's text keeps reading on it, while
// the colours behind still show. Made of Direct2D effects that composition runs itself: Blend (luminosity) of a Flood
// over the backdrop, the Flood's alpha being how much of the luminosity goes in. The effect descriptions are written
// here instead of taken from Win2D: composition only asks each one its effect's CLSID, its properties by Direct2D's
// index, and its sources.
//
// 이슬 (rc_dew.h) has a frost of its own (FrostFor) and its glass in a window under the cards' (Chrome): the shadows,
// the glass and the dark outer line lie past a card's own picture.

#pragma once

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "rc_dew.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/base.h>

namespace rc::glass {

// windows.graphics.effects.interop.h (the Windows SDK's; llvm-mingw has none). The mapping argument is the SDK's
// GRAPHICS_EFFECT_PROPERTY_MAPPING, an int-sized enum.
#undef INTERFACE
#define INTERFACE IGraphicsEffectD2D1Interop
DECLARE_INTERFACE_IID_(IGraphicsEffectD2D1Interop, IUnknown, "2FC57384-A068-44D7-A331-30982FCF7177") {
    STDMETHOD(GetEffectId)(GUID * id) PURE;
    STDMETHOD(GetNamedPropertyMapping)(LPCWSTR name, UINT * index, int* mapping) PURE;
    STDMETHOD(GetPropertyCount)(UINT * count) PURE;
    STDMETHOD(GetProperty)(UINT index, void** value) PURE;  // ABI IPropertyValue
    STDMETHOD(GetSource)(UINT index, void** source) PURE;   // ABI IGraphicsEffectSource
    STDMETHOD(GetSourceCount)(UINT * count) PURE;
};
#undef INTERFACE

}  // namespace rc::glass

template <>
inline constexpr winrt::guid winrt::impl::guid_v<rc::glass::IGraphicsEffectD2D1Interop>{
    0x2FC57384, 0xA068, 0x44D7, {0xA3, 0x31, 0x30, 0x98, 0x2F, 0xCF, 0x71, 0x77}};

namespace rc::glass {

namespace wf = winrt::Windows::Foundation;
namespace wge = winrt::Windows::Graphics::Effects;
namespace wuc = winrt::Windows::UI::Composition;

// d2d1effects.h's CLSIDs, written out so nothing has to define them.
constexpr GUID kBlend{0x81c5b77b, 0x13f8, 0x4cdd, {0xad, 0x20, 0xc8, 0x90, 0x54, 0x7a, 0xc6, 0x5d}};
constexpr GUID kFlood{0x61c23c20, 0xae69, 0x4d8e, {0x94, 0xcf, 0x50, 0x07, 0x8d, 0xf6, 0x38, 0xf2}};
constexpr GUID kColorMatrix{0x921f03d6, 0x641c, 0x47df, {0x85, 0x2d, 0xb4, 0xbb, 0x61, 0x53, 0xae, 0x11}};
// The foreground's luminosity with the background's hue and saturation. Direct2D calls that 23
// (D2D1_BLEND_MODE_LUMINOSITY), but composition has 22 and 23 the other way round (WinUI's acrylic passes Color for
// it too): 22 is what does it here, measured (a white backdrop comes out as the Flood's grey).
constexpr uint32_t kLuminosity = 22;

// One effect: its CLSID, its properties in Direct2D's order (D2D1_BLEND_PROP_MODE, D2D1_FLOOD_PROP_COLOR, ...) and
// its inputs (Blend: 0 the background, 1 the foreground).
struct Effect : winrt::implements<Effect, wge::IGraphicsEffect, wge::IGraphicsEffectSource, IGraphicsEffectD2D1Interop> {
    Effect(const GUID& id, std::vector<wf::IPropertyValue> props, std::vector<wge::IGraphicsEffectSource> sources)
        : id_(id), props_(std::move(props)), sources_(std::move(sources)) {}

    winrt::hstring Name() const { return name_; }
    void Name(const winrt::hstring& name) { name_ = name; }

    STDMETHODIMP GetEffectId(GUID* id) noexcept override {
        if (!id) return E_POINTER;
        *id = id_;
        return S_OK;
    }
    // No property is named (nothing here is animated).
    STDMETHODIMP GetNamedPropertyMapping(LPCWSTR, UINT*, int*) noexcept override { return E_INVALIDARG; }
    STDMETHODIMP GetPropertyCount(UINT* count) noexcept override {
        if (!count) return E_POINTER;
        *count = UINT(props_.size());
        return S_OK;
    }
    STDMETHODIMP GetProperty(UINT index, void** value) noexcept override {
        if (!value) return E_POINTER;
        if (index >= props_.size()) return E_INVALIDARG;
        wf::IPropertyValue copy = props_[index];
        *value = winrt::detach_abi(copy);
        return S_OK;
    }
    STDMETHODIMP GetSource(UINT index, void** source) noexcept override {
        if (!source) return E_POINTER;
        if (index >= sources_.size()) return E_INVALIDARG;
        wge::IGraphicsEffectSource copy = sources_[index];
        *source = winrt::detach_abi(copy);
        return S_OK;
    }
    STDMETHODIMP GetSourceCount(UINT* count) noexcept override {
        if (!count) return E_POINTER;
        *count = UINT(sources_.size());
        return S_OK;
    }

private:
    GUID id_;
    winrt::hstring name_;
    std::vector<wf::IPropertyValue> props_;
    std::vector<wge::IGraphicsEffectSource> sources_;
};

// The luminosity layer for each theme: a grey near the card's own ground, whose luminosity replaces the backdrop's
// by Amount (the Flood's alpha).
constexpr uint32_t kDarkGrey = 0x2C2C2C, kLightGrey = 0xFCFCFC;

// How much of the grey's luminosity goes in, by Bloom's 유리 투명도 (`see`, 0-100): 0.70 up to 35, then more as the
// card's own fill thins, 0.90 at 75 (the setting's top). With the fill at 65% (35), a white window behind a dark card
// comes out #353537 and a black one behind a light card #DCDCDC; at every setting the faintest text keeps 4.5:1.
inline float Amount(int see) {
    return 0.70f + 0.20f * std::clamp((see - 35) / 40.0f, 0.0f, 1.0f);
}

// What a glass brush is made with: the grey whose luminosity goes in, how much of it, and how far the backdrop is
// saturated first (1: as it is).
struct Frost {
    uint32_t grey = 0;
    float amount = 0;
    float saturation = 1;
    bool operator==(const Frost&) const = default;
};

// 이슬's frost, as Bloom's own Dew windows have it (the card's body is the frost's tint over this, rc_dew.h): Bloom's
// dark grey, less of the grey than the default style's so the colour behind comes through (0.45 at 유리 투명도 30,
// 0.30 at 75, at most 0.55: a higher setting lets more through), and the backdrop saturated first, so what comes
// through stays colour instead of greying.
constexpr uint32_t kDewDarkGrey = 0x1E1E20;
constexpr float kDewSaturation = 1.6f;
inline float DewAmount(int see) {
    return std::clamp(0.45f - (see - 30) * (0.15f / 45.0f), 0.30f, 0.55f);
}

// The frost for the theme and Bloom's 유리 투명도, in the default style or (`dew`) in 이슬.
inline Frost FrostFor(bool light, int see, bool dew) {
    if (dew) return {light ? kLightGrey : kDewDarkGrey, DewAmount(see), kDewSaturation};
    return {light ? kLightGrey : kDarkGrey, Amount(see), 1};
}

// Direct2D's 5 × 4 colour matrix (a row per input R, G, B, A and the offset) that saturates by `s` round each pixel's
// luminance (Rec. 709 weights), alpha kept.
inline std::vector<float> Saturate(float s) {
    float r = 0.2126f * (1 - s), g = 0.7152f * (1 - s), b = 0.0722f * (1 - s);
    return {r + s, r, r, 0, g, g + s, g, 0, b, b, b + s, 0, 0, 0, 0, 1, 0, 0, 0, 0};
}

// The glass brush: `backdrop` (set as the source parameter "Backdrop") with the luminosity layer of `frost`.
// Throws when composition can't make the effect.
inline wuc::CompositionEffectBrush Make(const wuc::Compositor& comp, const wuc::CompositionBrush& backdrop,
                                        const Frost& frost) {
    uint32_t grey = frost.grey;
    auto channel = [&](int shift) { return float((grey >> shift) & 0xFF) / 255.0f; };
    float color[4] = {channel(16), channel(8), channel(0), frost.amount};  // straight alpha
    auto flood = winrt::make<Effect>(kFlood,
                                     std::vector<wf::IPropertyValue>{
                                         wf::PropertyValue::CreateSingleArray(color).as<wf::IPropertyValue>()},
                                     std::vector<wge::IGraphicsEffectSource>{});
    wge::IGraphicsEffectSource behind = wuc::CompositionEffectSourceParameter(L"Backdrop");
    if (frost.saturation != 1) {
        // Every property in Direct2D's order (the matrix, the alpha mode, clamped output): composition takes no fewer.
        std::vector<float> matrix = Saturate(frost.saturation);
        behind = winrt::make<Effect>(
                     kColorMatrix,
                     std::vector<wf::IPropertyValue>{
                         wf::PropertyValue::CreateSingleArray(matrix).as<wf::IPropertyValue>(),
                         wf::PropertyValue::CreateUInt32(1 /* D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED */).as<wf::IPropertyValue>(),
                         wf::PropertyValue::CreateBoolean(true).as<wf::IPropertyValue>()},
                     std::vector<wge::IGraphicsEffectSource>{behind})
                     .as<wge::IGraphicsEffectSource>();
    }
    auto blend = winrt::make<Effect>(
        kBlend, std::vector<wf::IPropertyValue>{wf::PropertyValue::CreateUInt32(kLuminosity).as<wf::IPropertyValue>()},
        std::vector<wge::IGraphicsEffectSource>{behind, flood.as<wge::IGraphicsEffectSource>()});
    auto factory = comp.CreateEffectFactory(blend);
    auto status = factory.LoadStatus();
    if (status != wuc::CompositionEffectFactoryLoadStatus::Success &&
        status != wuc::CompositionEffectFactoryLoadStatus::Pending) {
        HRESULT why = factory.ExtendedError();
        winrt::throw_hresult(FAILED(why) ? why : E_FAIL);
    }
    auto brush = factory.CreateBrush();
    brush.SetSourceParameter(L"Backdrop", backdrop);
    return brush;
}

// ---- 이슬's glass under the cards -------------------------------------------------------------------------------

// What lies past a card's own picture in 이슬: under every card its soft shadows, over those the glass behind each
// card, over that each card's dark outer line. Three layers, so no card's shadow falls on another's glass. They are
// the root of a window of their own under the cards' (the cards' window is cut to the cards; this one reaches past
// them and lets every click through).
//
// A card's part (Piece) follows the card's own visual and clip by expressions (where it is, how far it has faded in,
// its size and corner as they are animated), so nothing here is laid out or animated a second time. A shadow is cast
// by a sprite that draws nothing itself, cut to the card's rounded shape by a mask: a picture of that shape kept off
// the screen (a caster that is drawn shows out of place in screen captures).
class Chrome {
public:
    class Piece;

    explicit Chrome(const wuc::Compositor& comp) : comp_(comp) {
        root_ = comp_.CreateContainerVisual();
        root_.RelativeSizeAdjustment({1, 1});
        for (wuc::ContainerVisual* layer : {&shadows_, &glasses_, &lines_}) {
            *layer = comp_.CreateContainerVisual();
            layer->RelativeSizeAdjustment({1, 1});
            root_.Children().InsertAtTop(*layer);
        }
        edge_ = comp_.CreateColorBrush();
    }

    wuc::Visual Root() const { return root_; }

    // The part for the card whose visual is `card` and whose clip is `clip` (pixels), at `scale` pixels a DIP.
    std::unique_ptr<Piece> Add(const wuc::Visual& card, const wuc::CompositionRoundedRectangleGeometry& clip, float scale);

    // The theme's colours and the glass every card wears (none: the cards' bodies are solid).
    void Paint(const dew::Look& look, const wuc::CompositionBrush& glass);

private:
    wuc::Compositor comp_;
    wuc::ContainerVisual root_{nullptr}, shadows_{nullptr}, glasses_{nullptr}, lines_{nullptr};
    wuc::CompositionColorBrush edge_{nullptr};  // every card's outer line
    wuc::CompositionBrush glass_{nullptr};
    const dew::Look* look_ = &dew::kDark;
    std::vector<Piece*> pieces_;
};

class Chrome::Piece {
public:
    Piece(Chrome& chrome, const wuc::Visual& card, const wuc::CompositionRoundedRectangleGeometry& clip, float scale)
        : chrome_(chrome), card_(card), clip_(clip), scale_(scale) {
        const wuc::Compositor& comp = chrome.comp_;
        float line = std::max(1.0f, std::round(scale));
        // The shape the shadows are cut to: the card's, filled, pictured off the screen.
        auto shapes = comp.CreateShapeVisual();
        Bind(shapes, L"Size", L"clip.Size");
        auto filled = comp.CreateSpriteShape(Shape(0));
        filled.FillBrush(comp.CreateColorBrush({255, 0, 0, 0}));  // only its alpha counts
        shapes.Shapes().Append(filled);
        auto pictured = comp.CreateVisualSurface();
        pictured.SourceVisual(shapes);
        Bind(pictured, L"SourceSize", L"clip.Size");
        auto mask = comp.CreateSurfaceBrush(pictured);
        for (int i = 0; i < 2; i++) {
            shadows_[i] = comp.CreateDropShadow();
            shadows_[i].Mask(mask);
            casters_[i] = comp.CreateSpriteVisual();
            casters_[i].Shadow(shadows_[i]);
            Follow(casters_[i], 0);
        }
        glass_ = comp.CreateSpriteVisual();
        glass_.Clip(comp.CreateGeometricClip(Shape(0)));
        Follow(glass_, 0);
        // The outer line lies just outside the card: its visual is a little larger than the card.
        float pad = 2 * line;
        lines_ = comp.CreateShapeVisual();
        Follow(lines_, pad);
        auto outline = Shape(line);
        outline.Offset({pad - line / 2, pad - line / 2});
        auto stroked = comp.CreateSpriteShape(outline);
        stroked.StrokeBrush(chrome.edge_);
        stroked.StrokeThickness(line);
        lines_.Shapes().Append(stroked);
        // All of it made (any of the calls above may throw): into the layers.
        for (auto& caster : casters_) chrome.shadows_.Children().InsertAtTop(caster);
        chrome.glasses_.Children().InsertAtTop(glass_);
        chrome.lines_.Children().InsertAtTop(lines_);
        chrome.pieces_.push_back(this);
        Paint();
    }

    ~Piece() {
        std::erase(chrome_.pieces_, this);
        for (auto& caster : casters_) chrome_.shadows_.Children().Remove(caster);
        chrome_.glasses_.Children().Remove(glass_);
        chrome_.lines_.Children().Remove(lines_);
    }

    Piece(const Piece&) = delete;
    Piece& operator=(const Piece&) = delete;

    void Paint() {
        const dew::Look& look = *chrome_.look_;
        for (int i = 0; i < 2; i++) {
            const dew::Shadow& s = look.shadows[i];
            // The strength goes in the colour's alpha.
            shadows_[i].Color({uint8_t(s.color >> 24), uint8_t(s.color >> 16), uint8_t(s.color >> 8), uint8_t(s.color)});
            shadows_[i].BlurRadius(s.blur * dew::kBlurPerCss * scale_);
            shadows_[i].Offset({0, s.offsetY * scale_, 0});
        }
        glass_.Brush(chrome_.glass_);
        glass_.IsVisible(chrome_.glass_ != nullptr);
    }

private:
    // `target`'s property following `expression` of the card's visual (`card`), its clip (`clip`) and `k`.
    template <class T>
    void Bind(const T& target, winrt::param::hstring const& property, winrt::param::hstring const& expression, float k = 0) {
        auto e = chrome_.comp_.CreateExpressionAnimation(expression);
        e.SetReferenceParameter(L"card", card_);
        e.SetReferenceParameter(L"clip", clip_);
        e.SetScalarParameter(L"k", k);
        target.StartAnimation(property, e);
    }

    // A rounded rectangle following the card's clip, `grow` larger across (its corner larger by half of that).
    wuc::CompositionRoundedRectangleGeometry Shape(float grow) {
        auto g = chrome_.comp_.CreateRoundedRectangleGeometry();
        Bind(g, L"Size", L"clip.Size + Vector2(k, k)", grow);
        Bind(g, L"CornerRadius", L"clip.CornerRadius + Vector2(k, k)", grow / 2);
        return g;
    }

    // A visual where the card is and as far faded in, reaching `pad` past the card's clip on every side.
    void Follow(const wuc::Visual& v, float pad) {
        Bind(v, L"Offset", L"card.Offset - Vector3(k, k, 0)", pad);
        Bind(v, L"Size", L"clip.Size + Vector2(k, k)", 2 * pad);
        Bind(v, L"Opacity", L"card.Opacity");
    }

    Chrome& chrome_;
    wuc::Visual card_;
    wuc::CompositionRoundedRectangleGeometry clip_;
    float scale_;
    wuc::SpriteVisual casters_[2]{nullptr, nullptr};
    wuc::DropShadow shadows_[2]{nullptr, nullptr};
    wuc::SpriteVisual glass_{nullptr};
    wuc::ShapeVisual lines_{nullptr};
};

inline std::unique_ptr<Chrome::Piece> Chrome::Add(const wuc::Visual& card,
                                                  const wuc::CompositionRoundedRectangleGeometry& clip, float scale) {
    return std::make_unique<Piece>(*this, card, clip, scale);
}

inline void Chrome::Paint(const dew::Look& look, const wuc::CompositionBrush& glass) {
    look_ = &look;
    glass_ = glass;
    edge_.Color({uint8_t(look.edge >> 24), uint8_t(look.edge >> 16), uint8_t(look.edge >> 8), uint8_t(look.edge)});
    for (Piece* p : pieces_) p->Paint();
}

}  // namespace rc::glass
