#include "loopui/pch.h"
#include "loopui/ui/components/collections/command_palette.h"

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
        u32 PageDepth = 1; // PageStack[0] is always the root

        u8 AppearanceApplied : 1 = false;
        u8 FocusRequested : 1 = false;

        // Resolved when the filter builds, so a Peek can name it a frame later.
        ElementID FilterElementId = 0;

        // Frame-scoped, all set in BeginBuild and consumed by EndBuild.
        u8 _FrameBackRequested : 1 = false;
        u8 _FrameBackspaceOnEmpty : 1 = false;
        u8 _FrameCompletionRequested : 1 = false;
        u8 _FrameCloseClicked : 1 = false;
        u8 _FrameEscaped : 1 = false;
        u8 _FrameReseedCursor : 1 = false;
        u16 _FrameSubmitModifiers = 0;
        u32 LastFrameBuilt = 0;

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

    i64 FirstVisibleRow(const State* state) { return state ? ListView::FirstVisibleRow(state->List) : 0; }

    i64 LastVisibleRow(const State* state) { return state ? ListView::LastVisibleRow(state->List) : 0; }

    // Reset the filter/cursor/focus so a freshly-shown page starts clean. The cursor cannot be
    // set here -- the row model for the new page does not exist yet -- so it is reseeded from
    // the model on the next build instead.
    static void ResetInput(State* state)
    {
        TextInput::Clear(state->Filter);
        state->FocusRequested = true;
        state->AppearanceApplied = false;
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

    // Tab reaches an application only as the locked nav.focusNext action. The filter claims it by
    // declaring KeyboardCapture::FocusNav, which stops navigation consuming it and makes it visible
    // here. Scoped narrowly rather than around the whole peek: an Activate-reserved action like
    // Accept would be hidden by this mask, and the loop below still needs to see it.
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

    // Three gestures the filter field would otherwise swallow without reporting. Reading them off
    // the queue before the field builds is the only place they are still visible; Accept is left
    // unconsumed so the field still reports Submitted, while Backspace-on-empty and Tab are consumed
    // because the palette is handling them instead of the field.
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

            if (evt->Semantics.Kind == Input::Semantic::Accept)
            {
                state->_FrameSubmitModifiers = evt->Modifiers;
                continue;
            }

            // A backwards character delete on an already-empty filter is the drill-out gesture.
            if (filterFocused && filterEmpty && evt->Semantics.Kind == Input::Semantic::Edit && evt->Semantics.Op == Input::EditOp::Delete
                && evt->Semantics.DeltaX < 0)
            {
                state->_FrameBackspaceOnEmpty = true;
                ConsumeEvent(evt);
            }
        }
    }

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options)
    {
        state->_FrameBackRequested = false;
        state->_FrameBackspaceOnEmpty = false;
        state->_FrameCompletionRequested = false;
        state->_FrameCloseClicked = false;
        state->_FrameEscaped = false;
        state->_FrameNavigate = {};
        state->_FrameSubmitModifiers = 0;
        state->_FrameResult = {};

        // A palette that was closed and reopened must autofocus and reseed again.
        u32 currentFrame = GetCurrentFrame();
        if (state->LastFrameBuilt + 1 < currentFrame) state->AppearanceApplied = false;
        state->LastFrameBuilt = currentFrame;

        PeekFrameEvents(state, options);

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

        Modal::BeginBuild(id, state->Modal,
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

        ComponentSize size = EffectiveComponentSize(options._Size);

        // The modal around the content casts the shadow; the content is the floating surface.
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

        TextInput::Options inputOpts = {};
        inputOpts._Size = options._Size;
        inputOpts.Layout.Width = SizeFill();
        inputOpts._Style = FieldStyle::Bare;
        inputOpts.Layout.Border = Border(0, 0, c_controlBorderWidth, 0);
        inputOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
        inputOpts.Style.BorderRadius = BorderRadius(0);
        inputOpts.Behavior.SuppressKeyboardFocusRing = true;
        if (options._CaptureTab) inputOpts.Behavior.KeyboardCapture = Input::KeyboardCapture::FocusNav;
        inputOpts._Placeholder = params.Placeholder;
        if (drilledIn) inputOpts._LeadingButton = IconId::Back;
        else inputOpts._LeadingIcon = options._LeadingIcon;
        if (options._ShowCloseButton)
        {
            inputOpts._TrailingButton = IconId::Close;
            inputOpts._TrailingButtonDivider = true;
        }

        TextInput::Result inputResult = TextInput::Build(S("__cp_filter"), state->Filter, inputOpts);
        if (inputResult.Box) state->FilterElementId = inputResult.Box->ID;
        state->_FrameBackRequested = inputResult.LeadingButtonClicked;
        state->_FrameCloseClicked = inputResult.TrailingButtonClicked;

        bool firstAppearance = !state->AppearanceApplied;
        bool requestFocus = state->FocusRequested || (firstAppearance && options._AutoFocus);
        state->AppearanceApplied = true;
        state->FocusRequested = false;
        if (requestFocus && inputResult.Box)
        {
            SetKeyboardFocus(inputResult.Box->ID, KeyboardFocusState::Active);
        }

        state->_FrameReseedCursor = firstAppearance || inputResult.Changed;
        state->_FrameResult.FilterChanged = inputResult.Changed;
        state->_FrameResult.Submitted = inputResult.Submitted;
        state->_FrameEscaped = inputResult.Cancelled;
        state->_FrameResult.SubmitModifiers = inputResult.Submitted ? state->_FrameSubmitModifiers : (u16)0;

        // The field owns keyboard focus for the whole palette, so arrow keys reach it rather
        // than the list. Forwarding its vertical navigation is what drives the list cursor.
        state->_FrameNavigate = inputResult.Navigate.DeltaY != 0 ? inputResult.Navigate : Input::NavigateInfo{};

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

        return outer;
    }

    Element& BeginRow(State* state, const ElementOptions& options) { return ListView::BeginRow(state->List, options); }

    ElementResult EndRow(State* state) { return ListView::EndRow(state->List); }

    Result EndBuild(State* state)
    {
        ListView::Result listResult = ListView::EndBuild(state->List);
        ElementResult content = EndContainer(); // __cp_content
        auto& data = content.Box->DataAs<Result>();
        data.Filter = CopyFrameString(GetFilterText(state));
        data.CursorIndex = Cursor(state);
        Modal::Result modalResult = Modal::EndBuild(state->Modal);
        data.Open = IsOpen(state);

        Result result = state->_FrameResult;
        result.ActivatedIndex = listResult.ActivatedIndex;
        result.CompletionRequested = state->_FrameCompletionRequested;

        // The backdrop already dismissed the palette; nothing left to navigate.
        if (modalResult.Closed)
        {
            result.Cancelled = true;
            return result;
        }

        // Uniform dismissal navigation. These gestures are mutually exclusive with a positive
        // commit (click/Enter) in the same frame, so the caller's commit dispatch never collides
        // with the drill-out/close handled here.
        if (state->_FrameCloseClicked)
        {
            // The explicit close button always dismisses the whole palette.
            Close(state);
            result.Cancelled = true;
        }
        else if (state->_FrameBackRequested)
        {
            DrillOut(state);
        }
        else if (state->_FrameEscaped)
        {
            // Escape drills out one level; at the root it closes.
            if (!DrillOut(state))
            {
                Close(state);
                result.Cancelled = true;
            }
        }
        else if (state->_FrameBackspaceOnEmpty)
        {
            // Backspace on an empty filter drills out (no-op at the root).
            DrillOut(state);
        }

        return result;
    }
}
