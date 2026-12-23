#include "loopui/pch.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/controls/markdown_internal.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/ui_internal.h"

namespace UI::ChatView
{
    struct SelectionEnd
    {
        u64 Key = 0;
        i64 Row = -1;
    };

    struct Reader
    {
        SelectionEnd Message = {};
        Markdown::State* Document = nullptr;
    };

    struct State
    {
        ListCore::State* Core = nullptr;
        f32 PendingScroll = 0.0f;
        i8 PendingEdge = 0;
        u64 PendingRow = 0;
        RowAlignment PendingAlignment = RowAlignment::Start;
        ElementID RevealedFocus = {};
        bool FocusInRow = false;

        SelectionEnd Anchor = {};
        SelectionEnd Cursor = {};
        bool Selecting = false;
        bool FocusRequested = false;
        bool CopyMarkdown = false;

        struct BuildFrame
        {
            Params Rows = {};
            SArray<Reader> Readers = {};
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

        void KeepKeyboardFocus(State* state)
        {
            const Element* scroll = ListCore::ScrollElement(state->Core);
            state->FocusRequested = state->FocusRequested && !SetKeyboardFocus(scroll->ID);
            const ElementID focus = GetKeyboardFocus().TargetID;
            const Element* target = GetElement(focus);
            if (focus == state->RevealedFocus)
            {
                const bool built = target && target->State.LastFrameUsed == GetCurrentFrame();
                if (state->FocusInRow && !built) SetKeyboardFocus(scroll->ID);
                return;
            }
            state->RevealedFocus = focus;
            const Element* ancestor = VisualParentOf(target);
            while (ancestor && ancestor != scroll) ancestor = VisualParentOf(ancestor);
            state->FocusInRow = ancestor;
            if (!ancestor || !IsKeyboardModality()) return;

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

        namespace Selection
        {
            constexpr u16 c_edgeDesign = 24;
            constexpr u16 c_scrollSpeedDesign = 1200;

            Markdown::State* DocumentAt(const State* state, i64 row)
            {
                const Params& rows = state->Frame.Rows;
                Markdown::State* document = rows.MarkdownAt ? rows.MarkdownAt(row, rows.Context) : nullptr;
                return document && !Markdown::Editor(document) ? document : nullptr;
            }

            void Fit(const State* state, Markdown::State* document, i64 row)
            {
                const u32 length = Markdown::ReaderLength(document);
                TextCore::Selection* selection = Markdown::ReaderSelection(document);
                const auto offsetOf = [&](const SelectionEnd& end, u32 own) { return end.Row == row ? own : end.Row < row ? 0 : length; };
                TextCore::Select(selection, offsetOf(state->Cursor, selection->Cursor), offsetOf(state->Anchor, selection->Mark), length);
            }

            void Clear(State* state) { state->Anchor = state->Cursor = {}; }

            bool Locate(State* state)
            {
                ListCore::FindMeasuredRow(state->Core, state->Anchor.Key, &state->Anchor.Row);
                ListCore::FindMeasuredRow(state->Core, state->Cursor.Key, &state->Cursor.Row);
                if (state->Anchor.Row < 0 || state->Cursor.Row < 0) Clear(state);
                return state->Anchor.Key != 0;
            }

            Markdown::State* NextSelected(const State* state, i64* row)
            {
                const i64 last = max(state->Anchor.Row, state->Cursor.Row);
                for (*row = max(*row + 1, min(state->Anchor.Row, state->Cursor.Row)); *row <= last; ++*row)
                {
                    Markdown::State* document = DocumentAt(state, *row);
                    if (!document) continue;
                    Fit(state, document, *row);
                    if (!Markdown::ReaderSelection(document)->IsEmpty()) return document;
                }
                return nullptr;
            }

            void TakeAll(State* state)
            {
                const i64 last = state->Frame.Rows.Count - 1;
                if (last < 0) return;
                state->Anchor = { ListCore::MeasuredRowKey(state->Core, 0), 0 };
                state->Cursor = { ListCore::MeasuredRowKey(state->Core, last), last };
                if (Markdown::State* document = DocumentAt(state, 0)) Markdown::ReaderSelection(document)->Mark = 0;
                if (Markdown::State* document = DocumentAt(state, last))
                    Markdown::ReaderSelection(document)->Cursor = Markdown::ReaderLength(document);
            }

            TextEditor::TextView Copied(State* state, bool markdown)
            {
                if (!Locate(state)) return {};
                const SArenaTemp scratch = SArena_BeginScratch();
                SArray<TextEditor::TextView> parts = SArray_Make<TextEditor::TextView>(scratch.Arena);
                size_t capacity = 1;
                i64 row = -1;
                while (Markdown::State* document = NextSelected(state, &row))
                {
                    const TextEditor::TextView part = Markdown::CopyOfSelection(document, markdown, scratch.Arena);
                    if (!part.Length) continue;
                    SArray_Push(&parts, part);
                    capacity += part.Length + 2;
                }
                SChar* text = SArena_PushArrayRaw<SChar>(GetArena(), capacity);
                u32 length = 0;
                for (u32 i = 0; i < parts.Count; ++i)
                {
                    for (u32 blank = 0; i && blank < 2; ++blank) text[length++] = u'\n';
                    SStr_CopyRaw(text + length, parts.Data[i].Data, parts.Data[i].Length);
                    length += parts.Data[i].Length;
                }
                text[length] = 0;
                SArena_EndScratch(scratch);
                return { text, length };
            }

            void Copy(State* state)
            {
                const TextEditor::TextView text = Copied(state, state->CopyMarkdown);
                if (text.Length) Clipboard::SetText(text.Data, text.Length);
            }

            void TakeKeys(State* state, const ElementResult& result)
            {
                ConsumeKeys(result, [&](const KeyboardOp& op) {
                    const auto edit = op.Kind == KeyboardOpKind::Edit ? op.Edit.Op : Input::EditOp::None;
                    if (edit == Input::EditOp::SelectAll) TakeAll(state);
                    else if (!HasSelection(state)) return false;
                    else if (edit == Input::EditOp::Copy) Copy(state);
                    else if (op.Kind == KeyboardOpKind::Cancel) Clear(state);
                    else return false;
                    return true;
                });
            }

            void TakePress(State* state, const Element& scroll)
            {
                state->Selecting = true;
                UI::Internal::g_Context->Input.ActiveID[0] = scroll.ID;
                SetKeyboardFocus(scroll.ID);
            }

            void FollowFocus(State* state, const Element& scroll, bool extend)
            {
                const ElementID focus = GetKeyboardFocus().TargetID;
                for (u32 i = 0; i < state->Frame.Readers.Count; ++i)
                {
                    const Reader& reader = state->Frame.Readers.Data[i];
                    if (Markdown::ReaderElement(reader.Document)->ID != focus) continue;
                    const u64 key = reader.Message.Key;
                    const bool pressed = UI::Internal::g_Context->Input.Mouse[0].Pressed
                        && UI::Internal::PointerOrigin(::Input::PointerButton::Left) == focus;
                    const bool arrived = !pressed && (state->Anchor.Key != key || state->Cursor.Key != key);
                    state->Cursor = reader.Message;
                    if (pressed && extend && state->Anchor.Key != key) return TakePress(state, scroll);
                    state->Anchor = reader.Message;
                    TextCore::Selection* selection = Markdown::ReaderSelection(reader.Document);
                    if (arrived) selection->Mark = selection->Cursor;
                    return;
                }
            }

            void FollowDrag(State* state, const Element& scroll)
            {
                const ElementID active = GetActiveID(::Input::PointerButton::Left);
                const Point32 mouse = GetMousePosition();
                const Reader* dragged = nullptr;
                const Reader* closest = nullptr;
                for (u32 i = 0; i < state->Frame.Readers.Count; ++i)
                {
                    const Reader& reader = state->Frame.Readers.Data[i];
                    const Element* element = Markdown::ReaderElement(reader.Document);
                    if (element->ID == active) dragged = &reader;
                    const Rect32 box = UI::Internal::WindowRect(element, element->Geometry.BorderRect);
                    if (box.Bottom > box.Top && (!closest || box.Top <= mouse.Y)) closest = &reader;
                }
                if (!closest || (!state->Selecting && !dragged)) return;

                const Rect32 view = UI::Internal::WindowRect(&scroll, scroll.Geometry.ContentRect);
                const f32 step = UI::Internal::DragScrollStep(view.Top + state->Frame.PaddingTop, view.Bottom - state->Frame.PaddingBottom,
                    mouse.Y, Sp(c_edgeDesign), c_scrollSpeedDesign);
                if (!state->Selecting)
                {
                    const i32 moved = abs(mouse.Y - UI::Internal::g_Context->Input.PressPositionHistory[0][0].Y);
                    const bool scrolls = step != 0.0f && moved > (i32)GetEnvironment().DragThreshold.Height
                        && !Markdown::ReaderSelection(dragged->Document)->IsEmpty();
                    if (closest == dragged && !scrolls) return;
                    TakePress(state, scroll);
                }
                state->Cursor = closest->Message;
                Markdown::ReaderSelection(closest->Document)->Cursor = Markdown::ReaderOffsetAt(closest->Document, mouse);

                const bool canScroll = step < 0.0f ? ListCore::ScrollPixels(state->Core, FlexDirection::Column) > 0.0f
                    : step > 0.0f && !ListCore::FollowsEnd(state->Core);
                if (!canScroll) return;
                state->PendingScroll += step;
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }

            void Update(State* state, const ElementResult& result)
            {
                if (!state->Frame.Rows.MarkdownAt) return;
                const bool selected = Locate(state);
                const Element& scroll = *result.Box;
                const bool extend = selected && (UI::Internal::g_Context->Input.FrameModifiers & ::Input::Modifier::Shift);
                TakeKeys(state, result);
                if (result.Flags & LeftPressed)
                {
                    state->Selecting = extend;
                    if (!extend) Clear(state);
                }
                state->Selecting &= GetActiveID(::Input::PointerButton::Left) == scroll.ID;
                if (!state->Selecting) FollowFocus(state, scroll, extend);
                FollowDrag(state, scroll);
                for (u32 i = 0; i < state->Frame.Readers.Count; ++i)
                    Fit(state, state->Frame.Readers.Data[i].Document, state->Frame.Readers.Data[i].Message.Row);
            }
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("firstVisibleRow"), Json::MakeNumber((f64)data.FirstVisibleRow));
        Json::ObjectSet(arena, &value, S("lastVisibleRow"), Json::MakeNumber((f64)data.LastVisibleRow));
        Json::ObjectSet(arena, &value, S("atEnd"), Json::MakeBool(data.AtEnd));
        Json::ObjectSet(arena, &value, S("hasSelection"), Json::MakeBool(data.HasSelection));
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

    void HoldRow(State* state, u64 key) { ListCore::HoldRow(state->Core, key); }

    bool HasSelection(State* state)
    {
        i64 row = -1;
        return Selection::Locate(state) && Selection::NextSelected(state, &row);
    }

    void SelectAll(State* state)
    {
        Selection::TakeAll(state);
        state->FocusRequested = true;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void ClearSelection(State* state)
    {
        Selection::Clear(state);
        state->FocusRequested = false;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    TextEditor::TextView SelectedText(State* state) { return Selection::Copied(state, false); }
    TextEditor::TextView SelectedMarkdown(State* state) { return Selection::Copied(state, true); }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(params.Count < 0 || (params.Count > 0 && !params.KeyAt), S("ChatView needs KeyAt"));

        ElementOptions outerOptions = options.WithDefaults(
            ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Row().Overflow(Overflow::Hidden).KeyboardActivatable());
        ElementOptions scrollOptions = {};
        scrollOptions.Behavior = UI::Internal::TakeFocusOptions(outerOptions.Behavior);
        Element& outer = MakeElement<Result>(id, outerOptions);
        BeginParent(&outer);

        state->Frame = { .Rows = params, .Readers = SArray_Make<Reader>(GetArena()), .PaddingTop = options._PaddingTop, .PaddingBottom = options._PaddingBottom };
        ListCore::Begin(S("__chat_scroll"), state->Core,
            {
                .ItemCount = params.Count,
                .RowHeight = (f32)options._EstimatedRowHeight.Or(Sp(80)),
                .RowGap = options._RowGap.Or(Sp(Theme::Spacing::L)),
                .PaddingTop = options._PaddingTop,
                .PaddingBottom = options._PaddingBottom,
                .RowKeyAt = params.KeyAt,
                .RowKeyContext = params.Context,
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
        Markdown::State* document = Selection::DocumentAt(state, state->Frame.CurrentRow);
        if (document && Markdown::ReaderElement(document))
        {
            const u64 key = ListCore::MeasuredRowKey(state->Core, state->Frame.CurrentRow);
            SArray_Push(&state->Frame.Readers, { { key, state->Frame.CurrentRow }, document });
            state->CopyMarkdown = Markdown::CopiesMarkdown(document);
        }
        state->Frame.CurrentRow = state->Frame.RequestedRow = -1;
        return ResultFromElement(row);
    }

    Result End(State* state)
    {
        S_FAIL_IF(state->Frame.RequestedRow >= 0, S("ChatView: missing EndRow"));
        TakeScrollKeys(state);
        KeepKeyboardFocus(state);
        const ElementResult scroll = ListCore::End(state->Core, S("__chat_scrollbar"));
        Selection::Update(state, scroll);

        Element* outer = GetCurrentParent();
        Result result = MakeResult<Result>(scroll, outer);
        const f32 viewport = ListCore::ViewportExtent(state->Core, FlexDirection::Column);
        result.AtEnd = ListCore::FollowsEnd(state->Core);
        result.NearStart = viewport > 0.0f && ListCore::ScrollPixels(state->Core, FlexDirection::Column) < viewport;
        outer->DataAs<Result>() = { state->Frame.Rows.Count, max(0LL, ListCore::RowIndexAtViewportY(state->Core, 0.0f)),
            ListCore::RowIndexAtViewportY(state->Core, max(0.0f, viewport - 1.0f)) + 1, result.AtEnd, HasSelection(state) };
        EndParent();
        return result;
    }
}
