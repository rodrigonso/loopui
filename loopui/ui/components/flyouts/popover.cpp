#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/popover.h"
#include "loopui/ui/components/component.h"

namespace UI::Popover
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    struct State
    {
        FlyoutCore::State* Core = nullptr;
    };

    namespace
    {
        Opt<u16> PixelSize(const Opt<UI::Size>& size)
        {
            if (!size || size.Value.Kind != SizeKind::Pixels) return {};
            return size.Value.Value;
        }
    } // namespace

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        *state = {};
        state->Core = FlyoutCore::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (state) FlyoutCore::ReleaseState(state->Core);
    }

    bool IsOpen(const State* state) { return state && FlyoutCore::IsOpen(state->Core); }

    void Open(State* state)
    {
        if (state) FlyoutCore::Open(state->Core);
    }

    void Close(State* state)
    {
        if (state) FlyoutCore::Close(state->Core);
    }

    void Toggle(State* state)
    {
        if (IsOpen(state)) Close(state);
        else Open(state);
    }

    bool BeginBuild(const SChar* id, State* state, const ElementResult& anchor, const Options& options)
    {
        return BeginBuild(id, state, FlyoutCore::ScreenRect(anchor.Box), options);
    }

    bool BeginBuild(const SChar* id, State* state, Rect32 anchorRect, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const ElementOptions defaults =
            FlyoutCore::SurfaceDefaults(size).Padding(Padding(Sp(Theme::Spacing::L))).Gap(ComponentGap(size)).Vertical();
        const FlyoutCore::Options panelOptions = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);

        FlyoutCore::Params params = {};
        params.AnchorRect = anchorRect;
        params.Anchor = options._Side;
        params.Width = PixelSize(options.Layout.Width);
        params.Height = PixelSize(options.Layout.Height);
        // A width the caller gives is the width, even below the minimum a popover sizing itself keeps.
        const u16 defaultMinWidth = params.Width ? min(*params.Width, FlyoutCore::DefaultMinWidth()) : FlyoutCore::DefaultMinWidth();
        params.MinWidth = PixelSize(options.Layout.MinWidth).Or(defaultMinWidth);
        params.MaxWidth = (u16)max((i32)params.MinWidth, (i32)PixelSize(options.Layout.MaxWidth).Or(FlyoutCore::DefaultMaxWidth()));
        params.MaxHeight = PixelSize(options.Layout.MaxHeight);
        params.Gap = options._AnchorGap.Or(Sp(Theme::Spacing::XS));
        params.ViewportInset = Sp(Theme::Spacing::S);
        params.ScrollWhenConstrained = true;
        params.Backdrop = true;

        Element& root = FlyoutCore::BeginBuild(id, state->Core, params, panelOptions, ElementTypeOf<Result>);
        root.DataAs<Result>() = { IsOpen(state) };
        return FlyoutCore::AcceptsContent(state->Core);
    }

    Result EndBuild(State* state)
    {
        const FlyoutCore::Result core = FlyoutCore::EndBuild(state->Core);
        Result result = MakeResult<Result>(core);
        result.Box->DataAs<Result>() = { IsOpen(state) };
        result.IsOpen = core.IsOpen;
        result.Closed = core.Closed;
        return result;
    }
}