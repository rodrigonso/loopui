#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/core/types/sstring.h"

namespace UI::CommandPalette
{
    inline constexpr u32 MaxPageDepth = 8;

    struct State;

    State* MakeState(u32 inputCapacity = 256);
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Open(State* state, u32 rootPageID = 0);
    void OpenToPath(State* state, const u32* pagePath, u32 pathCount);

    void Close(State* state);

    void DrillIn(State* state, u32 pageId);
    bool DrillOut(State* state);

    bool NavigateToPage(State* state, u32 pageId);
    u32 CurrentPage(const State* state);

    SString FilterText(State* state);
    void SetFilterText(State* state, const SChar* text);
    ListView::State* List(State* state);

    struct Params
    {
        ListView::Model Rows = {};
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};

        const SChar* Placeholder = nullptr;

        u16 WidthSp = 0;
        u16 MaxHeightPx = 0;
    };

    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Surface | OptionCap::Interaction | OptionCap::Size>
    {
        Icons::Icon _LeadingIcon = IconId::Search;
        u8 _ShowCloseButton : 1 = true;
        u8 _AutoFocus : 1 = true;

        Options& LeadingIcon(Icons::Icon i)
        {
            _LeadingIcon = i;
            return *this;
        }
        Options& ShowCloseButton(bool v = true)
        {
            _ShowCloseButton = v;
            return *this;
        }
        Options& AutoFocus(bool v = true)
        {
            _AutoFocus = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("commandPalette");
        struct Data
        {
            SString Filter = {};
            u32 Page = 0;
            u32 Depth = 0;
            i64 Count = 0;
            i64 CursorIndex = -1;
            bool Open = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i64 ActivatedIndex = -1;
        u16 SubmitModifiers = 0;
        u8 FilterChanged : 1 = false;
        u8 CompletionRequested : 1 = false;
        u8 Submitted : 1 = false;
        u8 Cancelled : 1 = false;
    };

    bool AcceptsContent(const State* state);
    void Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result End(State* state);
}
