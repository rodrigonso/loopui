#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/command_palette.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/composites/collections/filterable_list_view.h"

#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/chrome.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/controls/text_input.h"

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
        Modal::State Modal = {};
        TextInput::State* Filter = nullptr;
        ListView::State* List = nullptr;

        u32 PageStack[MaxPageDepth] = {};
        u32 PageDepth = 1;

        FilterableListView::Internal::FilterSession FilterSession = {};

        ElementID FilterElementID = 0;

        u8 _FrameBackRequested : 1 = false;
        u8 _FrameBackspaceOnEmpty : 1 = false;
        u8 _FrameCompletionRequested : 1 = false;
        u8 _FrameCloseClicked : 1 = false;
        u8 _FrameEscaped : 1 = false;
        u8 _FrameEmitted : 1 = false;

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
        state->Filter = TextInput::MakeState(arena, inputCapacity);
        state->List = ListView::MakeState(arena);
        state->PageStack[0] = 0;
        state->PageDepth = 1;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        Overlay::Reset(&state->Modal);
        TextInput::ReleaseState(state->Filter);
        ListView::ReleaseState(state->List);
    }

    bool IsOpen(State* state) { return state && Overlay::IsOpen(&state->Modal); }

    u32 CurrentPage(const State* state)
    {
        if (!state || state->PageDepth == 0) return 0;
        return state->PageStack[state->PageDepth - 1];
    }

    SString FilterText(State* state) { return state ? TextInput::Text(state->Filter) : SString{}; }

    void SetFilterText(State* state, const SChar* text)
    {
        if (!state) return;
        TextInput::SetText(state->Filter, text, text ? (u32)SStr_Length(text) : 0);
    }

    ListView::State* List(State* state) { return state ? state->List : nullptr; }

    static void ResetInput(State* state)
    {
        TextInput::Clear(state->Filter);
        state->FilterSession.FocusRequested = true;
        state->FilterSession.AppearanceApplied = false;
    }

    void DrillIn(State* state, u32 pageId)
    {
        if (!state || state->PageDepth >= MaxPageDepth) return;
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

    void Open(State* state, u32 rootPageID) { OpenToPath(state, &rootPageID, 1); }

    void OpenToPath(State* state, const u32* pagePath, u32 pathCount)
    {
        if (!state) return;
        const u32 defaultRoot = 0;
        if (!pagePath || pathCount == 0)
        {
            pagePath = &defaultRoot;
            pathCount = 1;
        }
        if (pathCount > MaxPageDepth) pathCount = MaxPageDepth;

        for (u32 i = 0; i < pathCount; i++) state->PageStack[i] = pagePath[i];
        state->PageDepth = pathCount;
        ResetInput(state);
        Overlay::Open(&state->Modal);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Modal);
    }

    static bool TakeCompletionGesture(State* state)
    {
        Element* filter = GetElement(state->FilterElementID);
        if (!filter || !filter->Behavior.CaptureTab) return false;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind == EventKind::Action && evt->Action == Input::Builtins::FocusNext)
            {
                ConsumeEvent(evt);
                return true;
            }
        }
        return false;
    }

    static void PeekFrameEvents(State* state, const Options& options)
    {
        if (!TextInput::IsFocused(state->Filter)) return;

        if (options.Behavior.CaptureTab.Or(false) && TakeCompletionGesture(state))
        {
            state->_FrameCompletionRequested = true;
        }

        if (!SString_IsEmpty(TextInput::Text(state->Filter))) return;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind != EventKind::Action) continue;
            if (evt->Semantics.Kind == Input::Semantic::Edit && evt->Semantics.Op == Input::EditOp::Delete && evt->Semantics.DeltaX < 0)
            {
                state->_FrameBackspaceOnEmpty = true;
                ConsumeEvent(evt);
            }
        }
    }

    ListView::State* Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        state->_FrameBackRequested = false;
        state->_FrameBackspaceOnEmpty = false;
        state->_FrameCompletionRequested = false;
        state->_FrameCloseClicked = false;
        state->_FrameEscaped = false;
        state->_FrameEmitted = false;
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

        const bool open = Modal::Begin(id, &state->Modal,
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
        if (!open) return nullptr;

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
        Element& outer = BeginContainer<Result>(S("__cp_content"), MergeElementOptions(options, contentDefaults));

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
                .CaptureTab = options.Behavior.CaptureTab.Or(false),
            });
        if (bar.Input.Box) state->FilterElementID = bar.Input.Box->ID;
        state->_FrameBackRequested = bar.Input.LeadingButtonClicked;
        state->_FrameCloseClicked = bar.Input.TrailingButtonClicked;
        state->_FrameResult.FilterChanged = bar.Input.Changed;
        state->_FrameResult.Submitted = bar.Input.Submitted;
        state->_FrameEscaped = bar.Input.Cancelled;
        state->_FrameResult.SubmitModifiers = bar.Input.SubmitModifiers;

        if (bar.ReseedCursor) ListView::SelectFirstRow(state->List, params.Rows);

        ListView::Params listParams = {};
        listParams.Rows = params.Rows;
        listParams.DividerThickness = params.DividerThickness;
        listParams.DividerColor = params.DividerColor;
        listParams.InitialNavigation = bar.Navigate;
        listParams.RevealCursor = bar.ReseedCursor;
        listParams.Submit = state->_FrameResult.Submitted;

        ListView::Begin(S("__cp_list"), state->List, listParams,
            ListView::Options{}
                .Width(SizeFill())
                .Height(SizeFit())
                .Border(Border(0))
                .BackgroundColor(Color{})
                .BorderRadius(BorderRadius(0))
                .SuppressKeyboardFocusRing()
                .Size(size));

        return state->List;
    }

    Result End(State* state)
    {
        if (!state->_FrameEmitted)
        {
            Modal::Result modalResult = Modal::End(&state->Modal);
            Result closed = {};
            closed.Cancelled = modalResult.Closed;
            return closed;
        }

        ListView::Result listResult = ListView::End(state->List);
        ElementResult content = EndContainer();
        auto& data = content.Box->DataAs<Result>();
        data.Filter = CopyFrameString(FilterText(state));
        data.CursorIndex = ListView::CursorIndex(state->List);
        Modal::Result modalResult = Modal::End(&state->Modal);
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
