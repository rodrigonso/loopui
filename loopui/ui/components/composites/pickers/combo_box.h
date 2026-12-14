#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::ComboBox
{
    struct State;

    using LabelFn = SString (*)(i64 index, void* context);

    State* MakeState();
    void ReleaseState(State* state);

    i64 SelectedIndex(const State* state);
    void SetSelectedIndex(State* state, i64 index);
    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 CursorIndex(const State* state);
    i64 ItemIndex(const State* state, i64 row);
    i64 FilteredCount(const State* state);
    SString SearchText(const State* state);
    void ClearSearch(State* state);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("comboBox");
        struct Data
        {
            i64 SelectedIndex = -1;
            i64 Count = 0;
            bool Expanded = false;
            SString SelectedLabel = {};
            ValidationState Status = ValidationState::None;
            SString SearchText = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i64 SelectedIndex = -1;
        u8 SelectionChanged : 1 = false;
        u8 Cleared : 1 = false;
        u8 Closed : 1 = false;
    };

    struct Params
    {
        i64 ItemCount = 0;
        f32 PopupMaxRows = 8;
        LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
    };

    struct TriggerOptions : OptionsBase<TriggerOptions, OptionCap::TextControl>
    {
        SString _SelectedLabel = {};
        SString _Placeholder = {};
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;
        u8 _ShowChevron : 1 = true;
        u8 _Clearable : 1 = false;

        TriggerOptions& SelectedLabel(SString l)
        {
            _SelectedLabel = l;
            return *this;
        }
        TriggerOptions& Placeholder(SString p)
        {
            _Placeholder = p;
            return *this;
        }
        TriggerOptions& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        TriggerOptions& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
        TriggerOptions& ShowChevron(bool v = true)
        {
            _ShowChevron = v;
            return *this;
        }
        TriggerOptions& Clearable(bool v = true)
        {
            _Clearable = v;
            return *this;
        }
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        const SChar* _SearchPlaceholder = nullptr;
        u8 _Searchable : 1 = false;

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
    };

    Element& BeginTrigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options = {});
    ElementResult EndTrigger(State* state);
    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options = {});

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Result End(State* state);

    bool AcceptsContent(const State* state);

    Element& BeginItem(State* state, i64 row, const ElementOptions& options = {});
    ElementResult EndItem(State* state);
    ElementResult BuildItem(State* state, i64 row, SString label);
}
