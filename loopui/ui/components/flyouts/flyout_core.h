#pragma once
#include "loopui/ui/ui.h"

namespace UI::FlyoutCore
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

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the flyout's own reservations; optional

    bool IsOpen(const State* state);
    bool IsClosing(const State* state); // open, but playing its exit animation
    void Open(State* state);
    void Close(State* state);

    struct Params
    {
        Rect32 AnchorRect = {};
        FlyoutCore::Anchor Anchor = FlyoutCore::Anchor::Auto;

        Opt<u16> Width = {};
        u16 MinWidth = 0;
        Opt<u16> MaxWidth = {};
        Opt<u16> Height = {};
        Opt<u16> MaxHeight = {};
        u16 Gap = 0;
        u16 ViewportInset = 0;
        u8 ScrollWhenConstrained : 1 = false;
        u8 Backdrop : 1 = true;
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_DIRECTION_BUILDERS(Options)
        S_UI_ARRANGE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)

        Options() = default;
        Options(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }
    };

    namespace Internal
    {
        struct Placement
        {
            Inset PanelOffset = {};
            Opt<u16> Width = {}; // Unset: size to content between MinWidth and MaxWidth.
            u16 MinWidth = 1;
            u16 MaxWidth = 1;
            Opt<u16> Height = {};
            u16 MaxHeight = 1;
        };

        Placement ResolvePlacement(const Params& params, Size32 measured, Size32 window);
    }

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("flyout");
        struct Data
        {
            bool Open = false;
            bool Closing = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 IsOpen : 1 = false;
        u8 Closed : 1 = false;
    };

    // Composite controls supply their root descriptor without replacing the payload after creation.
    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {},
        const ElementType& type = ElementTypeOf<Result>);
    Result EndBuild(State* state);

    bool AcceptsContent(const State* state);

    bool IsFreshOpen(const State* state);

    Rect32 ScreenRect(const Element* element);
    Rect32 PanelRect(const State* state);

    // id with suffix appended, in the frame arena. Flyouts reparent to the tree root, so a picker
    // derives its panel's id from its field's to keep it unique across pickers.
    const SChar* SuffixedID(const SChar* id, const SChar* suffix);

    ElementOptions SurfaceDefaults(ComponentSize size);
    inline constexpr f32 c_defaultMinWidthEm = 10.0f;
    inline constexpr f32 c_defaultMaxWidthEm = 24.0f;

    u16 DefaultMinWidth();
    u16 DefaultMaxWidth();
}
