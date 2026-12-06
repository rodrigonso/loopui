#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/components/internal/type_ahead.h"

namespace UI::ComboBox
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    i64 SelectedIndex(const State* state);
    void SetSelectedIndex(State* state, i64 index);
    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 CursorIndex(const State* state);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("comboBox");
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
        TypeAhead::LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
    };

    struct TriggerOptions : OptionsBase<TriggerOptions, OptionCap::TextControl>
    {
        SString _SelectedLabel = {};
        FieldStyle _Style = FieldStyle::Outlined;
        u8 _ShowChevron : 1 = true;

        TriggerOptions& SelectedLabel(SString l)
        {
            _SelectedLabel = l;
            return *this;
        }
        TriggerOptions& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        TriggerOptions& ShowChevron(bool v = true)
        {
            _ShowChevron = v;
            return *this;
        }
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;

        Options& Anchor(Overlay::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
    };

    ElementResult Trigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options = {});

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Result End(State* state);

    bool AcceptsContent(const State* state);

    Element& BeginItem(State* state, i64 index, const ElementOptions& options = {});
    ElementResult EndItem(State* state);
    void Item(State* state, i64 index, SString label);
}
