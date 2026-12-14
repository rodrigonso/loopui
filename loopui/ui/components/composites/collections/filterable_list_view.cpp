#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/filterable_list_view.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"

namespace UI::FilterableListView
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("filter"), CaptureString(arena, data.Filter));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("cursorIndex"), Json::MakeNumber((f64)data.CursorIndex));
        Json::ObjectSet(arena, &value, S("firstVisibleRow"), Json::MakeNumber((f64)data.FirstVisibleRow));
        Json::ObjectSet(arena, &value, S("lastVisibleRow"), Json::MakeNumber((f64)data.LastVisibleRow));
        return value;
    }

    struct State
    {
        TextInput::State* FilterInput = nullptr;
        ListView::State* InnerList = nullptr;
        FilterCore::Session FilterSession = {};
        u8 _FrameListStarted : 1 = false;

        Element* _FrameOuter = nullptr;
        Opt<ComponentSize> _FrameSize = {};
        Opt<Padding> _FrameListPadding = {};
        KeyboardOps _FrameFilterKeyboard = {};
        Result _FrameResult = {};
    };

    namespace
    {
        void DestroyState(State* state)
        {
            TextInput::ReleaseState(state->FilterInput);
            ListView::ReleaseState(state->InnerList);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::FilterableListView::State");
    }

    State* MakeState(u32 inputCapacity)
    {
        State* state = g_statePool.Alloc();
        state->FilterInput = TextInput::MakeState(inputCapacity);
        state->InnerList = ListView::MakeState();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    f32 ComputeHeight(const Options& options, const ListView::Model& rows, f32 dividerThickness)
    {
        ComponentSize size = EffectiveComponentSize(options._Size);
        Padding listPadding = options._ListPadding.Or(Padding(CollectionSurfaceInset(size)));
        f32 filterHeight = TextInput::ComputeHeightNoBorder(size, options._ShowCloseButton) + (f32)c_controlBorderWidth;
        return (f32)c_controlBorderFrame + filterHeight + (f32)listPadding.Top + (f32)listPadding.Bottom + ListView::MeasureContentHeight(rows, dividerThickness);
    }

    SString FilterText(State* state) { return state ? TextInput::Text(state->FilterInput) : SString{}; }

    void ClearFilter(State* state)
    {
        if (!state) return;
        TextInput::Clear(state->FilterInput);
        state->FilterSession.ReseedPending = true;
    }

    void RequestFocus(State* state)
    {
        if (state) state->FilterSession.FocusRequested = true;
    }

    ListView::State* List(State* state) { return state ? state->InnerList : nullptr; }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(state->_FrameOuter, S("FilterableListView: missing End"));
        state->_FrameSize = options._Size;
        state->_FrameListPadding = options._ListPadding;
        state->_FrameListStarted = false;
        state->_FrameFilterKeyboard = {};
        state->_FrameResult = {};

        ElementOptions outerDefaults = Chrome::Surface(Chrome::SurfaceRole::Panel).SuppressKeyboardFocusRing();

        ElementOptions outerOpts = MergeElementOptions(options, outerDefaults);
        outerOpts.Layout.Direction = FlexDirection::Column;
        bool suppressKeyboardFocusRing = outerOpts.Behavior.SuppressKeyboardFocusRing.Or(false);

        Element& outer = BeginContainer<Result>(id, outerOpts);
        outer.DataAs<Result>() = {};
        state->_FrameOuter = &outer;

        BorderRadius outerRadius = outerOpts.Style.BorderRadius.Or(BorderRadius(0));
        const FilterCore::Result bar = FilterCore::Build(S("__flv_filter"), state->FilterInput, &state->FilterSession,
            {
                .Size = options._Size,
                .Placeholder = options._Placeholder,
                .LeadingIcon = options._LeadingIcon,
                .Radius = BorderRadius(outerRadius.TopLeft, outerRadius.TopRight, 0, 0),
                .ShowCloseButton = options._ShowCloseButton,
                .AutoFocus = options._AutoFocus,
                .SuppressKeyboardFocusRing = suppressKeyboardFocusRing,
            });
        state->_FrameResult.CloseClicked = bar.Input.TrailingButtonClicked;
        state->_FrameFilterKeyboard = bar.Input.Keyboard;
        state->_FrameResult.FilterChanged = bar.Input.Changed;
        state->_FrameResult.Submitted = bar.Input.Submitted;
        state->_FrameResult.SubmitModifiers = bar.Input.SubmitModifiers;
        state->_FrameResult.Cancelled = bar.Input.Cancelled;
        return outer;
    }

    Element& BeginList(State* state, const ListView::Params& params)
    {
        S_FAIL_IF(!state->_FrameOuter || state->_FrameListStarted, S("FilterableListView: invalid BeginList"));

        const bool reseeded = FilterCore::ApplyPendingCursorReseed(&state->FilterSession, state->InnerList, params.Rows, false);

        const bool fitHeight = state->_FrameOuter->Layout.Height.Kind == SizeKind::Fit;
        const ComponentSize listSize = EffectiveComponentSize(state->_FrameSize);
        const bool suppressKeyboardFocusRing = state->_FrameOuter->Behavior.SuppressKeyboardFocusRing;

        ListView::Options listOpts = ListView::Options{}
                                         .Width(SizeFill())
                                         .Height(fitHeight ? SizeFit() : SizeFill())
                                         .FlexGrow(fitHeight ? (u16)0 : (u16)1)
                                         .Border(Border(0))
                                         .BackgroundColor(Color{})
                                         .BorderRadius(BorderRadius(0))
                                         .SuppressKeyboardFocusRing(suppressKeyboardFocusRing)
                                         .Size(listSize);

        if (state->_FrameListPadding)
        {
            listOpts.Layout.Padding = *state->_FrameListPadding;
        }

        ListView::Params listParams = params;
        listParams.FilterKeyboard = state->_FrameFilterKeyboard;
        listParams.RevealCursor = reseeded;
        listParams.Submit = state->_FrameResult.Submitted;
        Element& list = ListView::Begin(S("__flv_list"), state->InnerList, listParams, listOpts);
        state->_FrameOuter->DataAs<Result>().Count = params.Rows.Count;
        state->_FrameListStarted = true;
        return list;
    }

    ListView::Result EndList(State* state)
    {
        S_FAIL_IF(!state->_FrameListStarted);

        ListView::Result listResult = ListView::End(state->InnerList);
        state->_FrameResult.Reorder = listResult.Reorder;
        state->_FrameResult.ReorderActive = listResult.ReorderActive;
        auto& data = state->_FrameOuter->DataAs<Result>();
        data.CursorIndex = ListView::CursorIndex(state->InnerList);
        data.FirstVisibleRow = ListView::FirstVisibleRow(state->InnerList);
        data.LastVisibleRow = ListView::LastVisibleRow(state->InnerList);
        if (listResult.ActivatedIndex >= 0)
        {
            state->_FrameResult.ActivatedIndex = listResult.ActivatedIndex;
        }
        state->_FrameListStarted = false;
        return listResult;
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state->_FrameOuter || state->_FrameListStarted, S("FilterableListView: unbalanced End"));
        state->_FrameOuter = nullptr;

        Result result = state->_FrameResult;
        ElementResult base = EndContainer();
        base.Box->DataAs<Result>().Filter = CopyFrameString(FilterText(state));
        static_cast<ElementResult&>(result) = base;
        return result;
    }
}
