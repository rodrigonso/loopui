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
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("selectedIndex"), Json::MakeNumber((f64)data.SelectedIndex));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("selectedLabel"), CaptureString(arena, data.SelectedLabel));
        return value;
    }

    struct State
    {
        Overlay::FlyoutState Core = {};
        ListView::State* List = nullptr;
        i64 SelectedIndex = -1;

        Element* _FrameTriggerBox = nullptr;
        SString _FrameSelectedLabel = {};
        Params _FrameParams = {};
        Result _FrameResult = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        f32 _FrameRowHeight = 0.0f;
        i64 _FrameFirstVisibleRow = 0;
        i64 _FrameLastVisibleRow = 0;
        i64 _FrameCursorIndex = -1;
        u32 _TriggerFrame = 0;
        u8 _FrameListViewStarted : 1 = false;
        u8 _FrameItemClicked : 1 = false;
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
        g_statePool.Free(state);
    }

    namespace
    {
        u64 RowKey(i64 index) { return index >= 0 ? (u64)index + 1 : ListView::InvalidRowKey; }

        void CommitSelection(State* state, Result& result)
        {
            i64 cursor = ListView::CursorIndex(state->List);
            if (cursor >= 0 && cursor < state->_FrameParams.ItemCount)
            {
                state->SelectedIndex = cursor;
                result.SelectedIndex = cursor;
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
    }

    i64 FirstVisibleRow(const State* state) { return state ? state->_FrameFirstVisibleRow : 0; }

    i64 LastVisibleRow(const State* state) { return state ? state->_FrameLastVisibleRow : 0; }

    i64 CursorIndex(const State* state) { return state ? state->_FrameCursorIndex : -1; }

    ElementResult Trigger(const SChar* id, State* state, const Params& params, const TriggerOptions& options)
    {
        state->_TriggerFrame = GetCurrentFrame();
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

        const ButtonOptions btnOpts = PickerCore::TriggerOptions(options, state->_FrameSize, options._Style, SizeFit());
        Element& triggerElement = BeginButton<Result>(id, btnOpts);
        const u16 fontSize = PickerCore::FontSize(btnOpts);
        PickerCore::Label(options._SelectedLabel, fontSize, PickerCore::TextColor(btnOpts, triggerElement), btnOpts);
        if (options._ShowChevron) PickerCore::TrailingIcon(IconId::ChevronDown, fontSize);
        ElementResult trigger = EndButton();
        state->_FrameTriggerBox = trigger.Box;

        if (PickerCore::TakeToggle(trigger, &state->Core, options.Behavior.Disabled.Or(false)) == PickerCore::Toggle::Opened) Open(state);

        if (!Overlay::IsShowing(&state->Core) && trigger.Navigate.Valid && trigger.Navigate.DeltaY != 0)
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
            state->_FrameParams = {};
            state->_FrameResult = {};
            state->_FrameResult.SelectedIndex = state->SelectedIndex;
            state->_FrameListViewStarted = false;
            state->_FrameItemClicked = false;
            Close(state);
        }

        const Params& params = state->_FrameParams;

        Overlay::FlyoutParams coreParams = PickerCore::FlyoutParams(state->_FrameTriggerBox, options._Anchor);
        const Rect32 screenAnchor = coreParams.AnchorRect;

        u16 flyoutW = (u16)max(1, screenAnchor.Right - screenAnchor.Left);

        i64 visibleRows = params.ItemCount < (i64)params.PopupMaxRows ? params.ItemCount : (i64)params.PopupMaxRows;
        i32 listInset = 2 * (i32)CollectionSurfaceInset(state->_FrameSize);

        ElementOptions defaults = Overlay::SurfaceDefaults(state->_FrameSize).Padding(Padding(0));

        Overlay::FlyoutOptions flyoutOptions = MergeElementOptions(options, defaults);

        Edges surfaceBorder = flyoutOptions.Layout.Border.Or(Border(0));
        Edges surfacePadding = flyoutOptions.Layout.Padding.Or(Padding(0));
        i32 surfaceFrame = (i32)surfaceBorder.Top + (i32)surfaceBorder.Bottom + (i32)surfacePadding.Top + (i32)surfacePadding.Bottom;
        i32 desiredH = max(1, (i32)(visibleRows * state->_FrameRowHeight) + listInset + surfaceFrame);

        coreParams.Width = flyoutW;
        coreParams.MinWidth = Overlay::DefaultMinWidth();
        coreParams.Height = (u16)min(desiredH, (i32)UINT16_MAX);

        // Flyouts reparent to the tree root, so this id must be unique across every combo box on
        // screen. The nested list inherits the distinction.
        Element& flyout = Overlay::BeginFlyout(id, &state->Core, coreParams, flyoutOptions, ElementTypeOf<Result>);
        flyout.DataAs<Result>() = { state->SelectedIndex, params.ItemCount, IsOpen(state), state->_FrameSelectedLabel };
        if (!Overlay::AcceptsContent(&state->Core)) return flyout;

        ListView::Begin(S("__cb_list"), state->List,
            ListView::Params{ .Rows = { .Count = params.ItemCount, .UniformRowHeight = state->_FrameRowHeight }, .LabelAt = params.LabelAt, .LabelContext = params.LabelContext, .RevealCursor = Overlay::IsFreshOpen(&state->Core) },
            ListView::Options{}
                .Width(SizeFill())
                .Height(SizeFill())
                .FlexGrow(1)
                .Border(Border(0))
                .BackgroundColor(Color{})
                .BorderRadius(BorderRadius(0))
                .Size(state->_FrameSize));

        if (Overlay::IsFreshOpen(&state->Core))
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

            if (state->_FrameItemClicked || listResult.ActivatedIndex >= 0)
            {
                CommitSelection(state, result);
            }
            if (listResult.Cancelled) Close(state);
        }

        Overlay::FlyoutResult coreResult = Overlay::EndFlyout(&state->Core);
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
