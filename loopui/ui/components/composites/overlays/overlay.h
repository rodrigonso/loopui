#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"
#include "loopui/core/types/sstring.h"

namespace UI::Overlay
{
    enum class Anchor : u8
    {
        Auto = 0,
        Bottom,
        Top,
        Right,
        Left
    };

    inline constexpr bool IsBesideAnchor(Anchor anchor) { return anchor == Anchor::Right || anchor == Anchor::Left; }

    struct State
    {
        u8 IsOpen : 1 = false;
        u8 PendingClose : 1 = false;
        u8 NavFocusSettled : 1 = false;
        ElementID PanelID = 0;
        AnimFloat Presence = {};
    };

    bool Open(State* state);
    void Close(State* state);
    void Toggle(State* state);
    void Reset(State* state);
    bool IsOpen(const State* state);
    bool IsClosing(const State* state);
    bool IsShowing(const State* state);
    void SetDefaultFocus(const State* state, ElementID elementID);

    struct FlyoutParams
    {
        Rect32 AnchorRect = {};
        Overlay::Anchor Anchor = Overlay::Anchor::Auto;

        Opt<u16> Width = {};
        u16 MinWidth = 0;
        Opt<u16> MaxWidth = {};
        Opt<u16> Height = {};
        Opt<u16> MaxHeight = {};
        u16 Gap = 0;
        u16 ViewportInset = 0;
        u8 ScrollWhenConstrained : 1 = false;
        u8 Backdrop : 1 = true;
        u8 Centered : 1 = false;
    };

    struct FlyoutOptions : OptionsBase<FlyoutOptions, OptionCap::Flow | OptionCap::Box | OptionCap::Surface | OptionCap::Interaction | OptionCap::Size>
    {
        FlyoutOptions() = default;
        FlyoutOptions(const ElementOptionsData& options) : OptionsBase(options) {}
    };

    struct FlyoutResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("flyout");
        struct Data
        {
            bool Open = false;
            bool Closing = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 IsOpen : 1 = false;
        u8 Closed : 1 = false;
    };

    struct FlyoutState : State
    {
        ElementID SurfaceID = 0;
        u8 BackdropDismissed : 1 = false;

        FlyoutResult _FrameResult = {};
        Element* _FrameBackdrop = nullptr;
        Element* _FrameSink = nullptr;
        u8 _FrameFlyoutEmitted : 1 = false;
        u8 _FrameAcceptsContent : 1 = false;
        u8 _FrameFreshOpen : 1 = false;
        u8 _FrameDismissed : 1 = false;
        u8 _FrameCancelled : 1 = false;
    };

    struct PanelState : State
    {
        struct PartsState
        {
            Element* Body = nullptr;
            u8 BodyOpen : 1 = false;
            u8 FooterOpen : 1 = false;
            u8 HadFooter : 1 = false;
            u8 HasFooter : 1 = false;
        };
        PartsState Parts = {};

        Element* _FrameScrim = nullptr;
        SString _FrameTitle = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        Edges _FrameInset = {};
        u16 _FrameGap = 0;
        u8 _FrameSide = 0;
        u8 _FrameEmitted : 1 = false;
        u8 _FrameClosed : 1 = false;
        u8 _FrameDismissable : 1 = false;
        u8 _FrameLightDismiss : 1 = false;
    };

    Element& BeginFlyout(const SChar* id, FlyoutState* state, const FlyoutParams& params, const FlyoutOptions& options = {},
        const ElementType& type = ElementTypeOf<FlyoutResult>);
    FlyoutResult EndFlyout(FlyoutState* state);

    bool AcceptsContent(const FlyoutState* state);
    bool IsFreshOpen(const FlyoutState* state);
    bool WasDismissed(const FlyoutState* state);
    bool WasCancelled(const FlyoutState* state);

    Rect32 ScreenRect(const Element* element);
    Rect32 PanelRect(const FlyoutState* state);

    const SChar* SuffixedID(const SChar* id, const SChar* suffix);
    ElementOptions SurfaceDefaults(ComponentSize size);

    inline constexpr f32 DefaultMinWidthEm = 10.0f;
    inline constexpr f32 DefaultMaxWidthEm = 24.0f;
    u16 DefaultMinWidth();
    u16 DefaultMaxWidth();
}
