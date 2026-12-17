#pragma once
#include "loopui/ui/components/composites/pickers/list_picker.h"
#include "loopui/ui/components/controls/chip.h"

namespace UI::MultiSelect
{
    struct State;

    using LabelFn = SString (*)(i64 index, void* context);

    State* MakeState();
    void ReleaseState(State* state);

    bool IsSelected(const State* state, i64 index);
    void SetSelected(State* state, i64 index, bool selected);
    void ToggleSelected(State* state, i64 index);
    i64 SelectionCount(const State* state);
    i64 SelectedAt(const State* state, i64 slot);
    void SelectAll(State* state, i64 itemCount);
    void ClearSelection(State* state);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    SString SearchText(const State* state);
    void ClearSearch(State* state);

    struct Params
    {
        i64 ItemCount = 0;
        LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
        bool ShowSelectAll = false;
    };

    struct Options : ListTriggerOptions<Options>
    {
        u32 _MaxVisibleChips = 3;

        Options& MaxVisibleChips(u32 count) { _MaxVisibleChips = count; return *this; }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("multiSelect");
        struct Data
        {
            i64 SelectedCount = 0;
            i64 Count = 0;
            bool Expanded = false;
            ValidationState Status = ValidationState::None;
            SString SearchText = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i64 SelectedCount = 0;
        i64 ToggledIndex = -1;
        u8 SelectionChanged : 1 = false;
        u8 ToggledSelected : 1 = false;
        u8 Cleared : 1 = false;
        u8 Closed : 1 = false;
    };

    Element& BeginTrigger(const SChar* id, State* state, const Params& params, const Options& options = {});
    Element& BeginSelectedItem(State* state, i64 index);
    Chip::Result EndSelectedItem(State* state);
    Chip::Result BuildSelectedItem(State* state, i64 index, SString label);
    ElementResult EndTrigger(State* state);
    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const Options& options = {});

    Element& Begin(const SChar* id, State* state, const ListPopupOptions& popup = {});
    bool AcceptsContent(const State* state);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 ItemIndex(const State* state, i64 row);
    Element& BeginItem(State* state, i64 row);
    ElementResult EndItem(State* state);
    ElementResult BuildItem(State* state, i64 row, SString label);
    Result End(State* state);

    Result Build(const SChar* id, State* state, const Params& params, const Options& options = {}, const ListPopupOptions& popup = {});
}
