#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/ui_internal.h"

namespace UI::ChatView
{
    struct State
    {
        ListCore::State* Core = nullptr;
        f32 PendingScroll = 0.0f;
        i8 PendingEdge = 0;
        u64 PendingRow = 0;
        RowAlignment PendingAlignment = RowAlignment::Start;
        ElementID RevealedFocus = {};

        struct BuildFrame
        {
            i64 Count = 0;
            u16 PaddingTop = 0;
            u16 PaddingBottom = 0;
            i64 RequestedRow = -1;
            i64 CurrentRow = -1;
        } Frame;
    };

    namespace
    {
        void DestroyState(State* state) { ListCore::ReleaseState(state->Core); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::ChatView::State");

        void TakeScrollKeys(State* state)
        {
            const Element* scroll = ListCore::ScrollElement(state->Core);
            if (UI::Internal::KeyScrollTarget(scroll) != scroll) return;
            const f32 page = ListCore::ViewportExtent(state->Core, FlexDirection::Column) - state->Frame.PaddingTop - state->Frame.PaddingBottom;
            for (Event* event = nullptr; NextEvent(&event);)
            {
                UI::Internal::ScrollKey key = {};
                if (!UI::Internal::ResolveScrollKey(*event, max(page, 1.0f), &key)) continue;
                if (!key.Edge && key.Y == 0.0f) continue;
                state->PendingScroll = key.Edge ? 0.0f : state->PendingScroll + key.Y;
                if (key.Edge) state->PendingEdge = key.Edge;
                ConsumeEvent(event);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
        }

        void RevealKeyboardFocus(State* state)
        {
            const ElementID focus = GetKeyboardFocus().TargetID;
            if (focus == state->RevealedFocus) return;
            state->RevealedFocus = focus;
            if (!IsKeyboardModality()) return;

            const Element* scroll = ListCore::ScrollElement(state->Core);
            const Element* target = GetElement(focus);
            const Element* ancestor = VisualParentOf(target);
            while (ancestor && ancestor != scroll) ancestor = VisualParentOf(ancestor);
            if (!ancestor) return;

            const Rect32 box = UI::Internal::WindowRect(target, target->Geometry.BorderRect);
            const Rect32 view = UI::Internal::WindowRect(scroll, scroll->Geometry.ContentRect);
            const i32 above = box.Top - view.Top - state->Frame.PaddingTop, below = box.Bottom - view.Bottom + state->Frame.PaddingBottom;
            if ((above < 0) == (below > 0)) return;
            state->PendingScroll += (f32)(above < 0 ? max(above, below) : min(above, below));
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void ApplyPendingScroll(ListCore::State* core, void* context)
        {
            State* state = (State*)context;
            if (state->PendingRow) ListCore::ScrollToRow(core, state->PendingRow, state->PendingAlignment == RowAlignment::End);
            if (state->PendingEdge > 0) ListCore::ScrollToEnd(core);
            else if (state->PendingEdge < 0) ListCore::ScrollVertical(core, -ListCore::ContentHeight(core), false);
            if (state->PendingScroll != 0.0f) ListCore::ScrollVertical(core, state->PendingScroll, true);
            state->PendingScroll = 0.0f;
            state->PendingEdge = 0;
            state->PendingRow = 0;
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("firstVisibleRow"), Json::MakeNumber((f64)data.FirstVisibleRow));
        Json::ObjectSet(arena, &value, S("lastVisibleRow"), Json::MakeNumber((f64)data.LastVisibleRow));
        Json::ObjectSet(arena, &value, S("atEnd"), Json::MakeBool(data.AtEnd));
        return value;
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Core = ListCore::MakeState();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (state) g_statePool.Free(state);
    }

    void ScrollToEnd(State* state)
    {
        state->PendingScroll = 0.0f;
        state->PendingEdge = 1;
        state->PendingRow = 0;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void ScrollToRow(State* state, u64 key, RowAlignment alignment)
    {
        state->PendingScroll = 0.0f;
        state->PendingEdge = 0;
        state->PendingRow = key;
        state->PendingAlignment = alignment;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(params.Count < 0 || (params.Count > 0 && !params.KeyAt), S("ChatView needs KeyAt"));

        ElementOptions outerOptions = options.WithDefaults(
            ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Row().Overflow(Overflow::Hidden).KeyboardActivatable());
        ElementOptions scrollOptions = {};
        scrollOptions.Behavior = UI::Internal::TakeFocusOptions(outerOptions.Behavior);
        Element& outer = MakeElement<Result>(id, outerOptions);
        BeginParent(&outer);

        state->Frame = { .Count = params.Count, .PaddingTop = options._PaddingTop, .PaddingBottom = options._PaddingBottom };
        ListCore::Begin(S("__chat_scroll"), state->Core,
            {
                .ItemCount = params.Count,
                .RowHeight = (f32)options._EstimatedRowHeight.Or(Sp(80)),
                .RowGap = options._RowGap.Or(Sp(Theme::Spacing::L)),
                .PaddingTop = options._PaddingTop,
                .PaddingBottom = options._PaddingBottom,
                .RowKeyAt = params.KeyAt,
                .RowKeyContext = params.KeyContext,
            },
            {
                .ScrollOptions = scrollOptions,
                .BeforeResolve = ApplyPendingScroll,
                .BeforeResolveContext = state,
            });
        return outer;
    }

    bool NextRow(State* state, i64* rowIndex)
    {
        S_FAIL_IF(state->Frame.RequestedRow >= 0, S("ChatView: build the row from NextRow before asking for another"));
        if (!ListCore::NextMeasuredRow(state->Core, rowIndex)) return false;
        state->Frame.RequestedRow = *rowIndex;
        return true;
    }

    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options)
    {
        S_FAIL_IF(rowIndex < 0 || rowIndex != state->Frame.RequestedRow, S("ChatView: BeginRow takes the row from NextRow"));
        S_FAIL_IF(state->Frame.CurrentRow >= 0, S("ChatView: missing EndRow"));
        state->Frame.CurrentRow = rowIndex;

        ElementOptions rowOptions = options.WithDefaults(ElementOptions{}.Width(SizeFill()).Height(SizeFit()).Column());


        const u64 key = ListCore::MeasuredRowKey(state->Core, rowIndex);
        Element& row = MakeElement<Collections::RowResult>(S("__row"), key, rowOptions);
        row.DataAs<Collections::RowResult>() = { .Key = key, .Index = rowIndex };
        BeginParent(&row);
        return row;
    }

    ElementResult EndRow(State* state)
    {
        Element* row = GetCurrentParent();
        S_FAIL_IF(state->Frame.CurrentRow < 0 || !row->Is<Collections::RowResult>(), S("ChatView: unmatched EndRow"));
        EndParent();
        ListCore::MeasureBuiltRow(state->Core, row, state->Frame.CurrentRow);
        state->Frame.CurrentRow = state->Frame.RequestedRow = -1;
        return ResultFromElement(row);
    }

    Result End(State* state)
    {
        S_FAIL_IF(state->Frame.RequestedRow >= 0, S("ChatView: missing EndRow"));
        TakeScrollKeys(state);
        RevealKeyboardFocus(state);
        const ElementResult scroll = ListCore::End(state->Core, S("__chat_scrollbar"));

        Element* outer = GetCurrentParent();
        Result result = MakeResult<Result>(scroll, outer);
        const f32 viewport = ListCore::ViewportExtent(state->Core, FlexDirection::Column);
        result.AtEnd = ListCore::FollowsEnd(state->Core);
        result.NearStart = viewport > 0.0f && ListCore::ScrollPixels(state->Core, FlexDirection::Column) < viewport;
        outer->DataAs<Result>() = { state->Frame.Count, max(0LL, ListCore::RowIndexAtViewportY(state->Core, 0.0f)),
            ListCore::RowIndexAtViewportY(state->Core, max(0.0f, viewport - 1.0f)) + 1, result.AtEnd };
        EndParent();
        return result;
    }
}
