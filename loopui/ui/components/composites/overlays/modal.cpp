#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/overlays/overlay_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::Modal
{
    LOOPUI_DEFINE_OVERLAY_STATE(Overlay::PanelState, "UI::Modal::State")

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        return value;
    }

    namespace
    {
        constexpr u16 c_defaultPanelWidthDesign = 420;
        constexpr u16 c_defaultTopOffsetDesign = 100;

        ElementOptions ResolvePanelOptions(const Options& options, ComponentSize size, Size32 window)
        {
            const u16 top = (u16)min((i32)Sp(c_defaultTopOffsetDesign), (i32)window.Height / 8);
            const u16 maxHeight = (u16)max(1, (i32)window.Height - 2 * (i32)top);
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Dialog)
                                          .Width(SizePixels(Sp(c_defaultPanelWidthDesign)))
                                          .MaxWidth(SizePercent(90))
                                          .Height(SizeFit())
                                          .MaxHeight(SizePixels(maxHeight))
                                          .Margin(Margin(MarginAuto))
                                          .Inset(Inset(top, InsetAuto, InsetAuto, InsetAuto))
                                          .Size(size);
            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Layout.Padding = Padding(0);
            Overlay::Internal::ApplyPanelShell(&resolved);
            return resolved;
        }

        ElementOptions BodyOptions(const State* state, const Overlay::Internal::PanelFrame* frame, const Options& options, bool header)
        {
            const Edges inset = frame->Inset;
            const u16 top = header ? frame->Gap : inset.Top;
            const u16 bottom = state->HadFooter ? frame->Gap : inset.Bottom;
            ElementOptions body = ElementOptions{}
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .FlexShrink(1)
                                      .Column()
                                      .Overflow(options.Layout.Overflow.Or(Overflow::Auto))
                                      .Padding(Padding(top, inset.Right, bottom, inset.Left));
            body.Behavior.HideScrollbar = options.Behavior.HideScrollbar;
            return body;
        }
    }

    bool AcceptsContent(const State* state) { return Overlay::Internal::AcceptsContent(state); }

    void Begin(const SChar* id, State* state, const Options& options)
    {
        f32 presence = 0.0f;
        Overlay::Internal::PanelFrame* frame = Overlay::Internal::BeginScrimPanel(id, state, options._Title, options._Size, options._Scrim, options._Dismissable,
            options._LightDismiss, &presence);
        if (!frame) return;

        constexpr u16 c_modalPadding[(u32)ComponentSize::Count] = { Theme::Spacing::XL, 20, Theme::Spacing::XXL };
        constexpr u16 c_modalGap[(u32)ComponentSize::Count] = { Theme::Spacing::M, Theme::Spacing::L, Theme::Spacing::XL };
        frame->Inset = options.Layout.Padding.Or(Padding(Sp(c_modalPadding[(u32)frame->Size])));
        frame->Gap = Sp(c_modalGap[(u32)frame->Size]);

        Element& panel = BeginContainer<Result>(id, ResolvePanelOptions(options, frame->Size, GetWindowSize()));
        Overlay::ApplyPresence(&panel, presence);
        Overlay::Internal::AttachPanel(state, frame, &panel);

        const bool header = !SString_IsEmpty(frame->Title);
        if (header)
        {
            const Edges inset = frame->Inset;
            BeginContainer(S("__header"), ElementOptions{}
                                              .Width(SizeFill())
                                              .Height(SizeFit())
                                              .FlexShrink(0)
                                              .Row()
                                              .AlignItems(AlignItems::Center)
                                              .Padding(Padding(inset.Top, inset.Right, 0, inset.Left)));
            Text(S("__title"), frame->Title,
                TextOptions{}.Width(SizeFill()).FontSize(Em(Theme::Type::Title)).FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::Wrap));
            EndContainer();
        }
        Overlay::Internal::BeginBody(frame, BodyOptions(state, frame, options, header), Overlay::Internal::BodyContent(options, ComponentGap(frame->Size)));
    }

    Element& BeginFooter(State* state, const ElementOptions& options)
    {
        Overlay::Internal::PanelFrame* frame = Overlay::Internal::GetPanelFrame(state);
        S_FAIL_IF(!frame || !frame->AcceptsContent(), S("Panel: BeginFooter outside an active panel"));
        const Edges inset = frame->Inset;
        const ElementOptions defaults = ElementOptions{}
                                            .Width(SizeFill())
                                            .Height(SizeFit())
                                            .FlexShrink(0)
                                            .Row()
                                            .JustifyContent(JustifyContent::End)
                                            .AlignItems(AlignItems::Center)
                                            .Gap(ComponentGap(frame->Size))
                                            .Padding(Padding(0, inset.Right, inset.Bottom, inset.Left));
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

        base.Box->DataAs<Result>() = { state->IsOpen != 0, frame ? frame->Title : SString{} };
        return MakeResult<Result>(base);
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        i32 clickedButton = -1;
        Begin(id, state, options);
        if (AcceptsContent(state))
        {
            if (options._Message)
            {
                const TextOptions defaults = TextOptions{}
                                                 .Width(SizeFill())
                                                 .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                                                 .TextWrap(TextWrap::Wrap)
                                                 .TextAlign(Renderer::TextAlign::TopLeft);
                Text(S("__message"), SString_FromCStr(GetArena(), options._Message), MergeTextOptions(options._MessageText, defaults));
            }

            if (options._Buttons && options._ButtonCount > 0)
            {
                BeginFooter(state);
                for (i32 i = 0; i < options._ButtonCount; i++)
                {
                    const Button& button = options._Buttons[i];
                    const SString label = button._Label ? SString_FromCStr(GetArena(), button._Label) : SString{};
                    if (UI::Button::Build(KeyedID(S("__button"), (u64)i), label, UI::Button::Options{}.Variant(button._Variant)).Activated())
                    {
                        clickedButton = i;
                        Overlay::Close(state);
                    }
                }
                EndFooter(state);
            }
        }

        Result result = End(state);
        result.ButtonIndex = clickedButton;
        if (clickedButton >= 0) result.Closed = true;
        return result;
    }
}
