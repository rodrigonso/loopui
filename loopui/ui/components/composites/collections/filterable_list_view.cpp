#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/filterable_list_view_internal.h"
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
        Internal::FilterSession FilterSession = {};
        u8 _FrameListStarted : 1 = false;

        Element* _FrameOuter = nullptr;
        Opt<ComponentSize> _FrameSize = {};
        Opt<Padding> _FrameListPadding = {};
        Input::NavigateInfo _FrameInputNavigate = {};
        Result _FrameResult = {};
    };

    Internal::FilterBarResult Internal::BuildFilterBar(const SChar* id, TextInput::State* input, FilterSession* session,
        const FilterBarParams& params)
    {
        const u32 currentFrame = GetCurrentFrame();
        if (session->LastFrameBuilt + 1 < currentFrame) session->AppearanceApplied = false;
        session->LastFrameBuilt = currentFrame;

        TextInput::Options inputOpts = {};
        inputOpts._Size = params.Size;
        inputOpts.Layout.Width = SizeFill();
        inputOpts._Style = FieldStyle::Bare;
        inputOpts.Style.BorderRadius = params.Radius;
        inputOpts.Layout.Border = Border(0, 0, c_controlBorderWidth, 0);
        inputOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
        inputOpts.Behavior.SuppressKeyboardFocusRing = params.SuppressKeyboardFocusRing;
        if (params.CaptureTab) inputOpts.Behavior.CaptureTab = true;
        if (params.Placeholder) inputOpts._Placeholder = params.Placeholder;
        if (params.LeadingButton) inputOpts._LeadingButton = params.LeadingButton;
        else if (params.LeadingIcon) inputOpts._LeadingIcon = params.LeadingIcon;
        if (params.ShowCloseButton)
        {
            inputOpts._TrailingButton = IconId::Close;
            inputOpts._TrailingButtonDivider = true;
        }

        FilterBarResult out = {};
        out.Input = TextInput::Build(id, input, inputOpts);

        const bool firstAppearance = !session->AppearanceApplied;
        const bool requestFocus = session->FocusRequested || (firstAppearance && params.AutoFocus);
        session->AppearanceApplied = true;
        session->FocusRequested = false;
        if (requestFocus && out.Input.Box)
        {
            SetKeyboardFocus(out.Input.Box->ID, KeyboardFocusState::Active);
        }

        if (firstAppearance || out.Input.Changed) session->ReseedPending = true;
        out.Navigate = out.Input.Navigate.DeltaY != 0 ? out.Input.Navigate : Input::NavigateInfo{};
        return out;
    }

    bool Internal::ApplyPendingCursorReseed(FilterSession* session, ListView::State* list, const ListView::Model& rows, bool defer)
    {
        if (!session->ReseedPending || defer) return false;
        if (ListView::SelectFirstRow(list, rows))
        {
            session->ReseedPending = false;
            return true;
        }
        return false;
    }

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::FilterableListView::State");
    }

    State* MakeState(u32 inputCapacity)
    {
        State* state = g_statePool.Alloc();
        state->FilterInput = TextInput::MakeState(inputCapacity);
        state->InnerList = ListView::MakeState();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        TextInput::ReleaseState(state->FilterInput);
        ListView::ReleaseState(state->InnerList);
        g_statePool.Free(state);
    }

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
        state->_FrameSize = options._Size;
        state->_FrameListPadding = options._ListPadding;
        state->_FrameListStarted = false;
        state->_FrameInputNavigate = {};
        state->_FrameResult = {};

        ElementOptions outerDefaults = Chrome::Surface(Chrome::SurfaceRole::Panel).SuppressKeyboardFocusRing();

        ElementOptions outerOpts = MergeElementOptions(options, outerDefaults);
        outerOpts.Layout.Direction = FlexDirection::Column;
        bool suppressKeyboardFocusRing = outerOpts.Behavior.SuppressKeyboardFocusRing.Or(false);

        Element& outer = BeginContainer<Result>(id, outerOpts);
        outer.DataAs<Result>() = {};
        state->_FrameOuter = &outer;

        BorderRadius outerRadius = outerOpts.Style.BorderRadius.Or(BorderRadius(0));
        const Internal::FilterBarResult bar = Internal::BuildFilterBar(S("__flv_filter"), state->FilterInput, &state->FilterSession,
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
        state->_FrameInputNavigate = bar.Navigate;
        state->_FrameResult.FilterChanged = bar.Input.Changed;
        state->_FrameResult.Submitted = bar.Input.Submitted;
        state->_FrameResult.SubmitModifiers = bar.Input.SubmitModifiers;
        state->_FrameResult.Cancelled = bar.Input.Cancelled;
        return outer;
    }

    ListView::State* BeginList(State* state, const ListView::Params& params)
    {
        S_FAIL_IF(state->_FrameListStarted);

        const bool reseeded = Internal::ApplyPendingCursorReseed(&state->FilterSession, state->InnerList, params.Rows, false);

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
        listParams.InitialNavigation = state->_FrameInputNavigate;
        listParams.RevealCursor = reseeded;
        listParams.Submit = state->_FrameResult.Submitted;
        ListView::Begin(S("__flv_list"), state->InnerList, listParams, listOpts);
        state->_FrameOuter->DataAs<Result>().Count = params.Rows.Count;
        state->_FrameListStarted = true;
        return state->InnerList;
    }

    void EndList(State* state)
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
    }

    Result End(State* state)
    {
        S_FAIL_IF(state->_FrameListStarted);

        Result result = state->_FrameResult;
        ElementResult base = EndContainer();
        base.Box->DataAs<Result>().Filter = CopyFrameString(FilterText(state));
        base.Submitted = result.Submitted;
        base.SubmitModifiers = result.SubmitModifiers;
        base.Cancelled = result.Cancelled;
        static_cast<ElementResult&>(result) = base;
        return result;
    }
}
