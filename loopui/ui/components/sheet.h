#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

// A panel that slides in from an edge of the window over a scrim, for a task that needs more
// room than a dialog: editing a record, a settings pane, details beside a list. Like a Modal it
// holds keyboard focus until it closes.
namespace UI::Sheet
{
    enum class Side : u8
    {
        Right = 0,
        Left,
        Bottom
    };

    // Width sizes a side sheet and Height a bottom one. The flow options lay out the body, which
    // holds what the caller builds; the rest styles the panel.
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
        bool _Dismissable = true;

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
        // Whether Escape, the scrim and the close button close it. A sheet that must be
        // answered turns this off and closes itself from its own buttons.
        Options& Dismissable(bool dismissable = true)
        {
            _Dismissable = dismissable;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("sheet");
        struct Data
        {
            bool Open = false;
            Sheet::Side Side = Sheet::Side::Right;
            SString Title = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Closed : 1 = false; // the close animation finished this frame
    };

    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    // True from Open until the close animation finishes.
    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state); // starts the close animation; does nothing if already closed or closing

    // Focuses `elementID` when the sheet opens, unless something inside already has focus.
    // Without it the first focusable element gets focus.
    void SetDefaultFocus(State* state, ElementID elementID);

    // Returns whether to build content: true while the sheet is open. Content lands in a
    // scrolling body under the title row. EndBuild is called either way.
    bool BeginBuild(const SChar* id, State* state, const Options& options = {});
    // Ends the body and starts a row of buttons pinned to the bottom of the sheet.
    void BeginFooter(State* state, const ElementOptions& options = {});
    void EndFooter(State* state);
    Result EndBuild(State* state);
}