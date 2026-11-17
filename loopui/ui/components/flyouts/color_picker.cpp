#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/color_picker.h"
#include "loopui/ui/components/flyouts/picker_field.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

namespace UI
{
    namespace
    {
        f32 Clamp01(f32 value) { return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value); }

        u8 ToByte(f32 unit) { return (u8)(Clamp01(unit) * 255.0f + 0.5f); }

        i32 HexDigit(SChar c)
        {
            if (c >= u'0' && c <= u'9') return c - u'0';
            if (c >= u'a' && c <= u'f') return c - u'a' + 10;
            if (c >= u'A' && c <= u'F') return c - u'A' + 10;
            return -1;
        }
    } // namespace

    Hsv RgbToHsv(Color color)
    {
        const f32 r = color.R / 255.0f;
        const f32 g = color.G / 255.0f;
        const f32 b = color.B / 255.0f;
        const f32 high = r > g ? (r > b ? r : b) : (g > b ? g : b);
        const f32 low = r < g ? (r < b ? r : b) : (g < b ? g : b);
        const f32 delta = high - low;

        Hsv hsv = {};
        hsv.V = high;
        hsv.S = high > 0.0f ? delta / high : 0.0f;
        if (delta > 0.0f)
        {
            if (high == r) hsv.H = 60.0f * ((g - b) / delta);
            else if (high == g) hsv.H = 60.0f * ((b - r) / delta + 2.0f);
            else hsv.H = 60.0f * ((r - g) / delta + 4.0f);
            if (hsv.H < 0.0f) hsv.H += 360.0f;
        }
        return hsv;
    }

    Color HsvToRgb(Hsv hsv, u8 alpha)
    {
        f32 hue = hsv.H - 360.0f * floorf(hsv.H / 360.0f);
        if (hue >= 360.0f) hue = 0.0f;
        const f32 saturation = Clamp01(hsv.S);
        const f32 value = Clamp01(hsv.V);

        const f32 chroma = value * saturation;
        const f32 sector = hue / 60.0f;
        const f32 x = chroma * (1.0f - fabsf(fmodf(sector, 2.0f) - 1.0f));
        f32 r = 0.0f, g = 0.0f, b = 0.0f;
        switch ((i32)sector)
        {
        case 0: r = chroma, g = x; break;
        case 1: r = x, g = chroma; break;
        case 2: g = chroma, b = x; break;
        case 3: g = x, b = chroma; break;
        case 4: r = x, b = chroma; break;
        default: r = chroma, b = x; break;
        }
        const f32 m = value - chroma;
        return Color(ToByte(r + m), ToByte(g + m), ToByte(b + m), alpha);
    }

    u32 FormatColorHex(Color color, bool withAlpha, SChar* buffer, u32 capacity)
    {
        if (!buffer || capacity == 0) return 0;
        if (withAlpha) return SStr_Format(buffer, capacity, S("#%02X%02X%02X%02X"), (u32)color.R, (u32)color.G, (u32)color.B, (u32)color.A);
        return SStr_Format(buffer, capacity, S("#%02X%02X%02X"), (u32)color.R, (u32)color.G, (u32)color.B);
    }

    bool ParseColorHex(const SChar* text, u32 length, Color* outColor)
    {
        if (!text) return false;
        u32 start = 0;
        u32 end = length;
        while (start < end && SChar_IsSpaceAscii(text[start])) start++;
        while (end > start && SChar_IsSpaceAscii(text[end - 1])) end--;
        if (start < end && text[start] == u'#') start++;

        const u32 count = end - start;
        if (count != 3 && count != 4 && count != 6 && count != 8) return false;

        u8 channels[4] = { 0, 0, 0, 255 };
        const bool shortForm = count <= 4;
        const u32 channelCount = shortForm ? count : count / 2;
        for (u32 channel = 0; channel < channelCount; channel++)
        {
            if (shortForm)
            {
                const i32 digit = HexDigit(text[start + channel]);
                if (digit < 0) return false;
                channels[channel] = (u8)(digit * 17);
            }
            else
            {
                const i32 high = HexDigit(text[start + 2 * channel]);
                const i32 low = HexDigit(text[start + 2 * channel + 1]);
                if (high < 0 || low < 0) return false;
                channels[channel] = (u8)(high * 16 + low);
            }
        }
        if (outColor) *outColor = Color(channels[0], channels[1], channels[2], channels[3]);
        return true;
    }
}

namespace UI::ColorPicker
{
    struct State
    {
        FlyoutCore::State* Core = nullptr;
        TextInput::State* Hex = nullptr;
        // Kept apart from the value: a grey or black has no hue of its own, and dragging through
        // one must not lose the hue the user had.
        Hsv Picked = {};
        Color Last = {};
        u8 HasLast : 1 = false;
        u8 FocusRequested : 1 = false;
    };

    namespace
    {
        f64 Rounded(f32 value, f32 scale) { return (f64)floorf(value * scale + 0.5f) / (f64)scale; }

        // A grey or black keeps the hue it was reached from.
        Hsv PickedFrom(Color color, const Hsv& previous)
        {
            const Hsv hsv = RgbToHsv(color);
            return { hsv.S > 0.0f && hsv.V > 0.0f ? hsv.H : previous.H, hsv.S, hsv.V };
        }
    } // namespace

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("value"), CaptureColor(arena, data.Value));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        return value;
    }

    Json::Value AreaResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("hue"), Json::MakeNumber(Rounded(data.Value.H, 10.0f)));
        Json::ObjectSet(arena, &value, S("saturation"), Json::MakeNumber(Rounded(data.Value.S, 1000.0f)));
        Json::ObjectSet(arena, &value, S("brightness"), Json::MakeNumber(Rounded(data.Value.V, 1000.0f)));
        return value;
    }

    Json::Value SliderResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(Rounded(data.Value, data.Hue ? 10.0f : 1000.0f)));
        Json::ObjectSet(arena, &value, S("max"), Json::MakeNumber((f64)data.Max));
        Json::ObjectSet(arena, &value, S("hue"), Json::MakeBool(data.Hue));
        return value;
    }

    Json::Value SwatchResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("value"), CaptureColor(arena, data.Value));
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        return value;
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Core = FlyoutCore::MakeState(arena);
        state->Hex = TextInput::MakeState(arena, 16);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        FlyoutCore::ReleaseState(state->Core);
        TextInput::ReleaseState(state->Hex);
    }

    bool IsOpen(const State* state) { return state && FlyoutCore::IsOpen(state->Core); }

    void Open(State* state)
    {
        if (!state || IsOpen(state)) return;
        FlyoutCore::Open(state->Core);
        state->FocusRequested = true;
    }

    void Close(State* state)
    {
        if (!state) return;
        FlyoutCore::Close(state->Core);
    }

    namespace
    {
        // Wide enough for "#RRGGBB" or "#RRGGBBAA" beside the swatch.
        constexpr f32 c_defaultWidthEm = 8.5f;
        constexpr f32 c_defaultAlphaWidthEm = 10.0f;
        // The editor is this many control heights wide, so it scales with the component size.
        constexpr u32 c_editorWidthControls = 7;

        bool TextEquals(SString text, const SChar* other, u32 length)
        {
            const u32 textLength = SString_IsEmpty(text) ? 0 : SString_Length(text);
            if (textLength != length) return false;
            const SChar* chars = SString_Cstr(text);
            for (u32 i = 0; i < length; i++)
            {
                if (chars[i] != other[i]) return false;
            }
            return true;
        }

        Color Opaque(Color color) { return Color(color.R, color.G, color.B, 255); }

        // over drawn on the opaque under, by over's alpha.
        Color Blend(Color under, Color over)
        {
            const f32 t = over.A / 255.0f;
            return Color((u8)(under.R + (over.R - under.R) * t + 0.5f), (u8)(under.G + (over.G - under.G) * t + 0.5f),
                (u8)(under.B + (over.B - under.B) * t + 0.5f), 255);
        }

        // The squares that show through a translucent colour.
        void FillChecker(Rect32 rect, u16 radius)
        {
            Renderer::PushClipRect(rect, radius, radius, radius, radius);
            Renderer::FillRect(rect, Theme::GetColor(Theme::ColorToken::Surface));
            const Color square = Theme::GetColor(Theme::ColorToken::BorderStrong);
            const i32 cell = (i32)max((u16)2, Sp(Theme::Spacing::S));
            u32 row = 0;
            for (i32 y = rect.Top; y < rect.Bottom; y += cell, row++)
            {
                u32 column = 0;
                for (i32 x = rect.Left; x < rect.Right; x += cell, column++)
                {
                    if (((row + column) & 1) == 0) continue;
                    const Rect32 tile = { x, y, x + cell < rect.Right ? x + cell : rect.Right, y + cell < rect.Bottom ? y + cell : rect.Bottom };
                    Renderer::FillRect(tile, square);
                }
            }
            Renderer::PopClipRect();
        }

        void DrawSwatch(Rect32 rect, Color color, u16 radius, bool selected)
        {
            if (color.A < 255) FillChecker(rect, radius);
            Renderer::FillRect(rect, color, radius, radius, radius, radius);
            Renderer::DrawRect(rect, Chrome::EdgeColor(Chrome::Edge::Quiet), 1, radius, radius, radius, radius);
            if (selected)
            {
                const i32 inset = (i32)Sp(Theme::Spacing::XXS);
                const Rect32 ring = { rect.Left + inset, rect.Top + inset, rect.Right - inset, rect.Bottom - inset };
                const u16 ringRadius = radius > inset ? (u16)(radius - inset) : (u16)0;
                const Color under = color.A < 255 ? Blend(Theme::GetColor(Theme::ColorToken::Surface), color) : color;
                Renderer::DrawRect(ring, Chrome::ContentOn(under), 2, ringRadius, ringRadius, ringRadius, ringRadius);
            }
        }

        void DrawHandle(f32 x, f32 y, f32 radius, Color fill)
        {
            Renderer::FillEllipse(x, y, radius, radius, fill);
            Renderer::DrawEllipse(x, y, radius, radius, Chrome::ContentOn(fill), 2.0f);
            Renderer::DrawEllipse(x, y, radius + 1.0f, radius + 1.0f, Chrome::EdgeColor(Chrome::Edge::Control), 1.0f);
        }

        f32 AreaHandleRadius() { return (f32)Sp(Theme::Spacing::S); }

        f32 StripHandleRadius(const Rect32& strip) { return (f32)(strip.Bottom - strip.Top) * 0.5f + (f32)Sp(Theme::Spacing::XXS); }

        void RenderSwatch(Element* element)
        {
            const SwatchResult::Data& data = element->DataAs<SwatchResult>();
            DrawSwatch(element->Geometry.BorderRect, data.Value, element->Style.CornerRadius.TopLeft, data.Selected);
        }

        void RenderArea(Element* element)
        {
            const Rect32 rect = element->Geometry.BorderRect;
            const u16 radius = element->Style.CornerRadius.TopLeft;
            const Hsv hsv = element->DataAs<AreaResult>().Value;
            // White to the pure hue across, then clear to black down: the saturation blend scaled
            // by value, which is what HSV means.
            Renderer::FillGradient(rect, { Color(255, 255, 255), HsvToRgb({ hsv.H, 1.0f, 1.0f }), 0.0f }, radius, radius, radius, radius);
            Renderer::FillGradient(rect, { Color(0, 0, 0, 0), Color(0, 0, 0, 255), 90.0f }, radius, radius, radius, radius);
            Renderer::DrawRect(rect, Chrome::EdgeColor(Chrome::Edge::Quiet), 1, radius, radius, radius, radius);

            const f32 x = (f32)rect.Left + Clamp01(hsv.S) * (f32)(rect.Right - rect.Left);
            const f32 y = (f32)rect.Top + (1.0f - Clamp01(hsv.V)) * (f32)(rect.Bottom - rect.Top);
            DrawHandle(x, y, AreaHandleRadius(), HsvToRgb(hsv));
        }

        void RenderSlider(Element* element)
        {
            const Rect32 rect = element->Geometry.BorderRect;
            const u16 radius = element->Style.CornerRadius.TopLeft;
            const SliderResult::Data& data = element->DataAs<SliderResult>();
            const i32 width = rect.Right - rect.Left;
            Color handle = {};
            if (data.Hue)
            {
                // Red, yellow, green, cyan, blue, magenta and back to red.
                for (i32 segment = 0; segment < 6; segment++)
                {
                    const Rect32 part = { rect.Left + width * segment / 6, rect.Top, rect.Left + width * (segment + 1) / 6, rect.Bottom };
                    const Renderer::GradientStyle gradient = { HsvToRgb({ 60.0f * (f32)segment, 1.0f, 1.0f }),
                        HsvToRgb({ 60.0f * (f32)(segment + 1), 1.0f, 1.0f }), 0.0f };
                    const u16 left = segment == 0 ? radius : (u16)0;
                    const u16 right = segment == 5 ? radius : (u16)0;
                    Renderer::FillGradient(part, gradient, left, right, right, left);
                }
                handle = HsvToRgb({ data.Value, 1.0f, 1.0f });
            }
            else
            {
                FillChecker(rect, radius);
                const Color base = Opaque(data.Base);
                Renderer::FillGradient(rect, { Color(base.R, base.G, base.B, 0), base, 0.0f }, radius, radius, radius, radius);
                handle = Blend(Theme::GetColor(Theme::ColorToken::Surface), Color(base.R, base.G, base.B, ToByte(data.Value)));
            }
            Renderer::DrawRect(rect, Chrome::EdgeColor(Chrome::Edge::Quiet), 1, radius, radius, radius, radius);

            const f32 t = data.Max > 0.0f ? Clamp01(data.Value / data.Max) : 0.0f;
            DrawHandle((f32)rect.Left + t * (f32)width, (f32)(rect.Top + rect.Bottom) * 0.5f, StripHandleRadius(rect), handle);
        }

        // How far one arrow press moves: a hundredth of the range, or a tenth with Ctrl or on
        // the page keys.
        f32 KeyStep(const Input::NavigateInfo& nav)
        {
            return nav.DeltaUnit == Input::Unit::Word || nav.DeltaUnit == Input::Unit::Page ? 0.1f : 0.01f;
        }

        // Arrow keys for a focused square or strip: right and up raise, left and down lower. For
        // the square x is saturation and y is value; a strip has no y. Enter sets done. Returns
        // whether anything moved.
        bool HandleKeys(Element& element, f32* x, f32 xMax, f32* y, bool* done)
        {
            if (!element.State.IsKeyboardActive() || GetKeyboardFocus().TargetID != element.ID) return false;
            bool moved = false;
            for (Event* event = nullptr; NextEvent(&event);)
            {
                if (event->Kind != EventKind::Action || event->ActionScope != Input::ActionScope::ActiveElement) continue;
                if (event->Semantics.Kind == Input::Semantic::Accept)
                {
                    *done = true;
                    ConsumeEvent(event);
                    continue;
                }
                if (event->Semantics.Kind != Input::Semantic::Navigate) continue;
                const Input::NavigateInfo nav = NavigateFromEvent(*event);
                ConsumeEvent(event);
                if (!nav.Valid) continue;

                const f32 fromX = *x;
                const f32 fromY = y ? *y : 0.0f;
                if (nav.DeltaUnit == Input::Unit::Line || nav.DeltaUnit == Input::Unit::Document)
                {
                    // Home and End: the ends of the strip, or of the square's saturation.
                    if (nav.DeltaX != 0) *x = nav.DeltaX < 0 ? 0.0f : xMax;
                    else if (y && nav.DeltaY != 0) *y = nav.DeltaY < 0 ? 1.0f : 0.0f;
                }
                else if (nav.DeltaUnit == Input::Unit::Page)
                {
                    // Page Up raises, Page Down lowers.
                    const f32 step = KeyStep(nav) * (nav.DeltaY < 0 || nav.DeltaX > 0 ? 1.0f : -1.0f);
                    if (y) *y = Clamp01(*y + step);
                    else *x = *x + step * xMax;
                }
                else
                {
                    const f32 step = KeyStep(nav);
                    if (y)
                    {
                        *x = *x + (f32)nav.DeltaX * step * xMax;
                        *y = Clamp01(*y - (f32)nav.DeltaY * step);
                    }
                    else
                    {
                        *x = *x + (f32)(nav.DeltaX - nav.DeltaY) * step * xMax;
                    }
                }
                *x = *x < 0.0f ? 0.0f : (*x > xMax ? xMax : *x);
                moved |= *x != fromX || (y && *y != fromY);
            }
            return moved;
        }

        // Where the pointer sits across, and down, the element while the left button is held on it.
        bool PointerFraction(const ElementResult& result, Element& element, f32* fx, f32* fy)
        {
            if (!result.MouseDragging(MouseButton::Left)) return false;
            const Rect32 rect = element.Geometry.BorderRect;
            const i32 width = rect.Right - rect.Left;
            const i32 height = rect.Bottom - rect.Top;
            if (width <= 0 || height <= 0) return false;
            const Point32 mouse = GetMousePositionInScrollSpace(&element);
            *fx = Clamp01((f32)(mouse.X - rect.Left) / (f32)width);
            if (fy) *fy = Clamp01((f32)(mouse.Y - rect.Top) / (f32)height);
            return true;
        }

        // A square sample of a colour, which RenderSwatch paints from its SwatchResult data.
        ElementOptions SwatchOptions(u16 extent, u16 radius)
        {
            return ElementOptions{}.Width(SizePixels(extent)).Height(SizePixels(extent)).CornerRadius(CornerRadius(radius)).RenderBackground(RenderSwatch);
        }

        // The hue or opacity strip, from 0 at the left to maximum at the right. Sets edited when the
        // keys or the pointer move value, and done on Enter or Escape.
        Element& BuildStrip(const SChar* id, const ElementOptions& options, f32* value, f32 maximum, bool* edited, bool* done)
        {
            Element& strip = BeginContainer<SliderResult>(id, options);
            *edited |= HandleKeys(strip, value, maximum, nullptr, done);
            const ElementResult result = EndContainer();
            f32 fx = 0.0f;
            if (PointerFraction(result, strip, &fx, nullptr))
            {
                *value = fx * maximum;
                *edited = true;
            }
            *done |= result.Cancelled;
            return strip;
        }

        // The hex field, beside a sample of the colour. Returns the colour a submitted hex code
        // names, or picked.
        Color BuildHexRow(State* state, Color picked, bool showAlpha, ComponentSize size)
        {
            BeginContainer(S("__edit"), ElementOptions{}.Horizontal().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::S)));
            const u16 controlHeight = ControlMinHeight(size).Value;
            Element& preview = BeginContainer<SwatchResult>(S("__preview"), SwatchOptions(controlHeight, ControlCornerRadius(size)));
            EndContainer();

            SChar hexText[12];
            const u32 hexLength = FormatColorHex(picked, showAlpha, hexText, 12);
            if (!TextInput::IsFocused(state->Hex) && !TextEquals(TextInput::GetText(state->Hex), hexText, hexLength))
            {
                TextInput::SetText(state->Hex, hexText, hexLength);
            }
            const TextInput::Result hex =
                TextInput::Build(S("__hex"), state->Hex, TextInput::Options{}.Size(size).Width(SizeFill()).FlexGrow(1).MaxLength(12));
            if (hex.Submitted)
            {
                const SString text = TextInput::GetText(state->Hex);
                Color parsed = {};
                if (ParseColorHex(SString_Cstr(text), SString_IsEmpty(text) ? 0 : SString_Length(text), &parsed))
                {
                    if (!showAlpha) parsed.A = 255;
                    state->Picked = PickedFrom(parsed, state->Picked);
                    picked = parsed;
                }
                // Shows the colour as it now is: normalised, or back to the last good one.
                const u32 length = FormatColorHex(picked, showAlpha, hexText, 12);
                TextInput::SetText(state->Hex, hexText, length);
            }
            preview.DataAs<SwatchResult>() = { picked, false };
            EndContainer();
            return picked;
        }

        // Presets, as many to a row as fit in width. Returns the preset clicked, or picked.
        Color BuildPresets(State* state, Color picked, const Options& options, u16 width, ComponentSize size)
        {
            const u16 gap = Sp(Theme::Spacing::XS);
            const u16 extent = (u16)(Sp(DesignControlHeight(size)) - Sp(Theme::Spacing::M));
            const u32 perRow = max(1u, (u32)((width + gap) / (extent + gap)));
            const u16 radius = SquareCornerRadius((f32)extent);
            BeginContainer(S("__presets"), ElementOptions{}.Vertical().Width(SizeFill()).Gap(gap));
            for (u32 index = 0; index < options._PresetCount; index++)
            {
                if (index % perRow == 0) BeginContainer(KeyedID(S("__presetRow"), index / perRow), ElementOptions{}.Horizontal().Height(SizeFit()).Gap(gap));
                const Color preset = options._ShowAlpha ? options._Presets[index] : Opaque(options._Presets[index]);
                Element& swatch = BeginContainer<SwatchResult>(KeyedID(S("__preset"), index),
                    SwatchOptions(extent, radius).Clickable().Hoverable().KeyboardFocusable().SetCursor(Cursor::Hand));
                swatch.DataAs<SwatchResult>() = { preset, preset == picked };
                if (EndContainer().Activated())
                {
                    state->Picked = PickedFrom(preset, state->Picked);
                    picked = preset;
                    // The swatches before this one were built against the old colour.
                    Runtime::RequestNextFrame(Runtime::FrameReason::Input);
                }
                if (index % perRow == perRow - 1 || index + 1 == options._PresetCount) EndContainer();
            }
            EndContainer();
            return picked;
        }

        // The flyout's content: the square and strips, the hex field and the presets. Returns the
        // colour as edited, and sets done on Enter or Escape.
        Color BuildEditor(State* state, Color value, const Options& options, ComponentSize size, bool* done)
        {
            const bool showAlpha = options._ShowAlpha;
            const u16 editorWidth = (u16)(Sp(DesignControlHeight(size)) * c_editorWidthControls);
            const u16 areaHeight = (u16)(editorWidth * 2 / 3);
            const u16 stripHeight = Sp(Theme::Spacing::L);
            Color picked = value;
            Hsv hsv = state->Picked;
            f32 alpha = value.A / 255.0f;
            bool edited = false;

            BeginContainer(S("__content"), ElementOptions{}.Vertical().Width(SizePixels(editorWidth)).Gap(Sp(Theme::Spacing::M)));

            // The square and strips paint their own state: a hover wash would tint the colours.
            const ElementOptions surfaceOptions =
                ElementOptions{}.Width(SizeFill()).Clickable().KeyboardActivatable().SuppressHoverOverlay().SuppressPressedOverlay();

            // Saturation and value.
            Element& area = BeginContainer<AreaResult>(S("__area"),
                ElementOptions(surfaceOptions)
                    .Height(SizePixels(areaHeight))
                    .CornerRadius(CornerRadius(ControlCornerRadius(size)))
                    .RenderBackground(RenderArea));
            if (state->FocusRequested)
            {
                SetKeyboardFocus(area.ID, KeyboardFocusState::Active);
                state->FocusRequested = false;
            }
            edited |= HandleKeys(area, &hsv.S, 1.0f, &hsv.V, done);
            const ElementResult areaResult = EndContainer();
            f32 fx = 0.0f, fy = 0.0f;
            if (PointerFraction(areaResult, area, &fx, &fy))
            {
                hsv.S = fx;
                hsv.V = 1.0f - fy;
                edited = true;
            }
            *done |= areaResult.Cancelled;

            // Hue, then opacity.
            const u16 stripRadius = ClampCornerRadius((u16)(stripHeight / 2), (f32)editorWidth, (f32)stripHeight);
            const ElementOptions stripOptions =
                ElementOptions(surfaceOptions).Height(SizePixels(stripHeight)).CornerRadius(CornerRadius(stripRadius)).RenderBackground(RenderSlider);
            Element& hue = BuildStrip(S("__hue"), stripOptions, &hsv.H, 360.0f, &edited, done);
            Element* alphaStrip = showAlpha ? &BuildStrip(S("__alpha"), stripOptions, &alpha, 1.0f, &edited, done) : nullptr;

            if (edited)
            {
                state->Picked = hsv;
                picked = HsvToRgb(hsv, showAlpha ? ToByte(alpha) : (u8)255);
            }

            picked = BuildHexRow(state, picked, showAlpha, size);
            if (options._PresetCount > 0) picked = BuildPresets(state, picked, options, editorWidth, size);

            EndContainer();

            area.DataAs<AreaResult>() = { state->Picked };
            hue.DataAs<SliderResult>() = { state->Picked.H, 360.0f, picked, true };
            if (alphaStrip) alphaStrip->DataAs<SliderResult>() = { picked.A / 255.0f, 1.0f, picked, false };
            return picked;
        }

        Result BuildImpl(const SChar* id, State* state, Color value, const Options& options)
        {
            S_FAIL_IF(!id || !id[0]);
            S_FAIL_IF(!state);

            const ComponentSize size = EffectiveComponentSize(options._Size);
            const bool disabled = options.Behavior.Disabled.Or(false);
            const bool showAlpha = options._ShowAlpha;
            if (disabled) Close(state);
            if (!showAlpha) value.A = 255;

            if (!state->HasLast || state->Last != value)
            {
                state->Picked = PickedFrom(value, state->Picked);
                state->Last = value;
                state->HasLast = true;
            }

            // A field like the other pickers, led by a sample of the colour.
            const u16 controlHeight = ControlMinHeight(size).Value;
            const u16 swatchInset = Sp(Theme::Spacing::XS);
            const Size defaultWidth =
                options._SwatchOnly ? SizePixels(controlHeight) : SizePixels(Em(showAlpha ? c_defaultAlphaWidthEm : c_defaultWidthEm));
            ButtonOptions buttonOptions = PickerField::TriggerOptions(options, size, options._Style, defaultWidth);
            if (options._SwatchOnly)
            {
                buttonOptions.Layout.Padding = Padding(swatchInset);
                buttonOptions.Layout.JustifyContent = JustifyContent::Center;
            }

            Element& trigger = BeginButton<Result>(id, buttonOptions);
            {
                const u16 fontSize = PickerField::FontSize(buttonOptions);
                const i32 border = 2 * (i32)ControlBorder().Top;
                const u16 swatchExtent = options._SwatchOnly ? (u16)max(1, (i32)controlHeight - 2 * (i32)swatchInset - border)
                                                             : (u16)(fontSize + Sp(Theme::Spacing::XXS));
                Element& swatch = BeginContainer<SwatchResult>(S("__swatch"), SwatchOptions(swatchExtent, SquareCornerRadius((f32)swatchExtent)));
                swatch.DataAs<SwatchResult>() = { value, false };
                EndContainer();
                if (!options._SwatchOnly)
                {
                    SChar hexLabel[12];
                    FormatColorHex(value, showAlpha, hexLabel, 12);
                    PickerField::Label(SString_FromCStr(GetArena(), hexLabel), fontSize, PickerField::TextColor(buttonOptions, trigger));
                }
            }
            const ElementResult triggerResult = EndButton();

            if (triggerResult.Activated() && !disabled)
            {
                if (IsOpen(state)) Close(state);
                else Open(state);
            }

            PickerField::BeginFlyout(id, state->Core, PickerField::FlyoutParams(triggerResult, options._Anchor), size, Theme::Spacing::L);
            Color picked = value;
            bool done = false;
            if (FlyoutCore::AcceptsContent(state->Core)) picked = BuildEditor(state, value, options, size, &done);

            const bool changed = picked != value;
            if (changed) state->Last = picked;
            if (done) Close(state);
            FlyoutCore::EndBuild(state->Core);

            return PickerField::FinishResult<Result>(trigger, triggerResult, picked, changed, IsOpen(state));
        }
    } // namespace

    Result Build(const SChar* id, State* state, Color* value, const Options& options)
    {
        Result result = BuildImpl(id, state, value ? *value : Color{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    Result Build(const SChar* id, State* state, Color value, const Options& options) { return BuildImpl(id, state, value, options); }
}
