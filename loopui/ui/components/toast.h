#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Toast
{
    enum class Kind : u8
    {
        Info = 0,
        Success,
        Warning,
        Danger
    };

    enum class Corner : u8
    {
        BottomRight = 0,
        BottomLeft,
        TopRight,
        TopLeft
    };

    using Handle = u32;

    inline constexpr u32 c_defaultDurationMs = 4000;

    struct Params
    {
        SString Title = {};
        SString Message = {};
        Toast::Kind Kind = Toast::Kind::Info;
        u32 DurationMs = c_defaultDurationMs;
        SString ActionLabel = {};
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_DIRECTION_BUILDERS(Options)
        S_UI_ARRANGE_BUILDERS(Options)
        S_UI_NO_INTERACTION_BUILDERS
        S_UI_SIZE_BUILDERS(Options)

        Toast::Corner _Corner = Toast::Corner::BottomRight;
        Opt<Edges> _WindowMargins = {};

        Options& Corner(Toast::Corner corner)
        {
            _Corner = corner;
            return *this;
        }
        Options& WindowMargins(Edges margins)
        {
            _WindowMargins = margins;
            return *this;
        }
    };

    struct Item
    {
        Toast::Handle Handle = 0;
        SString Title = {};
        SString Message = {};
        SString Action = {};
        Toast::Kind Kind = Toast::Kind::Info;
        u8 Sticky : 1 = false;
        u8 Leaving : 1 = false;
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("toastHost");
        struct Data
        {
            u32 Count = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Handle ActionToast = 0;
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("toast");
        struct Data
        {
            SString Title = {};
            SString Message = {};
            SString Action = {};
            Toast::Kind Kind = Toast::Kind::Info;
            Toast::Handle Handle = 0;
            bool Sticky = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct State;

    State* MakeState(SArena* arena, u32 capacity = 6);
    void ReleaseState(State* state);

    Handle Show(State* state, const Params& params);
    void Dismiss(State* state, Handle handle);
    void Clear(State* state);
    u32 Count(const State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    bool BeginItem(State* state, Item* outItem = nullptr, const ElementOptions& cardOptions = {});
    ItemResult EndItem(State* state);
    Result EndBuild(State* state);
}