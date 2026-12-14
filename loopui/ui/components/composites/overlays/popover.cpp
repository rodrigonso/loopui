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
        Opt<u16> PixelSize(const Opt<UI::Size>& size)
        {
            if (!size || size.Value.Kind != SizeKind::Pixels) return {};
            return size.Value.Value;
        }
    }

    Element& Begin(const SChar* id, State* state, const ElementResult& anchor, const Options& options)
    {
        return Begin(id, state, Overlay::ScreenRect(anchor.Box), options);
    }

    Element& Begin(const SChar* id, State* state, Rect32 anchorRect, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ElementOptions defaults =
            Overlay::SurfaceDefaults(size).Padding(Padding(Sp(Theme::Spacing::L))).Gap(ComponentGap(size)).Column();
        const Overlay::FlyoutOptions panelOptions = MergeElementOptions(options, defaults);

        Overlay::FlyoutParams params = {};
        params.AnchorRect = anchorRect;
        params.Anchor = options._Side;
        params.Width = PixelSize(options.Layout.Width);
        params.Height = PixelSize(options.Layout.Height);
        const u16 defaultMinWidth = params.Width ? min(*params.Width, Overlay::DefaultMinWidth()) : Overlay::DefaultMinWidth();
        params.MinWidth = PixelSize(options.Layout.MinWidth).Or(defaultMinWidth);
        params.MaxWidth = (u16)max((i32)params.MinWidth, (i32)PixelSize(options.Layout.MaxWidth).Or(Overlay::DefaultMaxWidth()));
        params.MaxHeight = PixelSize(options.Layout.MaxHeight);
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