#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"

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
        ElementID PanelID = {};
        Animation::Float Presence = {};
    };

    void Open(State* state);
    void Close(State* state);
    void Toggle(State* state);
    void Reset(State* state);
    bool IsOpen(const State* state);
    bool IsClosing(const State* state);
    bool IsShowing(const State* state);
    void SetDefaultFocus(const State* state, ElementID elementID);
    bool StepPresence(State* state, f32* outPresence = nullptr, f32 enterMs = Motion::Enter);
    void ApplyPresence(Element* panel, f32 presence);

    struct FlyoutParams
    {
        Physical::Rect AnchorRect = {};
        Overlay::Anchor Anchor = Overlay::Anchor::Auto;

        Opt<Size> Width = {};
        Size MinWidth = {};
        Opt<Size> MaxWidth = {};
        Opt<Size> Height = {};
        Opt<Size> MaxHeight = {};
        u16 Gap = 0;
        u16 ViewportInset = 0;
        u8 ScrollWhenConstrained : 1 = false;
        u8 Backdrop : 1 = true;
        u8 Centered : 1 = false;
        FocusScopeOptions Focus = {};
    };

    struct Placement
    {
        Physical::Inset PanelOffset = {};
        Opt<Size> Width = {};
        Size MinWidth = SizePhysical(1);
        Size MaxWidth = SizePhysical(1);
        Opt<Size> Height = {};
        Size MaxHeight = SizePhysical(1);
        Overlay::Anchor Side = Overlay::Anchor::Bottom;
    };

    Placement ResolvePlacement(const FlyoutParams& params, Physical::Size measured, Physical::Size window);
    Placement ResolvePlacement(const FlyoutParams& params, Physical::Size measured);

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
        ElementID SurfaceID = {};
        u8 BackdropDismissed : 1 = false;
    };

    struct PanelState : State
    {
        u8 HadFooter : 1 = false;
    };

    Element& BeginFlyout(const SChar* id, FlyoutState* state, const FlyoutParams& params, const FlyoutOptions& options = {},
        const ElementType& type = ElementTypeOf<FlyoutResult>);
    FlyoutResult EndFlyout(FlyoutState* state);

    bool AcceptsContent(const FlyoutState* state);
    bool IsFreshOpen(const FlyoutState* state);
    bool WasDismissed(const FlyoutState* state);
    bool WasCancelled(const FlyoutState* state);

    Physical::Rect ScreenRect(const Element* element);
    Physical::Rect PanelRect(const FlyoutState* state);

    const SChar* SuffixedID(const SChar* id, const SChar* suffix);
    ElementOptions SurfaceDefaults(Opt<ComponentSize> size = {});

    inline constexpr f32 DefaultMinWidthEm = 10.0f;
    inline constexpr f32 DefaultMaxWidthEm = 24.0f;
    Size DefaultMinWidth();
    Size DefaultMaxWidth();
}
