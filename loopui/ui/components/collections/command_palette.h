#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/core/types/sstring.h"

namespace UI::CommandPalette
{
    inline constexpr u32 c_maxPageDepth = 8;

    struct State;

    State* MakeState(SArena* arena, u32 inputCapacity = 256);
    void ReleaseState(State* state);

    bool IsOpen(State* state);
    void Open(State* state, u32 rootPageId = 0);
    void OpenToPath(State* state, const u32* pagePath, u32 pathCount);

    void Close(State* state);

    void DrillIn(State* state, u32 pageId);
    bool DrillOut(State* state);

    bool NavigateToPage(State* state, u32 pageId);
    u32 CurrentPage(const State* state);

    SString GetFilterText(State* state);
    void SetFilterText(State* state, const SChar* text);

    i64 Cursor(const State* state);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);

    struct Params
    {
        ListView::Model Rows = {};
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};

        const SChar* Placeholder = nullptr;

        u16 WidthSp = 0;
        u16 MaxHeightPx = 0;
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        Icons::Icon _LeadingIcon = IconId::Search;
        u8 _ShowCloseButton : 1 = true;
        u8 _AutoFocus : 1 = true;
        u8 _CaptureTab : 1 = false;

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
        Options& CaptureTab(bool v = true)
        {
            _CaptureTab = v;
            return *this;
        }
    };

    struct Result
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
        u8 Submitted : 1 = false;
        u8 Cancelled : 1 = false;
        u8 CompletionRequested : 1 = false;
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
}
