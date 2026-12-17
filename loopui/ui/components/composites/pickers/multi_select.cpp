#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/chip.h"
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
        PickerCore::SearchField Search;
        IdTable Selected = { .Name = "multi_select" };
        SArray<i64> Order = {};
        PickerCore::FrameSlot<struct BuildFrame> Scope;
    };

    struct BuildFrame : PickerCore::ScopeFrame
    {
        Params Items = {};
        Result Outcome = {};
        PickerCore::ListRows Rows = {};
        SString SearchText = {};
        PickerCore::SearchResult Search = {};
        const SChar* SearchPlaceholder = nullptr;
        i64 RemovedIndex = -1;
        i64 ClickedIndex = -1;
        i64 ChipIndex = -1;
        i64 Row = -1;
        Opt<u16> ChipFontSize = {};
        Opt<Color> ChipFontColor = {};
        u16 ItemFontSize = 0;
        Overlay::Anchor Anchor = {};
        ValidationState Status = ValidationState::None;
        u8 SelectedOpen : 1 = false;
        u8 Disabled : 1 = false;
        u8 Clearable : 1 = false;
        u8 ShowChevron : 1 = false;
        u8 Searchable : 1 = false;
        u8 ShowSelectAll : 1 = false;
    };
    static_assert(sizeof(BuildFrame) <= 320);

    namespace
    {
        constexpr f32 c_defaultWidthEm = 16.0f;
        constexpr u16 c_maxChipWidthDesign = 140;

        void DestroyState(State* state)
        {
            Overlay::Reset(&state->Core);
            ListView::ReleaseState(state->List);
            state->Search.Release();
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
        if (state) PickerCore::OpenList(&state->Core, state->List);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
        state->Search.Reset();
    }

    SString SearchText(const State* state) { return state ? state->Search.Text() : SString{}; }

    void ClearSearch(State* state)
    {
        if (state) state->Search.Clear();
    }

    namespace
    {
        void Toggle(State* state, Result& result, i64 index, bool selected)
        {
            SetSelected(state, index, selected);
            result.SelectionChanged = true;
            result.ToggledIndex = index;
            result.ToggledSelected = selected;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        Chip::Options SelectedChipOptions(bool disabled, Opt<u16> fontSize, Opt<Color> fontColor)
        {
            Chip::Options chip = Chip::Options{}
                                     .Size(ComponentSize::Small)
                                     .Removable(!disabled)
                                     .Clickable(false)
                                     .Hoverable(false)
                                     .KeyboardFocusable(false)
                                     .FlexShrink(1)
                                     .MinWidth(SizePixels(0))
                                     .MaxWidth(SizePixels(Sp(c_maxChipWidthDesign)));
            if (fontSize) chip.FontSize(fontSize.Value);
            if (fontColor) chip.FontColor(fontColor.Value);
            return chip;
        }
    }

    Element& BeginTrigger(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(!id || !id[0]);
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.BeginTrigger();
        frame.Items = params;
        frame.SearchPlaceholder = CopyFrameText(options._SearchPlaceholder);
        frame.Size = EffectiveComponentSize(options._Size);
        frame.RowHeight = ListView::DefaultRowHeight(frame.Size);
        frame.Rows.Count = params.ItemCount;
        frame.ChipFontSize = options.Text.FontSize;
        frame.ChipFontColor = options.Text.FontColor;
        frame.ItemFontSize = PickerCore::FontSize(options);
        frame.Anchor = options._Anchor;
        frame.Status = options._Status;
        frame.Disabled = options.Behavior.Disabled.Or(false);
        frame.Clearable = options._Clearable;
        frame.ShowChevron = options._ShowChevron;
        frame.Searchable = options._Searchable;
        frame.ShowSelectAll = options._ShowSelectAll;

        ElementOptions triggerOptions = options;
        if (!options.Layout.Padding.Set && options._MaxVisibleChips > 0)
        {
            const ComponentMetrics metrics = GetComponentMetrics(frame.Size);
            const u16 chipH = Chip::Height(ComponentSize::Small);
            const f32 inner = ComputeControlHeightNoBorder(frame.Size);
            const u16 padV = inner > (f32)chipH ? (u16)((inner - (f32)chipH) / 2.0f) : (u16)0;
            triggerOptions.Layout.Padding = Padding(padV, metrics.Insets.Right, padV, metrics.Insets.Left);
        }
        frame.Trigger = &PickerCore::BeginTrigger<Result>(id, triggerOptions, frame.Size, options._Style, SizePixels(Em(c_defaultWidthEm)), options._Status);
        return *frame.Trigger;
    }

    Element& BeginSelectedItem(State* state, i64 index)
    {
        BuildFrame& frame = state->Scope.Require(S("MultiSelect: BeginSelectedItem outside the trigger"));
        S_FAIL_IF(!frame.TriggerOpen || frame.SelectedOpen, S("MultiSelect: BeginSelectedItem needs an open trigger and no open item"));
        frame.SelectedOpen = true;
        frame.ChipIndex = index;
        return Chip::Begin(KeyedID(S("__chip"), (u64)index), SelectedChipOptions(frame.Disabled, frame.ChipFontSize, frame.ChipFontColor));
    }

    Chip::Result EndSelectedItem(State* state)
    {
        BuildFrame& frame = state->Scope.Require(S("MultiSelect: EndSelectedItem outside the trigger"));
        S_FAIL_IF(!frame.SelectedOpen, S("MultiSelect: EndSelectedItem without BeginSelectedItem"));
        frame.SelectedOpen = false;
        const Chip::Result chip = Chip::End();
        if (chip.Removed && frame.RemovedIndex < 0) frame.RemovedIndex = frame.ChipIndex;
        return chip;
    }

    Chip::Result BuildSelectedItem(State* state, i64 index, SString label)
    {
        label = CopyFrameString(label);
        BeginSelectedItem(state, index).DataAs<Chip::Result>().Label = label;
        const auto& text = GetInheritedStyle().Text;
        Text(S("__label"), label, TextOptions{}.FontSize(*text.FontSize).FontColor(*text.FontColor).FlexShrink(1).MinWidth(SizePixels(0))
            .TextOverflow(Renderer::TextOverflow::Ellipsis));
        return EndSelectedItem(state);
    }

    ElementResult EndTrigger(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndTrigger();
        S_FAIL_IF(frame.SelectedOpen, S("MultiSelect: missing EndSelectedItem"));
        const bool disabled = frame.Disabled;
        const i64 selectedCount = SelectionCount(state);
        const bool clearClicked = PickerCore::EndTriggerAffixes(frame.Clearable && !disabled && selectedCount > 0,
            frame.ShowChevron ? IconId::ChevronDown : IconId{});
        const ElementResult trigger = Button::End<Result>();

        Result& result = frame.Outcome;
        if (!disabled && frame.RemovedIndex >= 0)
        {
            Toggle(state, result, frame.RemovedIndex, false);
        }
        else if (!disabled && (clearClicked || PickerCore::TakeClear(trigger, !frame.Clearable, selectedCount > 0)))
        {
            ClearSelection(state);
            result.SelectionChanged = true;
            result.Cleared = true;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }
        else
        {
            PickerCore::HandleListTrigger(trigger, &state->Core, state->List, disabled, frame.Items.ItemCount);
        }
        static_cast<ElementResult&>(result) = trigger;
        result.SelectedCount = SelectionCount(state);
        frame.Trigger->DataAs<Result>() = { result.SelectedCount, frame.Items.ItemCount, IsOpen(state), frame.Status, {} };
        return trigger;
    }

    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const Options& options)
    {
        BeginTrigger(id, state, params, options);
        const i64 selectedCount = SelectionCount(state);
        if (selectedCount == 0)
        {
            PickerCore::ValueLabel({}, CopyFrameString(options._Placeholder));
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
            for (i64 s = 0; s < showCount; ++s)
            {
                const i64 itemIdx = SelectedAt(state, s);
                if (itemIdx >= 0 && itemIdx < params.ItemCount) BuildSelectedItem(state, itemIdx, params.LabelAt(itemIdx, params.LabelContext));
            }
            EndContainer();

            if (selectedCount > showCount)
            {
                Badge::Build(S("__more"), FormatCount(GetArena(), selectedCount - showCount, S("+"), nullptr),
                    Badge::Options{}.Neutral().Size(ComponentSize::Small).FlexShrink(0));
            }
        }
        else
        {
            const auto& text = GetInheritedStyle().Text;
            PickerCore::Label(FormatCount(GetArena(), selectedCount, nullptr, S(" selected")), *text.FontSize, *text.FontColor);
        }
        return EndTrigger(state);
    }

    Element& Begin(const SChar* id, State* state)
    {
        S_FAIL_IF(!id || !state);
        if (!state->Scope.Current())
        {
            state->Scope.Push();
            Close(state);
        }
        BuildFrame& frame = state->Scope.BeginPopup();

        const Params& params = frame.Items;
        const ComponentSize size = frame.Size;
        const bool searchable = frame.Searchable && params.LabelAt != nullptr;
        const bool showActions = frame.ShowSelectAll && params.ItemCount > 0;
        Result& result = frame.Outcome;

        const Overlay::FlyoutOptions flyoutOptions = Overlay::SurfaceDefaults(size).Column().Padding(Padding(0)).Gap(0);
        const i32 actionHeight = showActions ? (i32)ControlMinHeight(ComponentSize::Small).Value + 2 * (i32)Sp(Theme::Spacing::XS) + 1 : 0;
        auto coreParams = PickerCore::ListFlyoutParams(frame.Trigger, frame.Anchor, flyoutOptions, size,
            { params.ItemCount, params.PopupMaxRows, frame.RowHeight, searchable, actionHeight });
        if (showActions) coreParams.Focus.Navigation = FocusScopeNavigation::DismissAtBoundary;
        Element& flyout = Overlay::BeginFlyout(id, &state->Core, coreParams, flyoutOptions);
        if (!Overlay::AcceptsContent(&state->Core)) return flyout;

        if (searchable)
        {
            frame.Search = state->Search.Build(S("__ms_search"), state->Core, size, frame.SearchPlaceholder);
            frame.SearchText = frame.Search.Query;
            frame.Rows = PickerCore::FilterRows(params.ItemCount, params.LabelAt, params.LabelContext, frame.Search.Query);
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
            const auto selectAll = Button::Build(S("__select_all"), SString_Literal(GetArena(), S("Select all")),
                Button::Options{}.Ghost().Size(ComponentSize::Small).Disabled(allSelected));
            const auto clear = Button::Build(S("__clear_all"), SString_Literal(GetArena(), S("Clear")),
                Button::Options{}.Ghost().Size(ComponentSize::Small).Disabled(SelectionCount(state) == 0));
            const ElementID focus = GetKeyboardFocus().TargetID;
            if (focus == selectAll.Box->ID && selectAll.Box->Behavior.Disabled) SetKeyboardFocus(clear.Box->ID);
            if (focus == clear.Box->ID && clear.Box->Behavior.Disabled) SetKeyboardFocus(selectAll.Box->ID);

            if (selectAll.Activated())
            {
                SelectAll(state, params.ItemCount);
                result.SelectionChanged = true;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            else if (clear.Activated())
            {
                ClearSelection(state);
                result.SelectionChanged = true;
                result.Cleared = true;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            EndContainer();
        }

        if (frame.Rows.Count == 0)
        {
            PickerCore::NoMatches(S("__ms_empty"), true);
            return flyout;
        }
        PickerCore::BeginList(S("__ms_list"), state->List, state->Core, frame.Search,
            { frame.Rows.Count, frame.RowHeight, size, params.LabelAt, params.LabelContext, searchable });
        frame.ListStarted = true;
        frame.FirstVisibleRow = ListView::FirstVisibleRow(state->List);
        frame.LastVisibleRow = ListView::LastVisibleRow(state->List);
        frame.ClickedIndex = -1;
        return flyout;
    }

    bool AcceptsContent(const State* state) { return state && state->Scope.AcceptsContent(); }
    i64 FirstVisibleRow(const State* state) { return state ? state->Scope.FirstVisibleRow() : 0; }
    i64 LastVisibleRow(const State* state) { return state ? state->Scope.LastVisibleRow() : 0; }
    i64 ItemIndex(const State* state, i64 row) { return AcceptsContent(state) ? state->Scope.Frame->Rows.ItemIndex(row) : -1; }

    Element& BeginItem(State* state, i64 row)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.BeginItem();
        frame.Row = row;
        const i64 index = frame.Rows.ItemIndex(row);
        Element& element = ListView::BeginRow(state->List, row, ElementOptions{}.Gap(CollectionItemGap()).AlignItems(AlignItems::Center));
        EmitCheckIndicator(IsSelected(state, index), frame.Size, frame.ItemFontSize);
        return element;
    }

    ElementResult EndItem(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndItem();
        const ElementResult result = ListView::EndRow(state->List);
        if (result.Activated() && frame.ClickedIndex < 0) frame.ClickedIndex = frame.Rows.ItemIndex(frame.Row);
        return result;
    }

    ElementResult BuildItem(State* state, i64 row, SString label)
    {
        if (!AcceptsContent(state)) return {};
        BeginItem(state, row);
        PickerCore::Label(CopyFrameString(label), state->Scope.Frame->ItemFontSize, Theme::GetColor(Theme::ColorToken::Text));
        return EndItem(state);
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
            i64 toggled = frame.ClickedIndex;
            if (toggled < 0 && listResult.ActivatedIndex >= 0 && listResult.ActivatedIndex < frame.Rows.Count)
            {
                toggled = frame.Rows.ItemIndex(listResult.ActivatedIndex);
            }
            else if (toggled < 0 && frame.Search.Submitted)
            {
                i64 cursor = ListView::CursorIndex(state->List);
                if (cursor < 0 || cursor >= frame.Rows.Count) cursor = 0;
                toggled = frame.Rows.ItemIndex(cursor);
            }
            if (toggled >= 0) Toggle(state, result, toggled, !IsSelected(state, toggled));
        }
        const Overlay::FlyoutResult flyoutResult = PickerCore::EndListFlyout(&state->Core, state->Search);

        result.SelectedCount = SelectionCount(state);
        result.Closed = flyoutResult.Closed;
        if (frame.Trigger)
        {
            frame.Trigger->DataAs<Result>() = { result.SelectedCount, frame.Items.ItemCount, IsOpen(state), frame.Status, frame.SearchText };
        }
        return result;
    }

    Result Build(const SChar* id, State* state, const Params& params, const Options& options)
    {
        BuildTrigger(id, state, params, options);
        Begin(Overlay::SuffixedID(id, S("_flyout")), state);
        if (AcceptsContent(state))
        {
            const i64 last = LastVisibleRow(state);
            for (i64 row = FirstVisibleRow(state); row < last; ++row)
            {
                const i64 index = ItemIndex(state, row);
                BuildItem(state, row, params.LabelAt ? params.LabelAt(index, params.LabelContext) : FormatCount(GetArena(), index + 1, S("Item "), nullptr));
            }
        }
        return End(state);
    }
}
