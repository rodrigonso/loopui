#pragma once
#include "loopui/ui/ui.h"

namespace UI::SplitView
{
    // Panes sit side by side by default; .Column() stacks them. .MinFirst() and .MinSecond()
    // keep each pane at least that many logical pixels. .Step() is how far an arrow key moves the
    // divider. .Proportional() keeps the split at the same fraction when the view is resized,
    // instead of holding the first pane's size.
    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_DIRECTION_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        Options() = default;
        Options(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

        u16 _MinFirst = 0;
        u16 _MinSecond = 0;
        u16 _Step = 0; // 0 picks a step from the spacing scale
        bool _Proportional = false;

        Options& MinFirst(u16 px)
        {
            _MinFirst = px;
            return *this;
        }
        Options& MinSecond(u16 px)
        {
            _MinSecond = px;
            return *this;
        }
        Options& Step(u16 px)
        {
            _Step = px;
            return *this;
        }
        Options& Proportional(bool v = true)
        {
            _Proportional = v;
            return *this;
        }
    };

    // Where the divider sits: the first pane's extent in logical pixels, resolved from
    // InitialFraction on the first frame the view has a size. Everything after Available is
    // per-frame bookkeeping.
    struct State
    {
        f32 Position;
        f32 Fraction;
        f32 InitialFraction;
        f32 Available;

        Element* Root;
        Element* First;
        bool Vertical;
        bool Proportional;
        f32 MinFirst;
        f32 MinSecond;
        f32 Step;
        f32 StartPosition;
        u32 PaneIndex;
    };

    // initialFraction is the first pane's share of the view, which a double-click on the divider
    // restores.
    State* MakeState(SArena* arena, f32 initialFraction = 0.5f);
    void ReleaseState(State* state);

    // Negative until the view has been laid out once.
    f32 GetPosition(const State* state);
    // Clamped to the panes' minimums on the next build.
    void SetPosition(State* state, f32 position);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("splitView");
        struct Data
        {
            f32 Position = 0.0f;
            f32 Available = 0.0f;
            bool Vertical = false;
            bool Dragging = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        f32 Position = 0.0f;
        bool Changed = false; // the divider moved this frame
    };

    struct HandleResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("splitViewHandle");
        struct Data
        {
            bool Vertical = false;
            bool Dragging = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    // Pane 0 is the first (left or top) pane, pane 1 the second. Build each once, in order.
    Element& BeginItem(State* state, u32 pane, const ElementOptions& options = {});
    ElementResult EndItem(State* state);
    Result EndBuild(State* state);
}
