#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/combo_box.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

namespace UI::ComboBox
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("selectedIndex"), Json::MakeNumber((f64)data.SelectedIndex));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("selectedLabel"), CaptureString(arena, data.SelectedLabel));
        return value;
    }

    struct State
    {
        FlyoutCore::State* Core = nullptr;
        ListView::State* List = nullptr;
        i64 SelectedIndex = -1;
        TypeAhead::State TypeAhead = {};
        u8 RevealCursor : 1 = false;

        Element* _FrameTriggerBox = nullptr;
        SString _FrameSelectedLabel = {};
        Params _FrameParams = {};
        Result _FrameResult = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        f32 _FrameRowHeight = 0.0f;
        i64 _FrameFirstVisibleRow = 0;
        i64 _FrameLastVisibleRow = 0;
        i64 _FrameCursorIndex = -1;
        u8 _FrameListViewStarted : 1 = false;
        u8 _FrameItemClicked : 1 = false;
    };

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Core = FlyoutCore::MakeState(arena);
        state->List = ListView::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        FlyoutCore::ReleaseState(state->Core);
        ListView::ReleaseState(state->List);
    }

    namespace
    {
        u64 RowKey(i64 index) { return index >= 0 ? (u64)index + 1 : ListView::InvalidRowKey; }

        void CommitSelection(State* state, Result& result)
        {
            i64 cursor = ListView::GetCursorIndex(state->List);
            if (cursor >= 0 && cursor < state->_FrameParams.ItemCount)
            {
                state->SelectedIndex = cursor;
                result.SelectedIndex = cursor;
                result.SelectionChanged = true;
                Close(state);
            }
        }
    }

    i64 GetSelectedIndex(const State* state) { return state ? state->SelectedIndex : -1; }

    void SetSelectedIndex(State* state, i64 index)
    {
        if (state) state->SelectedIndex = index;
    }

    bool IsOpen(const State* state) { return state && FlyoutCore::IsOpen(state->Core); }

    void Open(State* state)
    {
        if (!state || FlyoutCore::IsShowing(state->Core)) return;
        FlyoutCore::Open(state->Core);
        TypeAhead::Reset(&state->TypeAhead);
        ListView::SetCursorKey(state->List, RowKey(max(state->SelectedIndex, 0LL)));
    }

    void Close(State* state)
    {
        if (!state) return;
        FlyoutCore::Close(state->Core);
    }

    i64 FirstVisibleRow(const State* state) { return state ? state->_FrameFirstVisibleRow : 0; }

    i64 LastVisibleRow(const State* state) { return state ? state->_FrameLastVisibleRow : 0; }

    i64 CursorIndex(const State* state) { return state ? state->_FrameCursorIndex : -1; }

    ElementResult Trigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options)
    {
        state->_FrameTriggerBox = nullptr;
        state->_FrameParams = params;
        state->_FrameSelectedLabel = CopyFrameString(options._SelectedLabel);
        state->_FrameResult = {};
        state->_FrameResult.SelectedIndex = state->SelectedIndex;
        state->_FrameSize = EffectiveComponentSize(options._Size);
        state->_FrameRowHeight = ListView::DefaultRowHeight(state->_FrameSize);
        state->_FrameListViewStarted = false;
        state->_FrameItemClicked = false;
        state->_FrameFirstVisibleRow = 0;
        state->_FrameLastVisibleRow = 0;
        state->_FrameCursorIndex = -1;

        ButtonOptions btnOpts = {};
        static_cast<ElementOptions&>(btnOpts) =
            MergeElementOptions(static_cast<const ElementOptions&>(options), Chrome::FieldFrame(state->_FrameSize, options._Style));
        btnOpts._Variant = ButtonVariant::Ghost;
        btnOpts._Size = options._Size;
        btnOpts._Label.Layout.Width = SizeFill();
        btnOpts._Label.Layout.FlexGrow = 1;
        btnOpts._Label.Text.Alignment = Renderer::TextAlign::MiddleLeft;

        Element& triggerElement = BeginButton<Result>(id, btnOpts);
        const u16 fontSize = btnOpts.Text.FontSize.Or((u16)Theme::FontSize());
        const Color textColor = btnOpts.Text.FontColor.Or(Chrome::ContentOn(triggerElement.Style.BackgroundColor));
        Text(S("__label"), options._SelectedLabel, TextOptions::Of(btnOpts).Width(SizeFill()).FontSize(fontSize).FontColor(textColor));
        if (options._ShowChevron)
            Icon(S("__trailing"), IconId::ChevronDown, IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize));
        ElementResult trigger = EndButton();
        state->_FrameTriggerBox = trigger.Box;

        if (trigger.Activated())
        {
            if (FlyoutCore::IsShowing(state->Core))
            {
                Close(state);
            }
            else
            {
                Open(state);
            }
        }

        if (!FlyoutCore::IsShowing(state->Core) && trigger.Navigate.Valid && trigger.Navigate.DeltaY != 0)
        {
            Open(state);
            i64 startCursor = state->SelectedIndex >= 0
                                  ? state->SelectedIndex
                                  : (trigger.Navigate.DeltaY > 0 ? 0 : (params.ItemCount > 0 ? params.ItemCount - 1 : 0));
            ListView::SetCursorKey(state->List, RowKey(startCursor));
        }

        triggerElement.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->_FrameSelectedLabel };
        return trigger;
    }

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);

        const Params& params = state->_FrameParams;

        Rect32 screenAnchor = FlyoutCore::ScreenRect(state->_FrameTriggerBox);

        u16 flyoutW = (u16)max(1, screenAnchor.Right - screenAnchor.Left);

        i64 visibleRows = params.ItemCount < (i64)params.PopupMaxRows ? params.ItemCount : (i64)params.PopupMaxRows;
        i32 listInset = 2 * (i32)CollectionSurfaceInset(state->_FrameSize);

        ElementOptions defaults = FlyoutCore::SurfaceDefaults(state->_FrameSize).Padding(Padding(0));

        FlyoutCore::Options flyoutOptions = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);

        Edges surfaceBorder = flyoutOptions.Layout.Border.Or(Border(0));
        Edges surfacePadding = flyoutOptions.Layout.Padding.Or(Padding(0));
        i32 surfaceFrame = (i32)surfaceBorder.Top + (i32)surfaceBorder.Bottom + (i32)surfacePadding.Top + (i32)surfacePadding.Bottom;
        i32 desiredH = max(1, (i32)(visibleRows * state->_FrameRowHeight) + listInset + surfaceFrame);

        FlyoutCore::Params coreParams = {};
        coreParams.AnchorRect = screenAnchor;
        coreParams.Anchor = options._Anchor;
        coreParams.Width = flyoutW;
        coreParams.MinWidth = FlyoutCore::DefaultMinWidth();
        coreParams.Height = (u16)min(desiredH, (i32)UINT16_MAX);
        coreParams.Gap = Theme::Sp(Theme::Spacing::XS);
        coreParams.ViewportInset = Theme::Sp(Theme::Spacing::S);

        // Flyouts reparent to the tree root, so this id must be unique across every combo box on
        // screen. The nested list inherits the distinction.
        Element& flyout = FlyoutCore::BeginBuild(id, state->Core, coreParams, flyoutOptions, ElementTypeOf<Result>);
        flyout.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->_FrameSelectedLabel };
        if (!FlyoutCore::AcceptsContent(state->Core)) return flyout;

        ListView::RowInfo* rows = params.ItemCount > 0
                                      ? (ListView::RowInfo*)SArena_Alloc(GetArena(), sizeof(ListView::RowInfo) * (size_t)params.ItemCount,
                                            alignof(ListView::RowInfo))
                                      : nullptr;
        for (i64 index = 0; index < params.ItemCount; index++)
        {
            rows[index] = { .Key = RowKey(index), .Height = state->_FrameRowHeight };
        }

        ListView::BeginBuild(S("__cb_list"), state->List,
            ListView::Params{ .Rows = { .Rows = rows, .Count = params.ItemCount }, .RevealCursor = FlyoutCore::IsFreshOpen(state->Core) || state->RevealCursor },
            ListView::Options{}
                .Width(SizeFill())
                .Height(SizeFill())
                .FlexGrow(1)
                .Border(Border(0))
                .BackgroundColor(Color{})
                .BorderRadius(BorderRadius(0))
                .Size(state->_FrameSize));

        if (FlyoutCore::IsFreshOpen(state->Core))
        {
            SetKeyboardFocus(GetCurrentParent()->ID, KeyboardFocusState::Active);
        }

        state->RevealCursor = false;
        state->_FrameListViewStarted = true;
        state->_FrameFirstVisibleRow = ListView::FirstVisibleRow(state->List);
        state->_FrameLastVisibleRow = ListView::LastVisibleRow(state->List);
        state->_FrameCursorIndex = ListView::GetCursorIndex(state->List);

        return flyout;
    }

    Result EndBuild(State* state)
    {
        Result& result = state->_FrameResult;

        if (state->_FrameListViewStarted)
        {
            ListView::Result listResult = ListView::EndBuild(state->List);

            if (state->_FrameItemClicked || listResult.ActivatedIndex >= 0)
            {
                CommitSelection(state, result);
            }
            if (listResult.Cancelled) Close(state);
            if (state->_FrameParams.LabelAt && TypeAhead::Feed(&state->TypeAhead, listResult.Text))
            {
                const i64 found = TypeAhead::Find(state->TypeAhead, state->_FrameParams.ItemCount, ListView::GetCursorIndex(state->List),
                    state->_FrameParams.LabelAt, state->_FrameParams.LabelContext);
                if (found >= 0)
                {
                    ListView::SetCursorKey(state->List, RowKey(found));
                    state->RevealCursor = true;
                    Runtime::RequestNextFrame(Runtime::FrameReason::Input);
                }
            }
        }

        FlyoutCore::Result coreResult = FlyoutCore::EndBuild(state->Core);
        static_cast<ElementResult&>(result) = coreResult;
        result.Closed = coreResult.Closed;
        result.Box->DataAs<Result>() = { state->SelectedIndex, state->_FrameParams.ItemCount, IsOpen(state),
            state->_FrameSelectedLabel };
        if (state->_FrameTriggerBox)
        {
            state->_FrameTriggerBox->DataAs<Result>().SelectedIndex = state->SelectedIndex;
            state->_FrameTriggerBox->DataAs<Result>().Expanded = IsOpen(state);
        }
        return result;
    }

    bool AcceptsContent(const State* state) { return state && state->_FrameListViewStarted; }

    Element& BeginItem(State* state, i64 index, const ElementOptions& options)
    {
        if (!state->_FrameListViewStarted)
        {
            return BeginContainer(KeyedID(S("__item"), (u64)index), ElementOptions{}.Width(SizePixels(0)).Height(SizePixels(0)));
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
