#pragma once
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::ComboBox
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the combo box's own reservations; optional

    i64 GetSelectedIndex(const State* state);
    void SetSelectedIndex(State* state, i64 index);
    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 CursorIndex(const State* state);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("comboBox");
        struct Data
        {
            i64 SelectedIndex = -1;
            i64 Count = 0;
            bool Expanded = false;
            SString SelectedLabel = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i64 SelectedIndex = -1;
        u8 SelectionChanged : 1 = false;
        u8 Closed : 1 = false;
    };

    struct Params
    {
        i64 ItemCount = 0;
        f32 PopupMaxRows = 8;
    };

    struct TriggerOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(TriggerOptions)
        S_UI_PLACE_BUILDERS(TriggerOptions)
        S_UI_SURFACE_BUILDERS(TriggerOptions)
        S_UI_TEXT_BUILDERS(TriggerOptions)
        S_UI_INTERACTION_BUILDERS(TriggerOptions)
        S_UI_SIZE_BUILDERS(TriggerOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        SString _SelectedLabel = {};
        FieldStyle _Style = FieldStyle::Outlined;
        u8 _ShowChevron : 1 = true;

        TriggerOptions& SelectedLabel(SString l)
        {
            _SelectedLabel = l;
            return *this;
        }
        // No fill or edge until the pointer reaches it, for a picker set into a toolbar.
        TriggerOptions& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        // The trailing chevron; drop it where the label alone reads as a picker.
        TriggerOptions& ShowChevron(bool v = true)
        {
            _ShowChevron = v;
            return *this;
        }
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        FlyoutCore::Anchor _Anchor = FlyoutCore::Anchor::Auto;

        Options& Anchor(FlyoutCore::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
    };

    ElementResult Trigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options = {});

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    Result EndBuild(State* state);

    bool AcceptsContent(const State* state);

    Element& BeginItem(State* state, i64 index, const ElementOptions& options = {});
    ElementResult EndItem(State* state);
    void Item(State* state, i64 index, SString label);
}
