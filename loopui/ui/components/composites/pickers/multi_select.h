#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/core/types/sstring.h"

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
        f32 PopupMaxRows = 8;
        LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        SString _Placeholder = {};
        const SChar* _SearchPlaceholder = nullptr;
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;
        u32 _MaxVisibleChips = 3;
        u8 _ShowChevron : 1 = true;
        u8 _Clearable : 1 = false;
        u8 _Searchable : 1 = false;
        u8 _ShowSelectAll : 1 = false;

        Options& Placeholder(SString p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        Options& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
        Options& ShowChevron(bool v = true)
        {
            _ShowChevron = v;
            return *this;
        }
        Options& Clearable(bool v = true)
        {
            _Clearable = v;
            return *this;
        }
        Options& MaxVisibleChips(u32 count)
        {
            _MaxVisibleChips = count;
            return *this;
        }
        Options& Anchor(Overlay::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
        Options& Searchable(bool v = true)
        {
            _Searchable = v;
            return *this;
        }
        Options& SearchPlaceholder(const SChar* p)
        {
            _SearchPlaceholder = p;
            return *this;
        }
        Options& ShowSelectAll(bool v = true)
        {
            _ShowSelectAll = v;
            return *this;
        }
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

    Element& Begin(const SChar* id, State* state);
    bool AcceptsContent(const State* state);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 ItemIndex(const State* state, i64 row);
    Element& BeginItem(State* state, i64 row);
    ElementResult EndItem(State* state);
    ElementResult BuildItem(State* state, i64 row, SString label);
    Result End(State* state);

    Result Build(const SChar* id, State* state, const Params& params, const Options& options = {});
}
