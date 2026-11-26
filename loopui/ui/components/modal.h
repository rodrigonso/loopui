#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/button.h"
#include "loopui/core/types/sstring.h"

namespace UI::Modal
{
    struct Button
    {
        const SChar* _Label = nullptr;
        ButtonVariant _Variant = ButtonVariant::Secondary;

        Button& Label(const SChar* l)
        {
            _Label = l;
            return *this;
        }
        Button& Variant(ButtonVariant v)
        {
            _Variant = v;
            return *this;
        }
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

        const SChar* _Title = nullptr;
        const SChar* _Message = nullptr;
        TextOptions _MessageText = {};
        Button* _Buttons = nullptr;
        i32 _ButtonCount = 0;
        u8 _Scrim : 1 = true;
        u8 _LightDismiss : 1 = true;
        u8 _Dismissable : 1 = true;

        Options& Title(const SChar* t)
        {
            _Title = t;
            return *this;
        }
        // The message wraps to the panel's width; `text` overrides its style, as `.TextWrap(UI::TextWrap::NoWrap)
        // .TextOverflow(Renderer::TextOverflow::Ellipsis)` does to keep a path on one line.
        Options& Message(const SChar* m, const TextOptions& text = {})
        {
            _Message = m;
            _MessageText = text;
            return *this;
        }
        Options& Buttons(Button* buttons, i32 count)
        {
            _Buttons = buttons;
            _ButtonCount = count;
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
        static constexpr const SChar* TypeName = LOOPUI_S("modal");
        struct Data
        {
            bool Open = false;
            SString Title = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 ButtonIndex = -1;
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

    Result Build(const SChar* id, State* state, const Options& options = {});

    bool BeginBuild(const SChar* id, State* state, const Options& options = {});
    void BeginFooter(State* state, const ElementOptions& options = {});
    void EndFooter(State* state);
    Result EndBuild(State* state);
}
