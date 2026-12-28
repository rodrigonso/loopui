#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/popover.h"
#include "loopui/ui/components/composites/overlays/overlay_internal.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::Popover
{
    LOOPUI_DEFINE_OVERLAY_STATE(Overlay::FlyoutState, "UI::Popover::State")

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    namespace
    {
        Opt<UI::Size> FixedSize(const Opt<UI::Size>& size)
        {
            if (!size) return {};
            const UI::Size pixels = ToPhysical(*size);
            return pixels.Kind == SizeKind::PhysicalPixels ? Opt<UI::Size>(pixels) : Opt<UI::Size>();
        }
    }

    Element& Begin(const SChar* id, State* state, const ElementResult& anchor, const Options& options)
    {
        return Begin(id, state, Overlay::ScreenRect(anchor.Box), options);
    }

    Element& Begin(const SChar* id, State* state, Physical::Rect anchorRect, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ElementOptions defaults =
            Overlay::SurfaceDefaults(size).Padding(Padding(Sp(Theme::Spacing::L))).Gap(ComponentGap(size)).Column();
        const Overlay::FlyoutOptions panelOptions = options.WithDefaults(defaults);

        Overlay::FlyoutParams params = {};
        params.AnchorRect = anchorRect;
        params.Anchor = options._Side;
        params.Width = FixedSize(options.Layout.Width);
        params.Height = FixedSize(options.Layout.Height);
        const u32 defaultMinWidth = ToPhysical(Overlay::DefaultMinWidth());
        params.MinWidth = FixedSize(options.Layout.MinWidth).Or(SizePhysical(params.Width ? min((u32)params.Width->Value, defaultMinWidth) : defaultMinWidth));
        const UI::Size maxWidth = FixedSize(options.Layout.MaxWidth).Or(ToPhysical(SizePixels(Overlay::DefaultMaxWidth())));
        params.MaxWidth = SizePhysical(max((u32)params.MinWidth.Value, (u32)maxWidth.Value));
        params.MaxHeight = FixedSize(options.Layout.MaxHeight);
        params.Gap = options._AnchorGap.Or(Sp(Theme::Spacing::XS));
        params.ViewportInset = Sp(Theme::Spacing::S);
        params.ScrollWhenConstrained = true;
        params.Backdrop = true;

        Element& root = Overlay::BeginFlyout(id, state, params, panelOptions, ElementTypeOf<Result>);
        root.DataAs<Result>() = { Overlay::IsOpen(state) };
        return root;
    }

    bool AcceptsContent(const State* state) { return Overlay::AcceptsContent(state); }

    Result End(State* state)
    {
        const Overlay::FlyoutResult core = Overlay::EndFlyout(state);
        Result result = MakeResult<Result>(core);
        result.Box->DataAs<Result>() = { Overlay::IsOpen(state) };
        result.IsOpen = core.IsOpen;
        result.Closed = core.Closed;
        return result;
    }
}