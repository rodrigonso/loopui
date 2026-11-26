#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Sheet
{
    enum class Side : u8
    {
        Right = 0,
        Left,
        Bottom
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

        Sheet::Side _Side = Sheet::Side::Right;
        const SChar* _Title = nullptr;
        u8 _Scrim : 1 = true;
        u8 _LightDismiss : 1 = true;
        u8 _Dismissable : 1 = true;

        Options& Side(Sheet::Side side)
        {
            _Side = side;
            return *this;
        }
        Options& Title(const SChar* title)
        {
            _Title = title;
            return *this;
        }
        Options& Scrim(bool v = true)
        {
            _Scrim = v;
            return *this;
        }
        Options& LightDismiss(bool v = true)
        {
            _LightDismiss = v;
            return *this;
        }
        Options& Dismissable(bool v = true)
        {
            _Dismissable = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("sheet");
        struct Data
        {
            bool Open = false;
            Sheet::Side Side = Sheet::Side::Right;
            SString Title = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Closed : 1 = false;
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    bool IsClosing(const State* state);
    void Open(State* state);
    void Close(State* state);
    void Reset(State* state);

    void SetDefaultFocus(State* state, ElementID elementID);

    bool BeginBuild(const SChar* id, State* state, const Options& options = {});
    void BeginFooter(State* state, const ElementOptions& options = {});
    void EndFooter(State* state);
    Result EndBuild(State* state);
}