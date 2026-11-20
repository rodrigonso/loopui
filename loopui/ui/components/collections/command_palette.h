#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/core/types/sstring.h"

// A reusable "drill-in launcher": a centered modal hosting a filter field over a list, with a
// caller-defined stack of pages. Selecting a row can either perform an action or drill into a
// sub-page; a back button in the filter's leading slot, Escape, and Backspace-on-empty all drill
// back out, and dismissing at the root closes the palette.
//
// The component is semantics-agnostic: a "page" is just a caller-defined u32 id. The caller owns
// filtering (rebuilding its row model from the filter text), supplies the row model, renders the
// rows, and dispatches commits (drill-in vs. action). The component owns the modal shell, the page
// stack, the filter field, the embedded list, focus/cursor reset on navigation, and the uniform
// dismissal navigation.
//
//   BeginBuild(...)
//     for (row = FirstVisibleRow(); row <= LastVisibleRow(); row++) {
//       BeginRow(...); ...; ElementResult r = EndRow();
//     }
//   Result result = EndBuild();

namespace UI::CommandPalette
{
    inline constexpr u32 c_maxPageDepth = 8;

    struct State;

    State* MakeState(SArena* arena, u32 inputCapacity = 256);
    void ReleaseState(State* state);

    bool IsOpen(State* state);
    void Open(State* state, u32 rootPageId = 0);
    void OpenToPath(State* state, const u32* pagePath, u32 pathCount);

    // Requests dismissal. IsOpen stays true until a *built* frame retires the modal's close
    // animation, so a caller must keep calling BeginBuild/EndBuild while IsOpen reports true
    // rather than stopping as soon as it asked to close.
    void Close(State* state);

    void DrillIn(State* state, u32 pageId);
    bool DrillOut(State* state); // false at the root

    bool NavigateToPage(State* state, u32 pageId);
    u32 CurrentPage(const State* state);

    SString GetFilterText(State* state);
    void SetFilterText(State* state, const SChar* text);

    // Index into the caller's filtered row model, not a row key.
    i64 Cursor(const State* state);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);

    struct Params
    {
        ListView::Model Rows = {};
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};

        const SChar* Placeholder = nullptr; // filter placeholder for the current page

        u16 WidthSp = 0;     // content width in design px (0 => default 800)
        u16 MaxHeightPx = 0; // max popup height in px (0 => ~80% of the viewport)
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
        static constexpr const SChar* TypeName = S("commandPalette");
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

        i64 ActivatedIndex = -1; // row Enter-committed this frame, or -1. Clicks are NOT included:
                                 // the caller reads them off BeginRow/EndRow's own ElementResult,
                                 // which is also where a click's modifiers are available.
        u16 SubmitModifiers = 0; // raw physical modifiers on the submitting Enter
        u8 FilterChanged : 1 = false;
        u8 Submitted : 1 = false;
        u8 Cancelled : 1 = false;           // the palette was dismissed / closed this frame
        u8 CompletionRequested : 1 = false; // unmodified Tab on the filter, when CaptureTab is set
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    Element& BeginRow(State* state, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
}
