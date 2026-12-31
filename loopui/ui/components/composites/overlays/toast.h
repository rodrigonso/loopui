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

    struct Handle
    {
        u32 Value = 0;

        constexpr Handle() = default;
        constexpr explicit Handle(u32 value) : Value(value) {}
        constexpr bool IsValid() const { return Value != 0; }
        constexpr explicit operator bool() const { return Value != 0; }
        constexpr bool operator==(Handle other) const { return Value == other.Value; }
        constexpr bool operator!=(Handle other) const { return Value != other.Value; }
    };
    static_assert(sizeof(Handle) == 4);

    inline constexpr u32 DefaultDurationMs = 4000;

    struct Params
    {
        SString Title = {};
        SString Message = {};
        Toast::Kind Kind = Toast::Kind::Info;
        u32 DurationMs = DefaultDurationMs;
        SString ActionLabel = {};
    };

    struct Options : OptionsBase<Options, OptionCap::Flow | OptionCap::Box | OptionCap::Surface | OptionCap::Size>
    {
        Toast::Corner _Corner = Toast::Corner::BottomRight;
        Opt<Logical::Edges> _WindowMargins = {};

        Options& Corner(Toast::Corner corner)
        {
            _Corner = corner;
            return *this;
        }
        Options& WindowMargins(Logical::Edges margins)
        {
            _WindowMargins = margins;
            return *this;
        }
    };

    struct Item
    {
        Toast::Handle Handle = {};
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

        Handle ActionToast = {};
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
            Toast::Handle Handle = {};
            bool Sticky = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct State;

    State* MakeState(u32 capacity = 6);
    void ReleaseState(State* state);

    Handle Show(State* state, const Params& params);
    bool Update(State* state, Handle handle, const Params& params);
    void Dismiss(State* state, Handle handle);
    void Clear(State* state);
    u32 Count(const State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    u32 VisibleItemCount(const State* state);
    Element& BeginItem(State* state, u32 index, Item* outItem = nullptr, const ElementOptions& cardOptions = {});
    ItemResult EndItem(State* state);
    Result End(State* state);
}
