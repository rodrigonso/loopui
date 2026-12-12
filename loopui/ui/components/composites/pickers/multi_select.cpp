#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/id_table.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::MultiSelect
{
    struct State
    {
        Overlay::FlyoutState Core = {};
        ListView::State* List = nullptr;
        TextInput::State* Search = nullptr;
        FilterCore::Session SearchSession = {};
        IdTable Selected = { .Name = "multi_select" };
        SArray<i64> Order = {};
    };

    namespace
    {
        constexpr f32 c_defaultWidthEm = 16.0f;
        constexpr u16 c_maxChipWidthDesign = 140;

        u64 RowKey(i64 index) { return index >= 0 ? (u64)index + 1 : ListView::InvalidRowKey; }

        void DestroyState(State* state)
        {
            Overlay::Reset(&state->Core);
            ListView::ReleaseState(state->List);
            if (state->Search) TextInput::ReleaseState(state->Search);
            IdTableRelease(&state->Selected);
            if (state->Order.OwnedArena) SArray_ReleaseOwned(&state->Order);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::MultiSelect::State");

        void EnsureOrder(State* state)
        {
            if (!state->Order.OwnedArena) state->Order = SArray_MakeOwned<i64>(32, "multi_select_order");
        }

        SString FormatCount(SArena* arena, i64 count, const SChar* prefix, const SChar* suffix)
        {
            SChar num[24];
            u32 len = 0;
            u64 v = count >= 0 ? (u64)count : 0u;
            do
            {
                num[len++] = (SChar)(u'0' + (v % 10u));
                v /= 10u;
            } while (v > 0 && len < 24);

            SString out = SString_MakeEmpty(arena, 48);
            if (prefix) SString_InsertRange(out, SString_Length(out), prefix, (u32)SStr_Length(prefix));
            while (len > 0) SString_InsertChar(out, SString_Length(out), num[--len]);
            if (suffix) SString_InsertRange(out, SString_Length(out), suffix, (u32)SStr_Length(suffix));
            return out;
        }

        void EmitCheckIndicator(bool checked, ComponentSize size, u16 fontSize)
        {
            const CheckboxMetrics m = GetCheckboxMetrics(size, fontSize);
            const u16 radius = SquareCornerRadius((f32)m.Box);
            const Color fill = checked ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::FieldSurface();
            const Color border = checked ? fill : Chrome::EdgeColor(Chrome::Edge::Indicator);

            BeginContainer(S("__check"),
                ElementOptions{}
                    .Row()
                    .Width(SizePixels(m.Box))
                    .Height(SizePixels(m.Box))
                    .MinWidth(SizePixels(m.Box))
                    .MinHeight(SizePixels(m.Box))
                    .AlignItems(AlignItems::Center)
                    .JustifyContent(JustifyContent::Center)
                    .BackgroundColor(fill)
                    .Border(ControlBorder())
                    .BorderColor(border)
                    .BorderRadius(BorderRadius(radius))
                    .FlexShrink(0));
            if (checked)
            {
                Icon(S("__mark"), IconId::Checkmark, IconOptions{}.FontSize(m.Glyph).FontColor(Chrome::ContentOn(fill)));
            }
            EndContainer();
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("selectedCount"), Json::MakeNumber((f64)data.SelectedCount));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("searchText"), CaptureString(arena, data.SearchText));
        return value;
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->List = ListView::MakeState();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    bool IsSelected(const State* state, i64 index)
    {
        if (!state || index < 0) return false;
        return IdTableGet(&state->Selected, (u64)index + 1) != 0;
    }

    void SetSelected(State* state, i64 index, bool selected)
    {
        if (!state || index < 0) return;
        const bool was = IsSelected(state, index);
        if (was == selected) return;

        if (selected)
        {
            EnsureOrder(state);
            IdTableSet(&state->Selected, (u64)index + 1, 1);
            SArray_Push(&state->Order, index);
        }
        else
        {
            IdTableSet(&state->Selected, (u64)index + 1, 0);
            for (u32 i = 0; i < state->Order.Count; ++i)
            {
                if (state->Order.Data[i] == index)
                {
                    SArray_RemoveAt(&state->Order, i);
                    break;
                }
            }
        }
    }

    void ToggleSelected(State* state, i64 index) { SetSelected(state, index, !IsSelected(state, index)); }

    i64 SelectionCount(const State* state) { return state ? (i64)state->Order.Count : 0; }

    i64 SelectedAt(const State* state, i64 slot)
    {
        if (!state || slot < 0 || (u32)slot >= state->Order.Count) return -1;
        return state->Order.Data[slot];
    }

    void SelectAll(State* state, i64 itemCount)
    {
        if (!state || itemCount <= 0) return;
        EnsureOrder(state);
        for (i64 i = 0; i < itemCount; ++i) SetSelected(state, i, true);
    }

    void ClearSelection(State* state)
    {
        if (!state) return;
        IdTableClear(&state->Selected);
        if (state->Order.Data) SArray_Clear(&state->Order);
    }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        ListView::SetCursorKey(state->List, RowKey(0));
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
        state->SearchSession = {};
        if (state->Search) TextInput::Clear(state->Search);
    }

    SString SearchText(const State* state) { return state && state->Search ? TextInput::Text(state->Search) : SString{}; }

    void ClearSearch(State* state)
    {
        if (state && state->Search) TextInput::Clear(state->Search);
    }

    Result Build(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(!id || !id[0]);
        S_FAIL_IF(!state);

        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const f32 rowHeight = ListView::DefaultRowHeight(size);

        i64 removedChipIndex = -1;
        bool clearClicked = false;

        ButtonOptions btnOpts = PickerCore::TriggerOptions(options, size, options._Style, SizePixels(Em(c_defaultWidthEm)), options._Status);
        if (!options.Layout.Padding.Set && options._MaxVisibleChips > 0)
        {
            const ComponentMetrics metrics = GetComponentMetrics(size);
            const u16 chipH = ChipHeight(ComponentSize::Small);
            const f32 inner = ComputeControlHeightNoBorder(size);
            const u16 padV = inner > (f32)chipH ? (u16)((inner - (f32)chipH) / 2.0f) : (u16)0;
            btnOpts.Layout.Padding = Padding(padV, metrics.Insets.Right, padV, metrics.Insets.Left);
        }
        Element& triggerElement = BeginButton<Result>(id, btnOpts);
        const u16 fontSize = PickerCore::FontSize(btnOpts);

        const i64 selectedCount = SelectionCount(state);
        if (selectedCount == 0)
        {
            if (!SString_IsEmpty(options._Placeholder))
            {
                PickerCore::Placeholder(options._Placeholder, fontSize);
            }
            else
            {
                PickerCore::Label({}, fontSize, PickerCore::TextColor(btnOpts, triggerElement), btnOpts);
            }
        }
        else if (params.LabelAt && options._MaxVisibleChips > 0)
        {
            BeginContainer(S("__chips"),
                ElementOptions{}
                    .Row()
                    .Width(SizeFill())
                    .FlexGrow(1)
                    .Height(SizeFit())
                    .AlignItems(AlignItems::Center)
                    .Gap(Sp(Theme::Spacing::XS))
                    .Overflow(Overflow::Hidden));

            const i64 showCount = selectedCount < (i64)options._MaxVisibleChips ? selectedCount : (i64)options._MaxVisibleChips;
            ChipOptions chipOpts = ChipOptions{}
                                       .Size(ComponentSize::Small)
                                       .Removable(!disabled)
                                       .Clickable(false)
                                       .Hoverable(false)
                                       .KeyboardFocusable(false)
                                       .FlexShrink(1)
                                       .MinWidth(SizePixels(0))
                                       .MaxWidth(SizePixels(Sp(c_maxChipWidthDesign)));
            if (options.Text.FontSize) chipOpts.FontSize(options.Text.FontSize.Value);
            if (options.Text.FontColor) chipOpts.FontColor(options.Text.FontColor.Value);

            for (i64 s = 0; s < showCount; ++s)
            {
                const i64 itemIdx = SelectedAt(state, s);
                if (itemIdx < 0 || itemIdx >= params.ItemCount) continue;
                const SString label = CopyFrameString(params.LabelAt(itemIdx, params.LabelContext));
                const ChipResult chip = Chip(KeyedID(S("__chip"), (u64)itemIdx), label, chipOpts);
                if (chip.Removed && removedChipIndex < 0) removedChipIndex = itemIdx;
            }
            EndContainer();

            if (selectedCount > showCount)
            {
                Badge(S("__more"), FormatCount(GetArena(), selectedCount - showCount, S("+"), nullptr),
                    BadgeOptions{}.Neutral().Size(ComponentSize::Small).FlexShrink(0));
            }
        }
        else
        {
            PickerCore::Label(FormatCount(GetArena(), selectedCount, nullptr, S(" selected")), fontSize,
                PickerCore::TextColor(btnOpts, triggerElement), btnOpts);
        }

        if (options._Clearable && !disabled && selectedCount > 0) clearClicked = PickerCore::ClearButton(fontSize);
        if (options._ShowChevron) PickerCore::TrailingIcon(IconId::ChevronDown, fontSize);
        const ElementResult triggerResult = EndButton();

        Result result = {};
        result.SelectedCount = SelectionCount(state);

        if (!disabled && removedChipIndex >= 0)
        {
            SetSelected(state, removedChipIndex, false);
            result.SelectionChanged = true;
            result.ToggledIndex = removedChipIndex;
            result.ToggledSelected = false;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }
        else if (!disabled && (clearClicked || PickerCore::TakeClear(triggerResult, !options._Clearable, selectedCount > 0)))
        {
            ClearSelection(state);
            result.SelectionChanged = true;
            result.Cleared = true;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }
        else
        {
            if (PickerCore::TakeToggle(triggerResult, &state->Core, disabled) == PickerCore::Toggle::Opened) Open(state);

            if (!Overlay::IsShowing(&state->Core) && !disabled && triggerResult.Navigate.Valid && triggerResult.Navigate.DeltaY != 0)
            {
                Open(state);
                const i64 startCursor = triggerResult.Navigate.DeltaY > 0 ? 0 : (params.ItemCount > 0 ? params.ItemCount - 1 : 0);
                ListView::SetCursorKey(state->List, RowKey(startCursor));
            }
        }

        const bool searchable = options._Searchable && params.LabelAt != nullptr;
        const bool showActions = options._ShowSelectAll && params.ItemCount > 0;

        Overlay::FlyoutParams coreParams = PickerCore::FlyoutParams(triggerResult, options._Anchor);
        const Rect32 screenAnchor = coreParams.AnchorRect;
        const u16 flyoutW = (u16)max(1, screenAnchor.Right - screenAnchor.Left);

        i64 visibleRows = params.ItemCount < (i64)params.PopupMaxRows ? params.ItemCount : (i64)params.PopupMaxRows;
        if (searchable && visibleRows < 1) visibleRows = 1;
        const i32 listInset = 2 * (i32)CollectionSurfaceInset(size);

        const Overlay::FlyoutOptions flyoutOptions = Overlay::SurfaceDefaults(size).Column().Padding(Padding(0)).Gap(0);
        const Edges surfaceBorder = flyoutOptions.Layout.Border.Or(Border(0));
        const Edges surfacePadding = flyoutOptions.Layout.Padding.Or(Padding(0));
        const i32 surfaceFrame = (i32)surfaceBorder.Top + (i32)surfaceBorder.Bottom + (i32)surfacePadding.Top + (i32)surfacePadding.Bottom;
        const i32 searchHeight = searchable ? (i32)ControlMinHeight(size).Value + 1 : 0;
        const i32 actionHeight = showActions ? (i32)ControlMinHeight(ComponentSize::Small).Value + 2 * (i32)Sp(Theme::Spacing::XS) + 1 : 0;
        const i32 desiredH = max(1, (i32)(visibleRows * rowHeight) + listInset + surfaceFrame + searchHeight + actionHeight);

        coreParams.Width = flyoutW;
        coreParams.MinWidth = Overlay::DefaultMinWidth();
        coreParams.Height = (u16)min(desiredH, (i32)UINT16_MAX);

        SString searchText = {};
        i64 displayCount = params.ItemCount;

        Overlay::BeginFlyout(Overlay::SuffixedID(id, S("_flyout")), &state->Core, coreParams, flyoutOptions);
        if (Overlay::AcceptsContent(&state->Core))
        {
            Input::NavigateInfo searchNavigate = {};
            bool revealCursor = Overlay::IsFreshOpen(&state->Core);
            bool searchSubmitted = false;
            i64* filtered = nullptr;
            bool searchActive = false;

            if (searchable)
            {
                if (!state->Search) state->Search = TextInput::MakeState(128);
                if (Overlay::IsFreshOpen(&state->Core)) state->SearchSession.FocusRequested = true;

                const FilterCore::Result bar = FilterCore::Build(S("__ms_search"), state->Search, &state->SearchSession,
                    {
                        .Size = size,
                        .Placeholder = options._SearchPlaceholder ? options._SearchPlaceholder : S("Search..."),
                        .LeadingIcon = IconId::Search,
                        .Radius = BorderRadius(0),
                        .Clearable = true,
                        .AutoFocus = true,
                        .SuppressKeyboardFocusRing = true,
                    });

                const SString query = TextInput::Text(state->Search);
                searchText = CopyFrameString(query);
                searchActive = true;

                i64 matchCount = 0;
                filtered = params.ItemCount > 0 ? SArena_PushArray<i64>(GetArena(), (u64)params.ItemCount) : nullptr;
                for (i64 i = 0; i < params.ItemCount; ++i)
                {
                    if (SString_ContainsIgnoreCaseAscii(params.LabelAt(i, params.LabelContext), query))
                    {
                        filtered[matchCount++] = i;
                    }
                }
                displayCount = matchCount;

                if (bar.Input.Cancelled) Close(state);
                if (bar.Input.Changed && matchCount > 0)
                {
                    ListView::SetCursorKey(state->List, RowKey(0));
                    revealCursor = true;
                }
                searchNavigate = bar.Navigate;
                if (bar.Input.Submitted && matchCount > 0) searchSubmitted = true;
            }

            if (showActions)
            {
                BeginContainer(S("__ms_actions"),
                    ElementOptions{}
                        .Row()
                        .Width(SizeFill())
                        .Height(SizeFit())
                        .Padding(Padding(Sp(Theme::Spacing::XS), Sp(Theme::Spacing::S)))
                        .JustifyContent(JustifyContent::SpaceBetween)
                        .AlignItems(AlignItems::Center)
                        .Border(Border(0, 0, 1, 0))
                        .BorderColor(Chrome::DividerColor()));

                const bool allSelected = SelectionCount(state) >= params.ItemCount;
                if (Button(S("__select_all"), SString_Literal(GetArena(), S("Select all")),
                        ButtonOptions{}.Ghost().Size(ComponentSize::Small).Disabled(allSelected))
                        .Activated())
                {
                    SelectAll(state, params.ItemCount);
                    result.SelectionChanged = true;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }

                if (Button(S("__clear_all"), SString_Literal(GetArena(), S("Clear")),
                        ButtonOptions{}.Ghost().Size(ComponentSize::Small).Disabled(SelectionCount(state) == 0))
                        .Activated())
                {
                    ClearSelection(state);
                    result.SelectionChanged = true;
                    result.Cleared = true;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
                EndContainer();
            }

            if (displayCount == 0)
            {
                BeginContainer(S("__ms_empty"),
                    ElementOptions{}.Width(SizeFill()).Height(SizeFill()).FlexGrow(1).AlignItems(AlignItems::Center).JustifyContent(JustifyContent::Center));
                Text(S("__label"), SString_Literal(GetArena(), S("No matches")),
                    TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)).TextWrap(TextWrap::NoWrap));
                EndContainer();
            }
            else
            {
                ListView::Begin(S("__ms_list"), state->List,
                    ListView::Params{ .Rows = { .Count = displayCount, .UniformRowHeight = rowHeight },
                        .InitialNavigation = searchNavigate,
                        .LabelAt = searchActive ? nullptr : params.LabelAt,
                        .LabelContext = searchActive ? nullptr : params.LabelContext,
                        .RevealCursor = revealCursor },
                    ListView::Options{}
                        .Width(SizeFill())
                        .Height(SizeFill())
                        .FlexGrow(1)
                        .Border(Border(0))
                        .BackgroundColor(Color{})
                        .BorderRadius(BorderRadius(0))
                        .SuppressKeyboardFocusRing()
                        .Size(size));

                if (!searchable && Overlay::IsFreshOpen(&state->Core))
                {
                    SetKeyboardFocus(GetCurrentParent()->ID, KeyboardFocusState::Active);
                }

                const i64 firstRow = ListView::FirstVisibleRow(state->List);
                const i64 lastRow = ListView::LastVisibleRow(state->List);
                i64 clickedRealIndex = -1;

                for (i64 row = firstRow; row <= lastRow && row < displayCount; ++row)
                {
                    const i64 realIndex = searchActive ? filtered[row] : row;
                    const bool checked = IsSelected(state, realIndex);
                    const SString label = params.LabelAt ? CopyFrameString(params.LabelAt(realIndex, params.LabelContext))
                                                         : FormatCount(GetArena(), realIndex + 1, S("Item "), nullptr);

                    ListView::BeginRow(state->List, ElementOptions{}.Gap(CollectionItemGap()).AlignItems(AlignItems::Center));
                    EmitCheckIndicator(checked, size, fontSize);
                    Text(S("__label"), label,
                        TextOptions{}
                            .Width(SizeFill())
                            .FlexGrow(1)
                            .FontSize(fontSize)
                            .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                            .TextOverflow(Renderer::TextOverflow::Ellipsis)
                            .TextWrap(TextWrap::NoWrap));
                    const ElementResult rowRes = ListView::EndRow(state->List);
                    if (rowRes.Activated() && clickedRealIndex < 0) clickedRealIndex = realIndex;
                }

                const ListView::Result listResult = ListView::End(state->List);
                i64 toggledRow = -1;
                if (clickedRealIndex >= 0)
                {
                    toggledRow = clickedRealIndex;
                }
                else if (listResult.ActivatedIndex >= 0 && listResult.ActivatedIndex < displayCount)
                {
                    toggledRow = searchActive ? filtered[listResult.ActivatedIndex] : listResult.ActivatedIndex;
                }
                else if (searchSubmitted)
                {
                    i64 cursor = ListView::CursorIndex(state->List);
                    if (cursor < 0 || cursor >= displayCount) cursor = 0;
                    toggledRow = searchActive ? filtered[cursor] : cursor;
                }

                if (toggledRow >= 0)
                {
                    ToggleSelected(state, toggledRow);
                    result.SelectionChanged = true;
                    result.ToggledIndex = toggledRow;
                    result.ToggledSelected = IsSelected(state, toggledRow);
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }

                if (listResult.Cancelled) Close(state);
            }
        }
        const Overlay::FlyoutResult flyoutResult = Overlay::EndFlyout(&state->Core);
        if (flyoutResult.Closed)
        {
            state->SearchSession = {};
            if (state->Search) TextInput::Clear(state->Search);
        }

        result.SelectedCount = SelectionCount(state);
        result.Closed = flyoutResult.Closed;

        triggerElement.DataAs<Result>() = { result.SelectedCount, params.ItemCount, IsOpen(state), options._Status, searchText };
        static_cast<ElementResult&>(result) = triggerResult;
        return result;
    }
}
