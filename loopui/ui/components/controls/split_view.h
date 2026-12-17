#pragma once
#include "loopui/ui/ui.h"

namespace UI::SplitView
{
    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Direction | OptionCap::Interaction>
    {
        Options() = default;
        Options(const ElementOptionsData& options) : OptionsBase(options) {}

        u16 _MinFirst = 0;
        u16 _MinSecond = 0;
        u16 _Step = 0;
        Opt<Color> _DividerColor = {};
        bool _Proportional = false;
        bool _Collapsible = false;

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
        Options& DividerColor(Color color)
        {
            _DividerColor = color;
            return *this;
        }
        Options& Proportional(bool v = true)
        {
            _Proportional = v;
            return *this;
        }
        Options& Collapsible(bool v = true)
        {
            _Collapsible = v;
            return *this;
        }
    };

    struct State;

    State* MakeState(f32 initialFraction = 0.5f);
    void ReleaseState(State* state);

    f32 Position(const State* state);
    void SetPosition(State* state, f32 position);
    bool IsCollapsed(const State* state, u32 pane);
    void SetCollapsed(State* state, u32 pane, bool collapsed);
    void ToggleCollapse(State* state, u32 pane);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("splitView");
        struct Data
        {
            f32 Position = 0.0f;
            f32 Available = 0.0f;
            Color DividerColor = {};
            i8 CollapsedPane = -1;
            bool Vertical = false;
            bool Dragging = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        f32 Position = 0.0f;
        bool Changed = false;
    };

    struct HandleResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("splitViewHandle");
        struct Data
        {
            bool Vertical = false;
            bool Dragging = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Element& BeginItem(State* state, u32 pane, const ElementOptions& options = {});
    ElementResult EndItem(State* state);
    Result End(State* state);
}
