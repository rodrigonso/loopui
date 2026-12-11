#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/text_input.h"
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
        TextInput::State* Search = nullptr;
        i64 SelectedIndex = -1;

        Element* _FrameTriggerBox = nullptr;
        SString _FrameSelectedLabel = {};
        SString _FrameSearchText = {};
        Params _FrameParams = {};
        Result _FrameResult = {};
        ValidationState _FrameStatus = ValidationState::None;
        ComponentSize _FrameSize = ComponentSize::Medium;
        f32 _FrameRowHeight = 0.0f;
        i64* _FrameFiltered = nullptr;
        i64 _FrameFilteredCount = 0;
        i64 _FrameFirstVisibleRow = 0;
        i64 _FrameLastVisibleRow = -1;
        i64 _FrameCursorIndex = -1;
        u32 _TriggerFrame = 0;
        u8 _FrameListViewStarted : 1 = false;
        u8 _FrameItemClicked : 1 = false;
        u8 _FrameSearchActive : 1 = false;
        u8 _FrameSearchSubmitted : 1 = false;
    };

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::ComboBox::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->List = ListView::MakeState();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        Overlay::Reset(&state->Core);
        ListView::ReleaseState(state->List);
        if (state->Search) TextInput::ReleaseState(state->Search);
        g_statePool.Free(state);
    }

    namespace
    {
        u64 RowKey(i64 index) { return index >= 0 ? (u64)index + 1 : ListView::InvalidRowKey; }

        bool ContainsIgnoreCase(SString haystack, SString needle)
        {
            const u32 nLen = SString_IsEmpty(needle) ? 0 : SString_Length(needle);
            if (nLen == 0) return true;
            const u32 hLen = SString_IsEmpty(haystack) ? 0 : SString_Length(haystack);
            if (nLen > hLen) return false;
            const SChar* h = SString_Cstr(haystack);
            const SChar* n = SString_Cstr(needle);
            for (u32 i = 0; i <= hLen - nLen; i++)
            {
                u32 j = 0;
                while (j < nLen && SChar_ToLowerAscii(h[i + j]) == SChar_ToLowerAscii(n[j])) j++;
                if (j == nLen) return true;
            }
            return false;
        }

        void CommitSelection(State* state, Result& result)
        {
            i64 cursor = ListView::CursorIndex(state->List);
            if (cursor < 0 && state->_FrameSearchActive && state->_FrameFilteredCount > 0) cursor = 0;
            const i64 rowCount = state->_FrameSearchActive ? state->_FrameFilteredCount : state->_FrameParams.ItemCount;
            if (cursor >= 0 && cursor < rowCount)
            {
                const i64 realIndex = ItemIndex(state, cursor);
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
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        ListView::SetCursorKey(state->List, RowKey(max(state->SelectedIndex, 0LL)));
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
        if (state->Search) TextInput::Clear(state->Search);
    }

    i64 FirstVisibleRow(const State* state) { return state ? state->_FrameFirstVisibleRow : 0; }

    i64 LastVisibleRow(const State* state) { return state ? state->_FrameLastVisibleRow : -1; }

    i64 CursorIndex(const State* state) { return state ? state->_FrameCursorIndex : -1; }

    i64 ItemIndex(const State* state, i64 row)
    {
        if (!state || row < 0) return -1;
        if (state->_FrameSearchActive)
        {
            return (state->_FrameFiltered && row < state->_FrameFilteredCount) ? state->_FrameFiltered[row] : -1;
        }
        return row < state->_FrameParams.ItemCount ? row : -1;
    }

    i64 FilteredCount(const State* state)
    {
        if (!state) return 0;
        return state->_FrameSearchActive ? state->_FrameFilteredCount : state->_FrameParams.ItemCount;
    }

    SString SearchText(const State* state) { return state && state->Search ? TextInput::Text(state->Search) : SString{}; }

    void ClearSearch(State* state)
    {
        if (state && state->Search) TextInput::Clear(state->Search);
    }

    ElementResult Trigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options)
    {
        state->_TriggerFrame = GetCurrentFrame();
        state->_FrameTriggerBox = nullptr;
        state->_FrameParams = params;
        state->_FrameSelectedLabel = CopyFrameString(options._SelectedLabel);
        state->_FrameSearchText = {};
        state->_FrameResult = {};
        state->_FrameResult.SelectedIndex = state->SelectedIndex;
        state->_FrameStatus = options._Status;
        state->_FrameSize = EffectiveComponentSize(options._Size);
        state->_FrameRowHeight = ListView::DefaultRowHeight(state->_FrameSize);
        state->_FrameFiltered = nullptr;
        state->_FrameFilteredCount = params.ItemCount;
        state->_FrameListViewStarted = false;
        state->_FrameItemClicked = false;
        state->_FrameSearchActive = false;
        state->_FrameSearchSubmitted = false;
        state->_FrameFirstVisibleRow = 0;
        state->_FrameLastVisibleRow = -1;
        state->_FrameCursorIndex = -1;

        const bool disabled = options.Behavior.Disabled.Or(false);
        const ButtonOptions btnOpts = PickerCore::TriggerOptions(options, state->_FrameSize, options._Style, SizeFit(), options._Status);
        Element& triggerElement = BeginButton<Result>(id, btnOpts);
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
        if (options._Clearable && !disabled && state->SelectedIndex >= 0)
        {
            clearClicked = IconButton(S("__clear"), IconId::Clear,
                ButtonOptions{}
                    .Ghost()
                    .Padding(Padding(0))
                    .FontSize(fontSize)
                    .FontColor(Chrome::FieldAffixColor())
                    .KeyboardFocusable(false))
                               .Activated();
        }
        if (options._ShowChevron) PickerCore::TrailingIcon(IconId::ChevronDown, fontSize);
        ElementResult trigger = EndButton();
        state->_FrameTriggerBox = trigger.Box;

        if (!disabled && (clearClicked || PickerCore::TakeClear(trigger, !options._Clearable, state->SelectedIndex >= 0)))
        {
            state->SelectedIndex = -1;
            state->_FrameSelectedLabel = {};
            state->_FrameResult.SelectedIndex = -1;
            state->_FrameResult.SelectionChanged = true;
            state->_FrameResult.Cleared = true;
            Close(state);
        }
        else
        {
            if (PickerCore::TakeToggle(trigger, &state->Core, disabled) == PickerCore::Toggle::Opened) Open(state);

            if (!Overlay::IsShowing(&state->Core) && trigger.Navigate.Valid && trigger.Navigate.DeltaY != 0)
            {
                Open(state);
                i64 startCursor = state->SelectedIndex >= 0
                                      ? state->SelectedIndex
                                      : (trigger.Navigate.DeltaY > 0 ? 0 : (params.ItemCount > 0 ? params.ItemCount - 1 : 0));
                ListView::SetCursorKey(state->List, RowKey(startCursor));
            }
        }

        triggerElement.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->_FrameSelectedLabel,
            state->_FrameStatus, state->_FrameSearchText };
        return trigger;
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);

        // Without a Trigger this frame, what an earlier one left points into that frame's memory,
        // so the flyout closes and builds with nothing in it.
        if (state->_TriggerFrame != GetCurrentFrame())
        {
            state->_FrameTriggerBox = nullptr;
            state->_FrameSelectedLabel = {};
            state->_FrameSearchText = {};
            state->_FrameParams = {};
            state->_FrameResult = {};
            state->_FrameResult.SelectedIndex = state->SelectedIndex;
            state->_FrameFiltered = nullptr;
            state->_FrameFilteredCount = 0;
            state->_FrameListViewStarted = false;
            state->_FrameItemClicked = false;
            state->_FrameSearchActive = false;
            state->_FrameSearchSubmitted = false;
            Close(state);
        }

        const Params& params = state->_FrameParams;
        const bool searchable = options._Searchable && params.LabelAt != nullptr;

        Overlay::FlyoutParams coreParams = PickerCore::FlyoutParams(state->_FrameTriggerBox, options._Anchor);
        const Rect32 screenAnchor = coreParams.AnchorRect;

        u16 flyoutW = (u16)max(1, screenAnchor.Right - screenAnchor.Left);

        i64 visibleRows = params.ItemCount < (i64)params.PopupMaxRows ? params.ItemCount : (i64)params.PopupMaxRows;
        if (searchable && visibleRows < 1) visibleRows = 1;
        i32 listInset = 2 * (i32)CollectionSurfaceInset(state->_FrameSize);

        ElementOptions defaults = Overlay::SurfaceDefaults(state->_FrameSize).Column().Padding(Padding(0));

        Overlay::FlyoutOptions flyoutOptions = MergeElementOptions(options, defaults);

        Edges surfaceBorder = flyoutOptions.Layout.Border.Or(Border(0));
        Edges surfacePadding = flyoutOptions.Layout.Padding.Or(Padding(0));
        i32 surfaceFrame = (i32)surfaceBorder.Top + (i32)surfaceBorder.Bottom + (i32)surfacePadding.Top + (i32)surfacePadding.Bottom;
        i32 searchHeight = searchable ? (i32)ControlMinHeight(state->_FrameSize).Value + 1 : 0;
        i32 desiredH = max(1, (i32)(visibleRows * state->_FrameRowHeight) + listInset + surfaceFrame + searchHeight);

        coreParams.Width = flyoutW;
        coreParams.MinWidth = Overlay::DefaultMinWidth();
        coreParams.Height = (u16)min(desiredH, (i32)UINT16_MAX);

        // Flyouts reparent to the tree root, so this id must be unique across every combo box on
        // screen. The nested list inherits the distinction.
        Element& flyout = Overlay::BeginFlyout(id, &state->Core, coreParams, flyoutOptions, ElementTypeOf<Result>);
        flyout.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->_FrameSelectedLabel,
            state->_FrameStatus, state->_FrameSearchText };
        if (!Overlay::AcceptsContent(&state->Core)) return flyout;

        i64 displayCount = params.ItemCount;
        if (searchable)
        {
            if (!state->Search) state->Search = TextInput::MakeState(128);
            if (Overlay::IsFreshOpen(&state->Core)) TextInput::RequestFocus(state->Search, false);

            BeginContainer(S("__cb_search_bar"),
                ElementOptions{}
                    .Width(SizeFill())
                    .Height(SizeFit())
                    .Border(Border(0, 0, 1, 0))
                    .BorderColor(Theme::GetColor(Theme::ColorToken::Border)));
            const TextInput::Result searchRes = TextInput::Build(S("__cb_search"), state->Search,
                TextInput::Options{}
                    .Bare()
                    .Size(state->_FrameSize)
                    .LeadingIcon(IconId::Search)
                    .Clearable()
                    .Placeholder(options._SearchPlaceholder ? options._SearchPlaceholder : S("Search...")));
            EndContainer();

            const SString query = TextInput::Text(state->Search);
            state->_FrameSearchText = CopyFrameString(query);
            state->_FrameSearchActive = true;

            i64 matchCount = 0;
            i64* filtered = params.ItemCount > 0 ? SArena_PushArray<i64>(GetArena(), (u64)params.ItemCount) : nullptr;
            for (i64 i = 0; i < params.ItemCount; i++)
            {
                if (ContainsIgnoreCase(params.LabelAt(i, params.LabelContext), query))
                {
                    filtered[matchCount++] = i;
                }
            }
            state->_FrameFiltered = filtered;
            state->_FrameFilteredCount = matchCount;
            displayCount = matchCount;

            if (searchRes.Cancelled) Close(state);
            if (searchRes.Changed && matchCount > 0) ListView::SetCursorKey(state->List, RowKey(0));
            if (searchRes.Navigate.Valid && searchRes.Navigate.DeltaY != 0 && matchCount > 0)
            {
                const i64 cur = ListView::CursorIndex(state->List);
                const i64 next = clamp(cur < 0 ? 0 : cur + searchRes.Navigate.DeltaY, 0LL, matchCount - 1);
                ListView::SetCursorKey(state->List, RowKey(next));
            }
            if (searchRes.Submitted && matchCount > 0) state->_FrameSearchSubmitted = true;

            if (matchCount == 0)
            {
                BeginContainer(S("__cb_empty"),
                    ElementOptions{}.Width(SizeFill()).Height(SizeFill()).AlignItems(AlignItems::Center).JustifyContent(JustifyContent::Center));
                Text(S("__label"), SString_Literal(GetArena(), S("No matches")),
                    TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)).TextWrap(TextWrap::NoWrap));
                EndContainer();
                state->_FrameFirstVisibleRow = 0;
                state->_FrameLastVisibleRow = -1;
                return flyout;
            }
        }

        ListView::Begin(S("__cb_list"), state->List,
            ListView::Params{ .Rows = { .Count = displayCount, .UniformRowHeight = state->_FrameRowHeight },
                .LabelAt = searchable ? nullptr : params.LabelAt,
                .LabelContext = searchable ? nullptr : params.LabelContext,
                .RevealCursor = Overlay::IsFreshOpen(&state->Core) },
            ListView::Options{}
                .Width(SizeFill())
                .Height(SizeFill())
                .FlexGrow(1)
                .Border(Border(0))
                .BackgroundColor(Color{})
                .BorderRadius(BorderRadius(0))
                .Size(state->_FrameSize));

        if (!searchable && Overlay::IsFreshOpen(&state->Core))
        {
            SetKeyboardFocus(GetCurrentParent()->ID, KeyboardFocusState::Active);
        }

        state->_FrameListViewStarted = true;
        state->_FrameFirstVisibleRow = ListView::FirstVisibleRow(state->List);
        state->_FrameLastVisibleRow = ListView::LastVisibleRow(state->List);
        state->_FrameCursorIndex = ListView::CursorIndex(state->List);

        return flyout;
    }

    Result End(State* state)
    {
        Result& result = state->_FrameResult;

        if (state->_FrameListViewStarted)
        {
            ListView::Result listResult = ListView::End(state->List);

            if (state->_FrameItemClicked || state->_FrameSearchSubmitted || listResult.ActivatedIndex >= 0)
            {
                CommitSelection(state, result);
            }
            if (listResult.Cancelled) Close(state);
        }

        Overlay::FlyoutResult coreResult = Overlay::EndFlyout(&state->Core);
        static_cast<ElementResult&>(result) = coreResult;
        result.Closed = coreResult.Closed;
        const i64 count = state->_FrameSearchActive ? state->_FrameFilteredCount : state->_FrameParams.ItemCount;
        result.Box->DataAs<Result>() = { state->SelectedIndex, count, IsOpen(state), state->_FrameSelectedLabel,
            state->_FrameStatus, state->_FrameSearchText };
        if (state->_FrameTriggerBox)
        {
            auto& td = state->_FrameTriggerBox->DataAs<Result>();
            td.SelectedIndex = state->SelectedIndex;
            td.Expanded = IsOpen(state);
            td.SearchText = state->_FrameSearchText;
        }
        return result;
    }

    bool AcceptsContent(const State* state) { return state && state->_FrameListViewStarted; }

    Element& BeginItem(State* state, i64 index, const ElementOptions& options)
    {
        if (!state->_FrameListViewStarted)
        {
            return BeginContainer(S("__item"), (u64)index, ElementOptions{}.Width(SizePixels(0)).Height(SizePixels(0)));
        }

        ElementOptions merged = MergeElementOptions(options, ElementOptions{}.Gap(CollectionItemGap()));
        return ListView::BeginRow(state->List, merged);
    }

    ElementResult EndItem(State* state)
    {
        if (!state->_FrameListViewStarted)
        {
            return EndContainer();
        }

        ElementResult result = ListView::EndRow(state->List);
        if (result.Activated()) state->_FrameItemClicked = true;
        return result;
    }

    void Item(State* state, i64 index, SString label)
    {
        if (!AcceptsContent(state)) return;
        BeginItem(state, index);
        Text(S("__label"), label, TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::Text)).TextWrap(TextWrap::NoWrap));
        EndItem(state);
    }
}
