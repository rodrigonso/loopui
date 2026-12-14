#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/sheet.h"
#include "loopui/ui/components/composites/overlays/overlay_internal.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/button.h"

namespace UI::Sheet
{
    LOOPUI_DEFINE_OVERLAY_STATE(Overlay::PanelState, "UI::Sheet::State")

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        constexpr const SChar* sides[] = { S("right"), S("left"), S("bottom"), S("top") };
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("side"), Json::MakeString(arena, sides[(u8)data.Side]));
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        return value;
    }

    namespace
    {
        constexpr u16 c_defaultWidthDesign = 400;
        constexpr u16 c_defaultHeightDesign = 320;

        u16 AppBarBottom()
        {
            u32 count = 0;
            const Rect32* areas = Internal::GetDragAreas(&count);
            i32 bottom = 0;
            for (u32 i = 0; i < count; i++)
            {
                if (areas[i].Top <= 0 && areas[i].Bottom > bottom) bottom = areas[i].Bottom;
            }
            return (u16)clamp(bottom, 0, (i32)UINT16_MAX);
        }

        ElementOptions ResolvePanelOptions(const Options& options, ComponentSize size, Size32 window)
        {
            const u16 top = options._Side == Sheet::Side::Bottom ? 0 : AppBarBottom();
            const u16 sideHeight = (u16)((i32)window.Height > top ? (i32)window.Height - top : 0);
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Dialog).Column().Padding(Padding(0)).Gap(0).Size(size);
            const u16 w = defaults.Layout.Border ? defaults.Layout.Border->Left : 0;
            const u16 r = defaults.Style.BorderRadius ? defaults.Style.BorderRadius->TopLeft : 0;
            switch (options._Side)
            {
            case Sheet::Side::Left:
                defaults.Border(Border(0, w, 0, 0)).BorderRadius(BorderRadius(0, r, r, 0));
                defaults.Width(SizePixels(Sp(c_defaultWidthDesign))).MaxWidth(SizePercent(90)).Height(SizePixels(sideHeight));
                defaults.Inset(Inset(top, InsetAuto, InsetAuto, 0));
                break;
            case Sheet::Side::Bottom:
                defaults.Border(Border(w, 0, 0, 0)).BorderRadius(BorderRadius(r, r, 0, 0));
                defaults.Height(SizePixels(Sp(c_defaultHeightDesign))).MaxHeight(SizePercent(90)).Width(SizeFill());
                defaults.Inset(Inset(InsetAuto, InsetAuto, 0, 0));
                break;
            case Sheet::Side::Top:
                defaults.Border(Border(0, 0, w, 0)).BorderRadius(BorderRadius(0, 0, r, r));
                defaults.Height(SizePixels(Sp(c_defaultHeightDesign))).MaxHeight(SizePercent(90)).Width(SizeFill());
                defaults.Inset(Inset(top, InsetAuto, InsetAuto, 0));
                break;
            default:
                defaults.Border(Border(0, 0, 0, w)).BorderRadius(BorderRadius(r, 0, 0, r));
                defaults.Width(SizePixels(Sp(c_defaultWidthDesign))).MaxWidth(SizePercent(90)).Height(SizePixels(sideHeight));
                defaults.Inset(Inset(top, 0, InsetAuto, InsetAuto));
                break;
            }

            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Behavior.HideScrollbar = {};
            resolved.Layout.Inset = defaults.Layout.Inset;
            Overlay::Internal::ApplyPanelShell(&resolved);
            resolved.Behavior.SuppressHoverOverlay = true;
            resolved.Behavior.SuppressPressedOverlay = true;
            return resolved;
        }

        i32 SlideExtent(const State* state, Sheet::Side side, Size32 window)
        {
            const bool vertical = side == Sheet::Side::Bottom || side == Sheet::Side::Top;
            i32 extent = vertical ? (i32)window.Height : (i32)window.Width;
            if (const Element* last = GetElement(state->PanelID))
            {
                const Rect32 rect = last->Geometry.BorderRect;
                const i32 measured = vertical ? rect.Bottom - rect.Top : rect.Right - rect.Left;
                if (measured > 0) extent = measured;
            }
            return extent;
        }

        constexpr u16 c_sheetPadding[(u32)ComponentSize::Count] = { Theme::Spacing::XL, 20, Theme::Spacing::XXL };
        constexpr u16 c_sheetGap[(u32)ComponentSize::Count] = { Theme::Spacing::M, Theme::Spacing::L, Theme::Spacing::XL };

        void BuildHeader(State* state, const Overlay::Internal::PanelFrame* frame)
        {
            const bool hasTitle = !SString_IsEmpty(frame->Title);
            if (!hasTitle && !frame->Dismissable) return;

            const u16 padH = Sp(c_sheetPadding[(u32)frame->Size]);
            const u16 padV = Sp(Theme::Spacing::L);
            BeginContainer(S("__header"), ElementOptions{}
                                              .Width(SizeFill())
                                              .Height(SizeFit())
                                              .Row()
                                              .AlignItems(AlignItems::Center)
                                              .JustifyContent(JustifyContent::End)
                                              .Gap(Sp(Theme::Spacing::M))
                                              .FlexShrink(0)
                                              .Padding(Padding(padV, padH))
                                              .Border(Border(0, 0, c_controlBorderWidth, 0))
                                              .BorderColor(Chrome::DividerColor()));
            if (hasTitle)
            {
                Text(S("__title"), frame->Title,
                    TextOptions{}
                        .Width(SizeFill())
                        .FontSize(Em(Theme::Type::Title))
                        .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                        .TextWrap(TextWrap::Wrap));
            }
            if (frame->Dismissable && Button::BuildIcon(S("__close"), Icons::Id::Close, Button::Options{}.Ghost()).Activated())
            {
                Overlay::Close(state);
            }
            EndContainer();
        }
    }

    bool AcceptsContent(const State* state) { return Overlay::Internal::AcceptsContent(state); }

    void Begin(const SChar* id, State* state, const Options& options)
    {
        f32 presence = 0.0f;
        Overlay::Internal::PanelFrame* frame = Overlay::Internal::BeginScrimPanel(id, state, options._Title, options._Size, options._Scrim, options._Dismissable,
            options._LightDismiss, &presence);
        if (!frame) return;
        frame->Side = (u8)options._Side;

        const Size32 window = GetWindowSize();
        const i32 extent = SlideExtent(state, options._Side, window);

        const ComponentSize size = frame->Size;
        Element& panel = BeginContainer<Result>(id, ResolvePanelOptions(options, size, window));
        const f32 slide = (1.0f - presence) * (f32)extent;
        switch (options._Side)
        {
        case Sheet::Side::Left: panel.VisualTransform.TranslateX = -slide; break;
        case Sheet::Side::Bottom: panel.VisualTransform.TranslateY = slide; break;
        case Sheet::Side::Top: panel.VisualTransform.TranslateY = -slide; break;
        default: panel.VisualTransform.TranslateX = slide; break;
        }
        Overlay::Internal::AttachPanel(state, frame, &panel);
        BuildHeader(state, frame);

        const u16 pad = Sp(c_sheetPadding[(u32)size]);
        const u16 gap = Sp(c_sheetGap[(u32)size]);
        ElementOptions body = ElementOptions{}
                                  .Width(SizeFill())
                                  .Height(SizeFill())
                                  .Column()
                                  .Overflow(options.Layout.Overflow.Or(Overflow::Auto))
                                  .Padding(Padding(pad));
        body.Behavior.HideScrollbar = options.Behavior.HideScrollbar;
        ElementOptions content = Overlay::Internal::BodyContent(options, gap);
        content.MinHeight(SizePercent(100));
        Overlay::Internal::BeginBody(frame, body, content);
    }

    Element& BeginFooter(State* state, const ElementOptions& options)
    {
        Overlay::Internal::PanelFrame* frame = Overlay::Internal::GetPanelFrame(state);
        S_FAIL_IF(!frame || !frame->AcceptsContent(), S("Panel: BeginFooter outside an active panel"));
        const ComponentSize size = frame->Size;
        const u16 padH = Sp(c_sheetPadding[(u32)size]);
        const ElementOptions defaults = ElementOptions{}
                                            .Width(SizeFill())
                                            .Height(SizeFit())
                                            .Row()
                                            .JustifyContent(JustifyContent::End)
                                            .AlignItems(AlignItems::Center)
                                            .Gap(ComponentGap(size))
                                            .FlexShrink(0)
                                            .Padding(Padding(Sp(Theme::Spacing::L), padH))
                                            .Border(Border(c_controlBorderWidth, 0, 0, 0))
                                            .BorderColor(Chrome::DividerColor());
        return Overlay::Internal::BeginFooter(frame, MergeElementOptions(options, defaults));
    }

    void EndFooter(State* state) { Overlay::Internal::EndFooter(Overlay::Internal::GetPanelFrame(state)); }

    Result End(State* state)
    {
        ElementResult base = {};
        const Overlay::Internal::PanelFrame* frame = Overlay::Internal::GetPanelFrame(state);
        if (!Overlay::Internal::EndScrimPanel(state, &base))
        {
            Result closed = {};
            closed.Closed = frame && frame->Closed;
            return closed;
        }

        base.Box->DataAs<Result>() = { state->IsOpen != 0, frame ? (Sheet::Side)frame->Side : Sheet::Side::Right, frame ? frame->Title : SString{} };
        return MakeResult<Result>(base);
    }
}