#include "loopui/pch.h"
#include "loopui/ui/components/collections/filterable_list_view.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/container.h"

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
        u8 AppearanceApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 _FrameListStarted : 1 = false;
        u8 _FrameReseedCursor : 1 = false;
        u32 LastFrameBuilt = 0;

        Element* _FrameOuter = nullptr;
        Options _FrameOptions = {};
        Input::NavigateInfo _FrameInputNavigate = {};
        Result _FrameResult = {};
    };

    State* MakeState(SArena* arena, u32 inputCapacity)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->FilterInput = TextInput::MakeState(arena, inputCapacity);
        state->InnerList = ListView::MakeState(arena);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        TextInput::ReleaseState(state->FilterInput);
        ListView::ReleaseState(state->InnerList);
    }

    f32 ComputeHeight(const Options& options, const ListView::Model& rows, f32 dividerThickness)
    {
        ComponentSize size = EffectiveComponentSize(options._Size);
        Padding listPadding = options._ListPadding.Or(Padding(CollectionSurfaceInset(size)));
        f32 filterHeight = TextInput::ComputeHeightNoBorder(size, options._ShowCloseButton) + (f32)c_controlBorderWidth;
        return (f32)c_controlBorderFrame + filterHeight + (f32)listPadding.Top + (f32)listPadding.Bottom + ListView::MeasureContentHeight(rows, dividerThickness);
    }

    SString GetFilterText(State* state) { return state ? TextInput::GetText(state->FilterInput) : SString{}; }

    void ClearFilter(State* state)
    {
        if (state) TextInput::Clear(state->FilterInput);
    }

    void RequestFocus(State* state)
    {
        if (state) state->FocusRequested = true;
    }

    i64 FirstVisibleRow(const State* state) { return state && state->_FrameListStarted ? ListView::FirstVisibleRow(state->InnerList) : 0; }

    i64 LastVisibleRow(const State* state) { return state && state->_FrameListStarted ? ListView::LastVisibleRow(state->InnerList) : 0; }

    Element& BeginRow(State* state, const ElementOptions& options) { return ListView::BeginRow(state->InnerList, options); }

    i64 BuildRowCount(const State* state) { return state && state->_FrameListStarted ? ListView::BuildRowCount(state->InnerList) : 0; }

    i64 BuildRowIndex(const State* state, i64 index) { return state && state->_FrameListStarted ? ListView::BuildRowIndex(state->InnerList, index) : -1; }

    Element& BeginRow(State* state, i64 index, const ElementOptions& options) { return ListView::BeginRow(state->InnerList, index, options); }

    ElementResult EndRow(State* state) { return ListView::EndRow(state->InnerList); }

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        state->_FrameOptions = options;
        state->_FrameListStarted = false;
        state->_FrameReseedCursor = false;
        state->_FrameInputNavigate = {};
        state->_FrameResult = {};

        u32 currentFrame = GetCurrentFrame();
        if (state->LastFrameBuilt + 1 < currentFrame)
        {
            state->AppearanceApplied = false;
        }
        state->LastFrameBuilt = currentFrame;

        ElementOptions outerDefaults = Chrome::Surface(Chrome::SurfaceRole::Panel).SuppressKeyboardFocusRing();

        ElementOptions outerOpts = MergeElementOptions(static_cast<const ElementOptions&>(options), outerDefaults);
        outerOpts.Layout.Direction = FlexDirection::Column;
        bool suppressKeyboardFocusRing = outerOpts.Behavior.SuppressKeyboardFocusRing.Or(false);

        Element& outer = BeginContainer<Result>(id, outerOpts);
        outer.DataAs<Result>() = {};
        state->_FrameOuter = &outer;

        BorderRadius outerRadius = outerOpts.Style.BorderRadius.Or(BorderRadius(0));
        TextInput::Options inputOpts = {};
        inputOpts._Size = options._Size;
        inputOpts.Layout.Width = SizeFill();
        inputOpts._Style = FieldStyle::Bare;
        inputOpts.Style.BorderRadius = BorderRadius(outerRadius.TopLeft, outerRadius.TopRight, 0, 0);
        inputOpts.Layout.Border = Border(0, 0, c_controlBorderWidth, 0);
        inputOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
        inputOpts.Behavior.SuppressKeyboardFocusRing = suppressKeyboardFocusRing;
        if (options._Placeholder) inputOpts._Placeholder = options._Placeholder;
        if (options._LeadingIcon) inputOpts._LeadingIcon = options._LeadingIcon;
        if (options._ShowCloseButton)
        {
            inputOpts._TrailingButton = IconId::Close;
            inputOpts._TrailingButtonDivider = true;
        }

        TextInput::Result inputResult = TextInput::Build(S("__flv_filter"), state->FilterInput, inputOpts);
        state->_FrameResult.CloseClicked = inputResult.TrailingButtonClicked;

        bool firstAppearance = !state->AppearanceApplied;
        bool requestFocus = state->FocusRequested || (firstAppearance && options._AutoFocus);
        state->AppearanceApplied = true;
        if (requestFocus && inputResult.Box)
        {
            SetKeyboardFocus(inputResult.Box->ID, KeyboardFocusState::Active);
        }
        state->FocusRequested = false;

        state->_FrameReseedCursor = firstAppearance || inputResult.Changed;
        state->_FrameInputNavigate = inputResult.Navigate.DeltaY != 0 ? inputResult.Navigate : Input::NavigateInfo{};
        state->_FrameResult.FilterChanged = inputResult.Changed;
        state->_FrameResult.Submitted = inputResult.Submitted;
        state->_FrameResult.SubmitModifiers = inputResult.SubmitModifiers;
        state->_FrameResult.Cancelled = inputResult.Cancelled;
        return outer;
    }

    void BeginList(State* state, const ListView::Params& params)
    {
        S_FAIL_IF(state->_FrameListStarted);

        if (state->_FrameReseedCursor)
        {
            ListView::SelectFirstRow(state->InnerList, params.Rows);
        }

        const bool fitHeight = state->_FrameOuter->Layout.Height.Kind == SizeKind::Fit;
        const ComponentSize listSize = EffectiveComponentSize(state->_FrameOptions._Size);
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

        if (state->_FrameOptions._ListPadding)
        {
            listOpts.Layout.Padding = *state->_FrameOptions._ListPadding;
        }

        ListView::Params listParams = params;
        listParams.InitialNavigation = state->_FrameInputNavigate;
        listParams.RevealCursor = state->_FrameReseedCursor;
        listParams.Submit = state->_FrameResult.Submitted;
        ListView::BeginBuild(S("__flv_list"), state->InnerList, listParams, listOpts);
        state->_FrameOuter->DataAs<Result>().Count = params.Rows.Count;
        state->_FrameListStarted = true;
    }

    void EndList(State* state)
    {
        S_FAIL_IF(!state->_FrameListStarted);

        ListView::Result listResult = ListView::EndBuild(state->InnerList);
        state->_FrameResult.Reorder = listResult.Reorder;
        state->_FrameResult.ReorderActive = listResult.ReorderActive;
        auto& data = state->_FrameOuter->DataAs<Result>();
        data.CursorIndex = ListView::GetCursorIndex(state->InnerList);
        data.FirstVisibleRow = ListView::FirstVisibleRow(state->InnerList);
        data.LastVisibleRow = ListView::LastVisibleRow(state->InnerList);
        if (listResult.ActivatedIndex >= 0)
        {
            state->_FrameResult.ActivatedIndex = listResult.ActivatedIndex;
        }
        state->_FrameListStarted = false;
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(state->_FrameListStarted);

        Result result = state->_FrameResult;
        ElementResult base = EndContainer();
        base.Box->DataAs<Result>().Filter = CopyFrameString(GetFilterText(state));
        base.Submitted = result.Submitted;
        base.SubmitModifiers = result.SubmitModifiers;
        base.Cancelled = result.Cancelled;
        static_cast<ElementResult&>(result) = base;
        return result;
    }
}
