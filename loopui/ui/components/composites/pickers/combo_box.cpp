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

        // Row mapping and visible range remain queryable after End, until the next trigger.
        struct BuildFrame
        {
            Element* TriggerBox = nullptr;
            SString SelectedLabel = {};
            SString SearchText = {};
            Params Items = {};
            Result Outcome = {};
            ValidationState Status = ValidationState::None;
            ComponentSize Size = ComponentSize::Medium;
            f32 RowHeight = 0.0f;
            PickerCore::ListRows Rows = {};
            i64 FirstVisibleRow = 0;
            i64 LastVisibleRow = -1;
            i64 CursorIndex = -1;
            u32 TriggerFrame = 0;
            u8 ListViewStarted : 1 = false;
            u8 ItemOpen : 1 = false;
            u8 ItemClicked : 1 = false;
            u8 SearchSubmitted : 1 = false;
        } Frame;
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
        void CommitSelection(State* state, Result& result)
        {
            i64 cursor = ListView::CursorIndex(state->List);
            if (cursor < 0 && state->Frame.SearchSubmitted) cursor = 0;
            const i64 realIndex = ItemIndex(state, cursor);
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

    i64 FirstVisibleRow(const State* state) { return state ? state->Frame.FirstVisibleRow : 0; }

    i64 LastVisibleRow(const State* state) { return state ? state->Frame.LastVisibleRow : -1; }

    i64 CursorIndex(const State* state) { return state ? state->Frame.CursorIndex : -1; }

    i64 ItemIndex(const State* state, i64 row)
    {
        return state ? state->Frame.Rows.ItemIndex(row) : -1;
    }

    i64 FilteredCount(const State* state) { return state ? state->Frame.Rows.Count : 0; }

    SString SearchText(const State* state) { return state ? state->Search.Text() : SString{}; }

    void ClearSearch(State* state)
    {
        if (state) state->Search.Clear();
    }

    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options)
    {
        state->Frame = {};
        state->Frame.TriggerFrame = GetCurrentFrame();
        state->Frame.Items = params;
        state->Frame.SelectedLabel = CopyFrameString(options._SelectedLabel);
        state->Frame.Outcome.SelectedIndex = state->SelectedIndex;
        state->Frame.Status = options._Status;
        state->Frame.Size = EffectiveComponentSize(options._Size);
        state->Frame.RowHeight = ListView::DefaultRowHeight(state->Frame.Size);
        state->Frame.Rows.Count = params.ItemCount;

        const bool disabled = options.Behavior.Disabled.Or(false);
        const Button::Options btnOpts = PickerCore::TriggerOptions(options, state->Frame.Size, options._Style, SizeFit(), options._Status);
        Element& triggerElement = Button::Begin<Result>(id, btnOpts);
        const u16 fontSize = PickerCore::FontSize(btnOpts);
        if (SString_IsEmpty(options._SelectedLabel) && !SString_IsEmpty(options._Placeholder))
        {
            PickerCore::Placeholder(options._Placeholder, fontSize);
        }
        else
        {
            PickerCore::Label(options._SelectedLabel, fontSize, PickerCore::TextColor(btnOpts, triggerElement), btnOpts);
        }
        bool clearClicked = false;
        if (options._Clearable && !disabled && state->SelectedIndex >= 0) clearClicked = PickerCore::ClearButton(fontSize);
        if (options._ShowChevron) PickerCore::TrailingIcon(IconId::ChevronDown, fontSize);
        ElementResult trigger = Button::End();
        state->Frame.TriggerBox = trigger.Box;

        if (!disabled && (clearClicked || PickerCore::TakeClear(trigger, !options._Clearable, state->SelectedIndex >= 0)))
        {
            state->SelectedIndex = -1;
            state->Frame.SelectedLabel = {};
            state->Frame.Outcome.SelectedIndex = -1;
            state->Frame.Outcome.SelectionChanged = true;
            state->Frame.Outcome.Cleared = true;
            Close(state);
        }
        else
        {
            PickerCore::HandleListTrigger(trigger, &state->Core, state->List, disabled, params.ItemCount, state->SelectedIndex);
        }

        triggerElement.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->Frame.SelectedLabel,
            state->Frame.Status, state->Frame.SearchText };
        return trigger;
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);

        // Without a Trigger this frame, what an earlier one left points into that frame's memory,
        // so the flyout closes and builds with nothing in it.
        if (state->Frame.TriggerFrame != GetCurrentFrame())
        {
            state->Frame = {};
            state->Frame.Outcome.SelectedIndex = state->SelectedIndex;
            Close(state);
        }

        const Params& params = state->Frame.Items;
        const bool searchable = options._Searchable && params.LabelAt != nullptr;

        const ElementOptions defaults = Overlay::SurfaceDefaults(state->Frame.Size).Column().Padding(Padding(0));
        const Overlay::FlyoutOptions flyoutOptions = MergeElementOptions(options, defaults);
        const auto coreParams = PickerCore::ListFlyoutParams(state->Frame.TriggerBox, options._Anchor, flyoutOptions, state->Frame.Size,
            { params.ItemCount, params.PopupMaxRows, state->Frame.RowHeight, searchable });

        // Flyouts reparent to the tree root, so this id must be unique across every combo box on
        // screen. The nested list inherits the distinction.
        Element& flyout = Overlay::BeginFlyout(id, &state->Core, coreParams, flyoutOptions, ElementTypeOf<Result>);
        flyout.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->Frame.SelectedLabel,
            state->Frame.Status, state->Frame.SearchText };
        if (!Overlay::AcceptsContent(&state->Core)) return flyout;

        const bool suppressFocusRing = options.Behavior.SuppressKeyboardFocusRing.Or(true);
        PickerCore::SearchResult search = {};
        if (searchable)
        {
            search = state->Search.Build(S("__cb_search"), state->Core, state->Frame.Size, options._SearchPlaceholder, suppressFocusRing);
            state->Frame.SearchText = search.Query;
            state->Frame.Rows = PickerCore::FilterRows(params.ItemCount, params.LabelAt, params.LabelContext, search.Query);
            if (search.Cancelled) Close(state);
            if (state->Frame.Rows.Count == 0)
            {
                PickerCore::NoMatches(S("__cb_empty"), false);
                return flyout;
            }
            state->Frame.SearchSubmitted = search.Submitted;
        }

        PickerCore::BeginList(S("__cb_list"), state->List, state->Core, search,
            { state->Frame.Rows.Count, state->Frame.RowHeight, state->Frame.Size,
                params.LabelAt, params.LabelContext, searchable, suppressFocusRing });

        state->Frame.ListViewStarted = true;
        state->Frame.FirstVisibleRow = ListView::FirstVisibleRow(state->List);
        state->Frame.LastVisibleRow = ListView::LastVisibleRow(state->List);
        state->Frame.CursorIndex = ListView::CursorIndex(state->List);

        return flyout;
    }

    Result End(State* state)
    {
        Result& result = state->Frame.Outcome;

        if (state->Frame.ListViewStarted)
        {
            S_FAIL_IF(state->Frame.ItemOpen, S("ComboBox: missing EndItem"));
            state->Frame.ListViewStarted = false;
            ListView::Result listResult = ListView::End(state->List);

            if (state->Frame.ItemClicked || state->Frame.SearchSubmitted || listResult.ActivatedIndex >= 0)
            {
                CommitSelection(state, result);
            }
            if (listResult.Cancelled) Close(state);
        }

        Overlay::FlyoutResult coreResult = PickerCore::EndListFlyout(&state->Core, state->Search);
        static_cast<ElementResult&>(result) = coreResult;
        result.Closed = coreResult.Closed;
        const i64 count = state->Frame.Rows.Count;
        result.Box->DataAs<Result>() = { state->SelectedIndex, count, IsOpen(state), state->Frame.SelectedLabel,
            state->Frame.Status, state->Frame.SearchText };
        if (state->Frame.TriggerBox)
        {
            auto& td = state->Frame.TriggerBox->DataAs<Result>();
            td.SelectedIndex = state->SelectedIndex;
            td.Expanded = IsOpen(state);
            td.SearchText = state->Frame.SearchText;
        }
        return result;
    }

    bool AcceptsContent(const State* state) { return state && state->Frame.ListViewStarted; }

    Element& BeginItem(State* state, i64 row, const ElementOptions& options)
    {
        S_FAIL_IF(!AcceptsContent(state) || state->Frame.ItemOpen, S("ComboBox: BeginItem requires an open list and no active item"));
        state->Frame.ItemOpen = true;

        ElementOptions merged = MergeElementOptions(options, ElementOptions{}.Gap(CollectionItemGap()));
        return ListView::BeginRow(state->List, row, merged);
    }

    ElementResult EndItem(State* state)
    {
        S_FAIL_IF(!state->Frame.ItemOpen, S("ComboBox: EndItem without BeginItem"));
        state->Frame.ItemOpen = false;

        ElementResult result = ListView::EndRow(state->List);
        if (result.Activated()) state->Frame.ItemClicked = true;
        return result;
    }

    void BuildItem(State* state, i64 row, SString label)
    {
        if (!AcceptsContent(state)) return;
        BeginItem(state, row);
        Text(S("__label"), label, TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::NoWrap));
        EndItem(state);
    }
}
