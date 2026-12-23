#pragma once
#include "loopui/ui/components/controls/markdown.h"

namespace UI::ChatView
{
    using KeyFn = u64 (*)(i64 rowIndex, void* context);
    using MarkdownFn = Markdown::State* (*)(i64 rowIndex, void* context);

    struct Params
    {
        i64 Count = 0;
        KeyFn KeyAt = nullptr;
        MarkdownFn MarkdownAt = nullptr;
        void* Context = nullptr;
    };

    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        Opt<u16> _RowGap = {};
        Opt<u16> _EstimatedRowHeight = {};
        u16 _PaddingTop = 0;
        u16 _PaddingBottom = 0;

        Options& RowGap(u16 gap)
        {
            _RowGap = gap;
            return *this;
        }
        Options& ContentPadding(u16 top, u16 bottom)
        {
            _PaddingTop = top;
            _PaddingBottom = bottom;
            return *this;
        }
        Options& EstimatedRowHeight(u16 height)
        {
            _EstimatedRowHeight = height;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("chatView");
        struct Data
        {
            i64 Count = 0;
            i64 FirstVisibleRow = 0;
            i64 LastVisibleRow = 0;
            bool AtEnd = false;
            bool HasSelection = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        bool AtEnd = false;
        bool NearStart = false;
    };

    struct State;
    State* MakeState();
    void ReleaseState(State* state);

    void ScrollToEnd(State* state);

    enum class RowAlignment : u8 { Start, End };
    void ScrollToRow(State* state, u64 key, RowAlignment alignment = RowAlignment::Start);
    void HoldRow(State* state, u64 key);

    bool HasSelection(State* state);
    void SelectAll(State* state);
    void ClearSelection(State* state);
    TextEditor::TextView SelectedText(State* state);
    TextEditor::TextView SelectedMarkdown(State* state);

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    bool NextRow(State* state, i64* rowIndex);
    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options = {});
    ElementResult EndRow(State* state);
    Result End(State* state);
}
