#include "loopui/pch.h"
#include "loopui/ui/components/collections/command_palette.h"
#include "loopui/ui/components/collections/filterable_list_view.h"

#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/modal.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/input/builtin_actions.h"

namespace UI::CommandPalette
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("filter"), CaptureString(arena, data.Filter));
        Json::ObjectSet(arena, &value, S("page"), Json::MakeNumber(data.Page));
        Json::ObjectSet(arena, &value, S("depth"), Json::MakeNumber(data.Depth));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("cursorIndex"), Json::MakeNumber((f64)data.CursorIndex));
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        return value;
    }

    struct State
    {
        Modal::State* Modal = nullptr;
        TextInput::State* Filter = nullptr;
        ListView::State* List = nullptr;

        u32 PageStack[c_maxPageDepth] = {};
        u32 PageDepth = 1;

        FilterableListView::Internal::FilterSession FilterSession = {};

        ElementID FilterElementId = 0;

        u8 _FrameBackRequested : 1 = false;
        u8 _FrameBackspaceOnEmpty : 1 = false;
        u8 _FrameCompletionRequested : 1 = false;
        u8 _FrameCloseClicked : 1 = false;
        u8 _FrameEscaped : 1 = false;
        u8 _FrameEmitted : 1 = false;
        u8 _FrameReseedCursor : 1 = false;

        Input::NavigateInfo _FrameNavigate = {};
        Result _FrameResult = {};
    };

    namespace
    {
        constexpr u16 c_defaultWidthDesign = 800;
        constexpr u16 c_viewportMarginDesign = 140;
        constexpr i32 c_viewportHeightPercent = 80;
    }

    State* MakeState(SArena* arena, u32 inputCapacity)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Modal = Modal::MakeState(arena);
        state->Filter = TextInput::MakeState(arena, inputCapacity);
        state->List = ListView::MakeState(arena);
        state->PageStack[0] = 0;
        state->PageDepth = 1;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        Modal::ReleaseState(state->Modal);
        TextInput::ReleaseState(state->Filter);
        ListView::ReleaseState(state->List);
    }

    bool IsOpen(State* state) { return state && Modal::IsOpen(state->Modal); }

    u32 CurrentPage(const State* state)
    {
        if (!state || state->PageDepth == 0) return 0;
        return state->PageStack[state->PageDepth - 1];
    }

    SString GetFilterText(State* state) { return state ? TextInput::GetText(state->Filter) : SString{}; }

    void SetFilterText(State* state, const SChar* text)
    {
        if (!state) return;
        TextInput::SetText(state->Filter, text, text ? (u32)SStr_Length(text) : 0);
    }

    i64 Cursor(const State* state) { return state ? ListView::GetCursorIndex(state->List) : -1; }

    i64 FirstVisibleRow(const State* state) { return state && state->_FrameEmitted ? ListView::FirstVisibleRow(state->List) : 0; }

    i64 LastVisibleRow(const State* state) { return state && state->_FrameEmitted ? ListView::LastVisibleRow(state->List) : 0; }

    static void ResetInput(State* state)
    {
        TextInput::Clear(state->Filter);
        state->FilterSession.FocusRequested = true;
        state->FilterSession.AppearanceApplied = false;
    }

    void DrillIn(State* state, u32 pageId)
    {
        if (!state || state->PageDepth >= c_maxPageDepth) return;
        state->PageStack[state->PageDepth++] = pageId;
        ResetInput(state);
    }

    bool DrillOut(State* state)
    {
        if (!state || state->PageDepth <= 1) return false;
        state->PageDepth--;
        ResetInput(state);
        return true;
    }

    bool NavigateToPage(State* state, u32 pageId)
    {
        if (!state) return false;
        for (u32 i = 0; i < state->PageDepth; i++)
        {
            if (state->PageStack[i] != pageId) continue;
            if (i + 1 != state->PageDepth)
            {
                state->PageDepth = i + 1;
                ResetInput(state);
            }
            return true;
        }
        return false;
    }

    void Open(State* state, u32 rootPageId)
    {
        if (!state) return;
        state->PageStack[0] = rootPageId;
        state->PageDepth = 1;
        ResetInput(state);
        Modal::Open(state->Modal);
    }

    void OpenToPath(State* state, const u32* pagePath, u32 pathCount)
    {
        if (!state) return;
        if (!pagePath || pathCount == 0)
        {
            Open(state, 0);
            return;
        }
        if (pathCount > c_maxPageDepth) pathCount = c_maxPageDepth;

        for (u32 i = 0; i < pathCount; i++) state->PageStack[i] = pagePath[i];
        state->PageDepth = pathCount;
        ResetInput(state);
        Modal::Open(state->Modal);
    }

    void Close(State* state)
    {
        if (!state) return;
        Modal::Close(state->Modal);
    }

    static bool TakeCompletionGesture(State* state)
    {
        if (!state->FilterElementId.IsValid()) return false;

        bool taken = false;
        PushKeyboardCapture(state->FilterElementId);
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind != EventKind::Action) continue;
            if (evt->Action != Input::Builtins::Get().FocusNext) continue;
            ConsumeEvent(evt);
            taken = true;
            break;
        }
        PopKeyboardCapture();
        return taken;
    }

    static void PeekFrameEvents(State* state, const Options& options)
    {
        bool filterFocused = TextInput::IsFocused(state->Filter);
        bool filterEmpty = SString_IsEmpty(TextInput::GetText(state->Filter));

        if (options._CaptureTab && filterFocused && TakeCompletionGesture(state))
        {
            state->_FrameCompletionRequested = true;
        }

        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind != EventKind::Action) continue;

            if (filterFocused && filterEmpty && evt->Semantics.Kind == Input::Semantic::Edit && evt->Semantics.Op == Input::EditOp::Delete
                && evt->Semantics.DeltaX < 0)
            {
                state->_FrameBackspaceOnEmpty = true;
                ConsumeEvent(evt);
            }
        }
    }

    bool BeginBuild(const SChar* id, State* state, const Params& params, const Options& options)
    {
        state->_FrameBackRequested = false;
        state->_FrameBackspaceOnEmpty = false;
        state->_FrameCompletionRequested = false;
        state->_FrameCloseClicked = false;
        state->_FrameEscaped = false;
        state->_FrameEmitted = false;
        state->_FrameNavigate = {};
        state->_FrameResult = {};

        u16 widthSp = params.WidthSp ? params.WidthSp : c_defaultWidthDesign;
        i32 modalMaxHeight;
        if (params.MaxHeightPx)
        {
            modalMaxHeight = (i32)params.MaxHeightPx;
        }
        else
        {
            i32 viewportHeight = (i32)GetWindowSize().Height;
            modalMaxHeight = max(1, min(viewportHeight * c_viewportHeightPercent / 100, viewportHeight - (i32)Sp(c_viewportMarginDesign)));
        }

        const bool open = Modal::BeginBuild(id, state->Modal,
            Modal::Options{}
                .Padding(Padding(0))
                .Border(Border(0))
                .BackgroundColor(Color{})
                .Frost(false)
                .BorderRadius(BorderRadius(Theme::PanelRadius()))
                .Width(SizeFit())
                .MaxHeight(SizePixels((u16)modalMaxHeight))
                .Scrim(false)
                .LightDismiss(true));
        if (!open) return false;

        state->_FrameEmitted = true;

        PeekFrameEvents(state, options);

        ComponentSize size = EffectiveComponentSize(options._Size);

        ElementOptions contentDefaults = Chrome::Surface(Chrome::SurfaceRole::Floating)
                                             .Column()
                                             .Gap(0)
                                             .Width(SizePixels(Sp(widthSp)))
                                             .Height(SizeFit())
                                             .MaxHeight(SizePixels((u16)modalMaxHeight))
                                             .Overflow(Overflow::Hidden)
                                             .SuppressKeyboardFocusRing();
        contentDefaults.Style.Shadow = {};
        Element& outer = BeginContainer<Result>(S("__cp_content"), MergeElementOptions(static_cast<const ElementOptions&>(options), contentDefaults));

        outer.DataAs<Result>() = { {}, CurrentPage(state), state->PageDepth, params.Rows.Count, -1, IsOpen(state) };
        bool drilledIn = state->PageDepth > 1;

        const FilterableListView::Internal::FilterBarResult bar = FilterableListView::Internal::BuildFilterBar(
            S("__cp_filter"), state->Filter, &state->FilterSession,
            {
                .Size = options._Size,
                .Placeholder = params.Placeholder,
                .LeadingIcon = drilledIn ? Icons::Icon{} : options._LeadingIcon,
                .LeadingButton = drilledIn ? Icons::Icon(IconId::Back) : Icons::Icon{},
                .Radius = BorderRadius(0),
                .ShowCloseButton = options._ShowCloseButton,
                .AutoFocus = options._AutoFocus,
                .SuppressKeyboardFocusRing = true,
                .CaptureTab = options._CaptureTab,
            });
        if (bar.Input.Box) state->FilterElementId = bar.Input.Box->ID;
        state->_FrameBackRequested = bar.Input.LeadingButtonClicked;
        state->_FrameCloseClicked = bar.Input.TrailingButtonClicked;
        state->_FrameReseedCursor = bar.ReseedCursor;
        state->_FrameResult.FilterChanged = bar.Input.Changed;
        state->_FrameResult.Submitted = bar.Input.Submitted;
        state->_FrameEscaped = bar.Input.Cancelled;
        state->_FrameResult.SubmitModifiers = bar.Input.SubmitModifiers;
        state->_FrameNavigate = bar.Navigate;

        if (state->_FrameReseedCursor) ListView::SelectFirstRow(state->List, params.Rows);

        ListView::Params listParams = {};
        listParams.Rows = params.Rows;
        listParams.DividerThickness = params.DividerThickness;
        listParams.DividerColor = params.DividerColor;
        listParams.InitialNavigation = state->_FrameNavigate;
        listParams.RevealCursor = state->_FrameReseedCursor;
        listParams.Submit = state->_FrameResult.Submitted;

        ListView::BeginBuild(S("__cp_list"), state->List, listParams,
            ListView::Options{}
                .Width(SizeFill())
                .Height(SizeFit())
                .Border(Border(0))
                .BackgroundColor(Color{})
                .BorderRadius(BorderRadius(0))
                .SuppressKeyboardFocusRing()
                .Size(size));

        return true;
    }

    Element& BeginRow(State* state, const ElementOptions& options) { return ListView::BeginRow(state->List, options); }

    ElementResult EndRow(State* state) { return ListView::EndRow(state->List); }

    Result EndBuild(State* state)
    {
        if (!state->_FrameEmitted)
        {
            Modal::Result modalResult = Modal::EndBuild(state->Modal);
            Result closed = {};
            closed.Cancelled = modalResult.Closed;
            return closed;
        }

        ListView::Result listResult = ListView::EndBuild(state->List);
        ElementResult content = EndContainer();
        auto& data = content.Box->DataAs<Result>();
        data.Filter = CopyFrameString(GetFilterText(state));
        data.CursorIndex = Cursor(state);
        Modal::Result modalResult = Modal::EndBuild(state->Modal);
        data.Open = IsOpen(state);

        Result result = state->_FrameResult;
        result.ActivatedIndex = listResult.ActivatedIndex;
        result.CompletionRequested = state->_FrameCompletionRequested;

        if (modalResult.Closed)
        {
            result.Cancelled = true;
            return result;
        }

        if (state->_FrameCloseClicked)
        {
            Close(state);
            result.Cancelled = true;
        }
        else if (state->_FrameBackRequested)
        {
            DrillOut(state);
        }
        else if (state->_FrameEscaped)
        {
            if (!DrillOut(state))
            {
                Close(state);
                result.Cancelled = true;
            }
        }
        else if (state->_FrameBackspaceOnEmpty)
        {
            DrillOut(state);
        }

        return result;
    }
}
