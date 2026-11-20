#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/button.h"
#include "loopui/core/types/sstring.h"

namespace UI::Modal
{
    struct BackdropOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(BackdropOptions)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(BackdropOptions)
        S_UI_INTERACTION_BUILDERS(BackdropOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_SIZE_BUILDERS

        u8 _LightDismiss : 1 = true;

        BackdropOptions& LightDismiss(bool v = true)
        {
            _LightDismiss = v;
            return *this;
        }
    };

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

        BackdropOptions Backdrop = {};
        ElementOptions Header = {};
        ElementOptions Body = {};
        ElementOptions Footer = {};

        const SChar* _Title = nullptr;
        const SChar* _Message = nullptr;
        TextOptions _MessageText = {};
        Button* _Buttons = nullptr;
        i32 _ButtonCount = 0;
        u8 _Scrim : 1 = true;

        Options& LightDismiss(bool v = true)
        {
            Backdrop._LightDismiss = v;
            return *this;
        }
        Options& Scrim(bool v = true)
        {
            _Scrim = v;
            return *this;
        }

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
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("modal");
        struct Data
        {
            bool Open = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 ButtonIndex = -1;
        u8 Closed : 1 = false;
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);
    bool IsOpen(State* state);
    bool IsClosing(State* state);
    f32 OpenProgress(State* state);
    f32 CloseProgress(State* state);
    void Open(State* state);
    void Close(State* state);
    void Reset(State* state);
    void Reenter(State* state);

    bool HasKeyboardFocus(State* state);
    void SetDefaultFocus(State* state, ElementID elementID);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    Result EndBuild(State* state);

    Element& BeginHeader(State* state, const ElementOptions& options = {});
    ElementResult EndHeader();

    Element& BeginBody(State* state, const ElementOptions& options = {});
    ElementResult EndBody();

    Element& BeginFooter(State* state, const ElementOptions& options = {});
    ElementResult EndFooter();
}
