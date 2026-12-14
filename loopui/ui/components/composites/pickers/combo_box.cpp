#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"

namespace UI::ComboBox
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("selectedIndex"), Json::MakeNumber((f64)data.SelectedIndex));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("selectedLabel"), CaptureString(arena, data.SelectedLabel));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("searchText"), CaptureString(arena, data.SearchText));
        return value;
    }

    struct State
    {
        Overlay::FlyoutState Core = {};
        ListView::State* List = nullptr;
        PickerCore::SearchField Search;
        i64 SelectedIndex = -1;
        PickerCore::FrameSlot<struct BuildFrame> Scope;
    };

    struct BuildFrame : PickerCore::ScopeFrame
    {
        Params Items = {};
        Result Outcome = {};
        SString SelectedLabel = {};
        SString SearchText = {};
        PickerCore::ListRows Rows = {};
        ValidationState Status = ValidationState::None;
        i64 CursorIndex = -1;
        u8 ItemClicked : 1 = false;
        u8 SearchSubmitted : 1 = false;
        u8 Disabled : 1 = false;
        u8 Clearable : 1 = false;
        u8 ShowChevron : 1 = false;
    };

    namespace
    {
        void DestroyState(State* state)
        {
            Overlay::Reset(&state->Core);
            ListView::ReleaseState(state->List);
            state->Search.Release();
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::ComboBox::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->List = ListView::MakeState();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    namespace
    {
        void CommitSelection(State* state, BuildFrame& frame)
        {
            Result& result = frame.Outcome;
            i64 cursor = ListView::CursorIndex(state->List);
            if (cursor < 0 && frame.SearchSubmitted) cursor = 0;
            const i64 realIndex = frame.Rows.ItemIndex(cursor);
            if (realIndex >= 0)
            {
                state->SelectedIndex = realIndex;
                result.SelectedIndex = realIndex;
                result.SelectionChanged = true;
                Close(state);
            }
        }
    }

    i64 SelectedIndex(const State* state) { return state ? state->SelectedIndex : -1; }

    void SetSelectedIndex(State* state, i64 index)
    {
        if (state) state->SelectedIndex = index;
    }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (state) PickerCore::OpenList(&state->Core, state->List, state->SelectedIndex);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
        state->Search.Reset();
    }

    i64 FirstVisibleRow(const State* state) { return state ? state->Scope.FirstVisibleRow() : 0; }

    i64 LastVisibleRow(const State* state) { return state ? state->Scope.LastVisibleRow() : 0; }

    i64 CursorIndex(const State* state)
    {
        const BuildFrame* frame = state ? state->Scope.Current() : nullptr;
        return frame ? frame->CursorIndex : -1;
    }

    i64 ItemIndex(const State* state, i64 row)
    {
        const BuildFrame* frame = state ? state->Scope.Current() : nullptr;
        return frame ? frame->Rows.ItemIndex(row) : -1;
    }

    i64 FilteredCount(const State* state)
    {
        const BuildFrame* frame = state ? state->Scope.Current() : nullptr;
        return frame ? frame->Rows.Count : 0;
    }

    SString SearchText(const State* state) { return state ? state->Search.Text() : SString{}; }

    void ClearSearch(State* state)
    {
        if (state) state->Search.Clear();
    }

    Element& BeginTrigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options)
    {
        S_FAIL_IF(!id || !state);
        BuildFrame& frame = state->Scope.BeginTrigger();
        frame.Items = params;
        frame.SelectedLabel = CopyFrameString(options._SelectedLabel);
        frame.Outcome.SelectedIndex = state->SelectedIndex;
        frame.Status = options._Status;
        frame.Size = EffectiveComponentSize(options._Size);
        frame.RowHeight = ListView::DefaultRowHeight(frame.Size);
        frame.Rows.Count = params.ItemCount;
        frame.Disabled = options.Behavior.Disabled.Or(false);
        frame.Clearable = options._Clearable;
        frame.ShowChevron = options._ShowChevron;
        frame.Trigger = &PickerCore::BeginTrigger<Result>(id, options, frame.Size, options._Style, SizeFit(), options._Status);
        return *frame.Trigger;
    }

    ElementResult EndTrigger(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndTrigger();
        const bool disabled = frame.Disabled;
        const bool clearClicked = PickerCore::EndTriggerAffixes(frame.Clearable && !disabled && state->SelectedIndex >= 0,
            frame.ShowChevron ? IconId::ChevronDown : IconId{});
        const ElementResult trigger = Button::End<Result>();
        frame.TriggerBox = trigger.Box;

        if (!disabled && (clearClicked || PickerCore::TakeClear(trigger, !frame.Clearable, state->SelectedIndex >= 0)))
        {
            state->SelectedIndex = -1;
            frame.SelectedLabel = {};
            frame.Outcome.SelectedIndex = -1;
            frame.Outcome.SelectionChanged = true;
            frame.Outcome.Cleared = true;
            Close(state);
        }
        else
        {
            PickerCore::HandleListTrigger(trigger, &state->Core, state->List, disabled, frame.Items.ItemCount, state->SelectedIndex);
        }

        frame.Trigger->DataAs<Result>() = { state->SelectedIndex, frame.Items.ItemCount, IsOpen(state), frame.SelectedLabel,
            frame.Status, frame.SearchText };
        return trigger;
    }

    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options)
    {
        BeginTrigger(id, state, params, options);
        PickerCore::ValueLabel(state->Scope.Frame->SelectedLabel, options._Placeholder);
        return EndTrigger(state);
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id || !state);

        // Without a Trigger this frame, what an earlier one left points into that frame's memory,
        // so the flyout closes and builds with nothing in it.
        if (!state->Scope.Current())
        {
            state->Scope.Push().Outcome.SelectedIndex = state->SelectedIndex;
            Close(state);
        }
        BuildFrame& frame = state->Scope.BeginPopup();
        const Params& params = frame.Items;
        const bool searchable = options._Searchable && params.LabelAt != nullptr;

        const ElementOptions defaults = Overlay::SurfaceDefaults(frame.Size).Column().Padding(Padding(0));
        const Overlay::FlyoutOptions flyoutOptions = MergeElementOptions(options, defaults);
        const auto coreParams = PickerCore::ListFlyoutParams(frame.TriggerBox, options._Anchor, flyoutOptions, frame.Size,
            { params.ItemCount, params.PopupMaxRows, frame.RowHeight, searchable });

        // Flyouts reparent to the tree root, so this id must be unique across every combo box on
        // screen. The nested list inherits the distinction.
        Element& flyout = Overlay::BeginFlyout(id, &state->Core, coreParams, flyoutOptions, ElementTypeOf<Result>);
        flyout.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), frame.SelectedLabel, frame.Status, frame.SearchText };
        if (!Overlay::AcceptsContent(&state->Core)) return flyout;

        const bool suppressFocusRing = options.Behavior.SuppressKeyboardFocusRing.Or(true);
        PickerCore::SearchResult search = {};
        if (searchable)
        {
            search = state->Search.Build(S("__cb_search"), state->Core, frame.Size, options._SearchPlaceholder, suppressFocusRing);
            frame.SearchText = search.Query;
            frame.Rows = PickerCore::FilterRows(params.ItemCount, params.LabelAt, params.LabelContext, search.Query);
            if (search.Cancelled) Close(state);
            if (frame.Rows.Count == 0)
            {
                PickerCore::NoMatches(S("__cb_empty"), false);
                return flyout;
            }
            frame.SearchSubmitted = search.Submitted;
        }

        PickerCore::BeginList(S("__cb_list"), state->List, state->Core, search,
            { frame.Rows.Count, frame.RowHeight, frame.Size, params.LabelAt, params.LabelContext, searchable, suppressFocusRing });
        frame.ListStarted = true;
        frame.FirstVisibleRow = ListView::FirstVisibleRow(state->List);
        frame.LastVisibleRow = ListView::LastVisibleRow(state->List);
        frame.CursorIndex = ListView::CursorIndex(state->List);
        return flyout;
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndPopup();
        Result& result = frame.Outcome;

        if (frame.ListStarted)
        {
            frame.ListStarted = false;
            const ListView::Result listResult = ListView::End(state->List);
            if (frame.ItemClicked || frame.SearchSubmitted || listResult.ActivatedIndex >= 0) CommitSelection(state, frame);
            if (listResult.Cancelled) Close(state);
        }

        Overlay::FlyoutResult coreResult = PickerCore::EndListFlyout(&state->Core, state->Search);
        static_cast<ElementResult&>(result) = coreResult;
        result.Closed = coreResult.Closed;
        result.Box->DataAs<Result>() = { state->SelectedIndex, frame.Rows.Count, IsOpen(state), frame.SelectedLabel, frame.Status, frame.SearchText };
        if (frame.TriggerBox)
        {
            auto& td = frame.TriggerBox->DataAs<Result>();
            td.SelectedIndex = state->SelectedIndex;
            td.Expanded = IsOpen(state);
            td.SearchText = frame.SearchText;
        }
        return result;
    }

    bool AcceptsContent(const State* state) { return state && state->Scope.AcceptsContent(); }

    Element& BeginItem(State* state, i64 row, const ElementOptions& options)
    {
        S_FAIL_IF(!state);
        state->Scope.BeginItem();
        return ListView::BeginRow(state->List, row, MergeElementOptions(options, ElementOptions{}.Gap(CollectionItemGap())));
    }

    ElementResult EndItem(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndItem();
        const ElementResult result = ListView::EndRow(state->List);
        if (result.Activated()) frame.ItemClicked = true;
        return result;
    }

    ElementResult BuildItem(State* state, i64 row, SString label)
    {
        if (!AcceptsContent(state)) return {};
        BeginItem(state, row);
        Text(S("__label"), label, TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::NoWrap));
        return EndItem(state);
    }
}
