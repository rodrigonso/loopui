#include "loopui/pch.h"
#include "loopui/ui/components/text/text_core_internal.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/input/input.h"
#include "loopui/runtime/runtime.h"

namespace UI::TextCore
{
    namespace
    {
        constexpr u32 c_undoMax = 128;
        constexpr u32 c_undoInsertSlack = 64; // spare units so a typing run coalesces in place
        constexpr u64 c_undoCoalesceWindowUs = 2000000;

        // An edit larger than this clears the history rather than being recorded, which keeps undo
        // memory bounded by this constant instead of by document size.
        constexpr size_t c_undoMaxRecordBytes = 1u * 1024u * 1024u;

        void EnsureUndoRecords(State* state)
        {
            if (state->Records) return;
            state->RecordArena = SArena_MakeWithReserve((size_t)c_undoMax * sizeof(UndoRecord));
            state->Records = (UndoRecord*)SArena_Alloc(&state->RecordArena,
                (size_t)c_undoMax * sizeof(UndoRecord), alignof(UndoRecord));
            memset(state->Records, 0, (size_t)c_undoMax * sizeof(UndoRecord));
        }

        SArena* EnsureUndoArena(State* state, u8 index)
        {
            SArena* arena = &state->UndoArenas[index];
            if (!arena->Base) *arena = SArena_MakeWithReserve(state->UndoBudgetBytes);
            return arena;
        }

        SArena* ActiveUndoArena(State* state) { return EnsureUndoArena(state, state->UndoArenaIndex); }

        SChar* CopyRun(SArena* arena, const SChar* text, u32 length, u32 capacity)
        {
            if (capacity == 0) return nullptr;
            SChar* copy = (SChar*)SArena_Alloc(arena, capacity * sizeof(SChar), alignof(SChar));
            SStr_CopyRaw(copy, text, length);
            return copy;
        }

        // Edit text accumulates in the arena with no way to free one record, so the history is
        // periodically rewritten into the other arena and the first is reset wholesale.
        void CompactUndoArena(State* state)
        {
            u8 nextIndex = state->UndoArenaIndex ^ 1;
            SArena* next = EnsureUndoArena(state, nextIndex);
            SArena_Reset(next);

            for (u32 i = 0; i < state->RecordCount; i++)
            {
                UndoRecord& record = state->Records[i];
                record.Removed = CopyRun(next, record.Removed, record.RemovedLength, record.RemovedLength);
                record.InsertedCapacity = record.InsertedLength;
                record.Inserted = CopyRun(next, record.Inserted, record.InsertedLength, record.InsertedLength);
                record.Coalescable = false;
            }

            SArena_DecommitAbove(next, next->Used);
            SArena_ResetAndDecommit(&state->UndoArenas[state->UndoArenaIndex]);
            state->UndoArenaIndex = nextIndex;
        }

        size_t LiveRecordBytes(const State* state)
        {
            size_t total = 0;
            for (u32 i = 0; i < state->RecordCount; i++)
            {
                total += ((size_t)state->Records[i].RemovedLength + state->Records[i].InsertedCapacity) * sizeof(SChar);
            }
            return total;
        }

        // The dropped record's text stays in the arena until the next compaction.
        void DropOldestRecord(State* state)
        {
            if (state->RecordCount == 0) return;
            for (u32 i = 1; i < state->RecordCount; i++) state->Records[i - 1] = state->Records[i];
            state->RecordCount--;
            if (state->RecordPosition > 0) state->RecordPosition--;
        }

        void PushRecord(State* state, u32 start, const SChar* removed, u32 removedLength, const SChar* inserted, u32 insertedLength,
            u32 cursorBefore, u32 markBefore, u32 cursorAfter, u32 markAfter, bool coalescable)
        {
            const u64 nowUs = Runtime::GetFrameTimeUs();

            // A run of ordinary typing folds into one record while its buffer has room.
            if (coalescable && removedLength == 0 && insertedLength > 0 && state->RecordPosition > 0
                && state->RecordPosition == state->RecordCount)
            {
                UndoRecord& previous = state->Records[state->RecordCount - 1];
                if (previous.Coalescable && previous.Start + previous.InsertedLength == start
                    && previous.InsertedLength + insertedLength <= previous.InsertedCapacity
                    && nowUs - previous.TimeUs <= c_undoCoalesceWindowUs)
                {
                    SStr_CopyRaw(previous.Inserted + previous.InsertedLength, inserted, insertedLength);
                    previous.InsertedLength += insertedLength;
                    previous.CursorAfter = cursorAfter;
                    previous.MarkAfter = markAfter;
                    previous.TimeUs = nowUs;
                    return;
                }
            }

            // Anything new invalidates the redo tail.
            state->RecordCount = state->RecordPosition;

            u32 insertedCapacity = insertedLength;
            if (coalescable && removedLength == 0) insertedCapacity += c_undoInsertSlack;

            // Skipping just this record while keeping older ones would make undo replay the wrong
            // text, so the whole history has to go.
            size_t recordBytes = ((size_t)removedLength + insertedCapacity) * sizeof(SChar);
            if (recordBytes > c_undoMaxRecordBytes || recordBytes > state->UndoBudgetBytes)
            {
                Internal::ClearHistory(state);
                return;
            }

            if (state->RecordCount == c_undoMax)
            {
                DropOldestRecord(state);
            }

            // Compaction alone only reclaims what the redo tail abandoned; with a large document
            // the live records themselves can fill the arena.
            while (state->RecordCount > 0 && LiveRecordBytes(state) + recordBytes > state->UndoBudgetBytes)
            {
                DropOldestRecord(state);
            }

            EnsureUndoRecords(state);
            SArena* arena = ActiveUndoArena(state);
            if (arena->Used + recordBytes > state->UndoBudgetBytes)
            {
                CompactUndoArena(state);
                arena = ActiveUndoArena(state);
            }

            UndoRecord& record = state->Records[state->RecordCount++];
            record = {};
            record.Start = start;
            record.Removed = CopyRun(arena, removed, removedLength, removedLength);
            record.RemovedLength = removedLength;
            record.Inserted = CopyRun(arena, inserted, insertedLength, insertedCapacity);
            record.InsertedLength = insertedLength;
            record.InsertedCapacity = insertedCapacity;
            record.CursorBefore = cursorBefore;
            record.MarkBefore = markBefore;
            record.CursorAfter = cursorAfter;
            record.MarkAfter = markAfter;
            record.TimeUs = nowUs;
            record.Coalescable = coalescable;
            state->RecordPosition = state->RecordCount;
        }

        u32 SelectionLow(const State* state) { return min(state->Cursor, state->Mark); }
        u32 SelectionHigh(const State* state) { return max(state->Cursor, state->Mark); }

        u32 ResolveInsertLength(State* state, u32 postDeleteLength, const SChar* text, u32 length)
        {
            SString buffer = state->Buffer;
            u32 limit = length;

            u32 maxLength = state->Configuration.MaxLength;
            if (maxLength > 0)
            {
                u32 available = postDeleteLength < maxLength ? maxLength - postDeleteLength : 0;
                if (limit > available) limit = available;
            }

            // Capacity has to hold the null terminator too, hence one unit reserved.
            if (!SString_Reserve(buffer, postDeleteLength + limit + 1))
            {
                u32 headroom = buffer.Data->Capacity - 1 - postDeleteLength;
                if (limit > headroom) limit = headroom;
            }

            // Truncating to fit must not cut a surrogate pair in half.
            if (limit > 0 && limit < length && SChar_IsHighSurrogate(text[limit - 1]))
            {
                limit--;
            }
            return limit;
        }

        // All user edits pass through this transaction so they participate in undo.
        bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length, bool coalescable, SArena* scratch)
        {
            if (state->Configuration.Interaction != Mode::Editable || state->Configuration.ReadOnly) return false;

            SString buffer = state->Buffer;
            u32 bufferLength = buffer.Data->Length;
            start = min(start, bufferLength);
            end = min(max(end, start), bufferLength);

            u32 removedLength = end - start;
            u32 insertLength = text && length > 0 ? ResolveInsertLength(state, bufferLength - removedLength, text, length) : 0;
            if (insertLength == 0 && removedLength == 0) return false;

            u32 cursorBefore = state->Cursor;
            u32 markBefore = state->Mark;

            SChar* removed = nullptr;
            if (removedLength > 0)
            {
                removed = (SChar*)SArena_Alloc(scratch, removedLength * sizeof(SChar), alignof(SChar));
                SStr_CopyRaw(removed, buffer.Data->Base + start, removedLength);
                SString_RemoveRange(buffer, start, end);
            }
            if (insertLength > 0)
            {
                SString_InsertRange(buffer, start, text, insertLength);
            }

            state->Cursor = start + insertLength;
            state->Mark = state->Cursor;
            state->DesiredXValid = false;

            PushRecord(state, start, removed, removedLength, text, insertLength, cursorBefore, markBefore, state->Cursor, state->Mark,
                coalescable);
            return true;
        }

        bool ApplyHistory(State* state, bool redo)
        {
            if (state->Configuration.Interaction != Mode::Editable || state->Configuration.ReadOnly) return false;
            if (redo ? state->RecordPosition >= state->RecordCount : state->RecordPosition == 0) return false;
            UndoRecord& record = state->Records[redo ? state->RecordPosition : state->RecordPosition - 1];
            SString buffer = state->Buffer;
            u32 start = min(record.Start, buffer.Data->Length);
            u32 end = min(start + (redo ? record.RemovedLength : record.InsertedLength), buffer.Data->Length);
            if (end > start) SString_RemoveRange(buffer, start, end);
            const u32 insertLength = redo ? record.InsertedLength : record.RemovedLength;
            if (insertLength > 0)
            {
                SString_InsertRange(buffer, start, redo ? record.Inserted : record.Removed, insertLength);
            }

            state->Cursor = min(redo ? record.CursorAfter : record.CursorBefore, buffer.Data->Length);
            state->Mark = min(redo ? record.MarkAfter : record.MarkBefore, buffer.Data->Length);
            state->DesiredXValid = false;
            record.Coalescable = false;
            if (redo) state->RecordPosition++;
            else state->RecordPosition--;
            return true;
        }

        bool IsWordChar(SChar c) { return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_'; }

        // A line break is its own boundary in multiline text: word motion steps onto it and stops,
        // rather than skipping across a paragraph of blank lines in one keystroke.
        u32 FindWordBoundaryLeft(const SChar* base, u32 pos, bool multiline)
        {
            if (pos == 0) return 0;
            if (multiline && base[pos - 1] == u'\n') return pos - 1;

            u32 p = pos;
            while (p > 0 && !IsWordChar(base[p - 1]) && !(multiline && base[p - 1] == u'\n')) p--;
            while (p > 0 && IsWordChar(base[p - 1])) p--;
            return p;
        }

        u32 FindWordBoundaryRight(const SChar* base, u32 length, u32 pos, bool multiline)
        {
            if (pos >= length) return length;
            if (multiline && base[pos] == u'\n') return pos + 1;

            u32 p = pos;
            while (p < length && IsWordChar(base[p])) p++;
            while (p < length && !IsWordChar(base[p]) && !(multiline && base[p] == u'\n')) p++;
            return p;
        }

        void FindWordAtPosition(const SChar* base, u32 length, u32 pos, bool multiline, u32* outStart, u32* outEnd)
        {
            if (length == 0 || pos >= length)
            {
                *outStart = length;
                *outEnd = length;
                return;
            }

            bool wordRun = IsWordChar(base[pos]);
            u32 start = pos;
            u32 end = pos;
            while (start > 0 && IsWordChar(base[start - 1]) == wordRun && !(multiline && base[start - 1] == u'\n')) start--;
            while (end < length && IsWordChar(base[end]) == wordRun && !(multiline && base[end] == u'\n')) end++;

            *outStart = start;
            *outEnd = end;
        }

        void MoveVertical(State* state, const LineContext& lines, i8 deltaY, Input::Unit unit, bool keepMark)
        {
            const TextCore::Layout* layout = lines.Layout;
            if (!layout || layout->LineCount == 0) return;

            u32 length = state->Buffer.Data->Length;
            u32 line = TextCore::LineIndexFromIndex(layout, state->Cursor);

            if (!state->DesiredXValid)
            {
                TextCore::Caret caret = TextCore::CaretFromIndex(layout, state->Cursor);
                state->DesiredX = caret.X;
                state->DesiredXValid = true;
            }

            i32 step = 1;
            if (unit == Input::Unit::Page)
            {
                f32 lineHeight = max(layout->LineHeight, 1.0f);
                f32 viewport = lines.ViewportHeight > 0.0f ? lines.ViewportHeight : lineHeight;
                step = (i32)max(1.0f, floorf(viewport / lineHeight));
            }

            // Running off either end parks the caret at the document boundary, which is what makes
            // Up on the first line and Down on the last feel like Home and End.
            if (deltaY < 0 && line == 0)
            {
                state->Cursor = 0;
                state->DesiredXValid = false;
            }
            else if (deltaY > 0 && line + 1 == layout->LineCount)
            {
                state->Cursor = length;
                state->DesiredXValid = false;
            }
            else
            {
                i64 target = (i64)line + (i64)step * (deltaY > 0 ? 1 : -1);
                if (target < 0) target = 0;
                if (target >= (i64)layout->LineCount) target = (i64)layout->LineCount - 1;

                state->Cursor = TextCore::IndexFromLineX(layout, (u32)target, state->DesiredX);
            }

            if (!keepMark) state->Mark = state->Cursor;
        }

        void MoveToLineEdge(State* state, const LineContext& lines, i8 direction)
        {
            u32 length = state->Buffer.Data->Length;
            if (!state->Configuration.Multiline || !lines.Layout)
            {
                state->Cursor = direction > 0 ? length : 0;
                return;
            }

            u32 line = TextCore::LineIndexFromIndex(lines.Layout, state->Cursor);
            state->Cursor = direction > 0 ? TextCore::LineEnd(lines.Layout, line) : TextCore::LineStart(lines.Layout, line);
        }

        // Normalize line endings and strip control characters; fields reject line breaks.
        u32 NormalizeNewlines(const SChar* text, u32 length, bool multiline, SChar* out, bool* coalescable)
        {
            u32 count = 0;
            for (u32 i = 0; i < length; i++)
            {
                SChar c = text[i];
                if (c == u'\r')
                {
                    if (i + 1 < length && text[i + 1] == u'\n') continue;
                    c = u'\n';
                }
                if (c == u'\n' && !multiline) continue;
                if (c == u'\n') *coalescable = false;

                if (c < 32 && c != u'\n' && c != u'\t') continue;

                out[count++] = c;
            }
            return count;
        }

        bool ApplyInput(State* state, const SChar* text, u32 length, bool coalescable, SArena* scratch)
        {
            SChar* clean = (SChar*)SArena_Alloc(scratch, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
            const u32 cleanLength = NormalizeNewlines(text, length, state->Configuration.Multiline, clean, &coalescable);
            coalescable = coalescable && cleanLength > 0;
            return ReplaceRange(state, SelectionLow(state), SelectionHigh(state), clean, cleanLength, coalescable, scratch);
        }
    }

    UndoStorageStats GetUndoStorageStats(const State* state)
    {
        UndoStorageStats stats = {};
        if (!state) return stats;

        stats.BudgetBytes = state->UndoBudgetBytes;
        stats.RecordCount = state->RecordCount;
        stats.RecordCapacity = state->Records ? c_undoMax : 0;
        stats.RecordReservedBytes = state->RecordArena.Reserved;
        stats.RecordCommittedBytes = state->RecordArena.Committed;
        stats.ActiveArenaIndex = state->UndoArenaIndex;
        for (u32 i = 0; i < 2; i++)
        {
            stats.ReservedBytes[i] = state->UndoArenas[i].Reserved;
            stats.CommittedBytes[i] = state->UndoArenas[i].Committed;
        }
        return stats;
    }

    u32 GetCursor(const State* state) { return state ? state->Cursor : 0; }
    u32 GetMark(const State* state) { return state ? state->Mark : 0; }

    void SetSelection(State* state, u32 cursor, u32 mark)
    {
        if (!state) return;
        Internal::EnsureContent(state);
        u32 length = state->Buffer.Data->Length;
        state->Cursor = min(cursor, length);
        state->Mark = min(mark, length);
        state->DesiredXValid = false;
    }

    void PlaceCursor(State* state, u32 index, bool keepMark)
    {
        if (state) SetSelection(state, index, keepMark ? state->Mark : index);
    }

    void SelectAll(State* state)
    {
        if (state) SetSelection(state, GetText(state).Data->Length, 0);
    }

    void SelectWordAt(State* state, u32 index)
    {
        if (!state) return;
        Internal::EnsureContent(state);
        u32 length = state->Buffer.Data->Length;
        if (length == 0) return;

        u32 pos = min(index, length - 1);

        u32 start = 0;
        u32 end = 0;
        if (state->Configuration.Masked)
        {
            SetSelection(state, length, 0);
            return;
        }
        FindWordAtPosition(state->Buffer.Data->Base, length, pos, state->Configuration.Multiline, &start, &end);
        SetSelection(state, end, start);
    }

    void ClampSelection(State* state)
    {
        if (!state) return;
        Internal::EnsureContent(state);
        u32 length = state->Buffer.Data->Length;
        if (state->Cursor > length) state->Cursor = length;
        if (state->Mark > length) state->Mark = length;
    }

    bool ProcessKeyboard(State* state, const ElementResult& result, const LineContext& lines, SArena* scratch, bool insertLineBreak)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!scratch);

        if (state->Configuration.Interaction == Mode::Display) return false;
        Internal::EnsureContent(state);
        bool changed = false;
        bool multiline = state->Configuration.Multiline;
        bool masked = state->Configuration.Masked;
        SString buffer = state->Buffer;

        if (result.Navigate.Valid)
        {
            const Input::NavigateInfo& nav = result.Navigate;
            bool keepMark = nav.KeepMark;
            i8 dx = nav.DeltaX;
            i8 dy = nav.DeltaY;
            u32 length = buffer.Data->Length;

            if (dx != 0)
            {
                switch (nav.DeltaUnit)
                {
                case Input::Unit::Char:
                {
                    if (!keepMark && state->Cursor != state->Mark)
                    {
                        state->Cursor = dx > 0 ? SelectionHigh(state) : SelectionLow(state);
                    }
                    else
                    {
                        if (dx > 0 && state->Cursor < length) state->Cursor++;
                        else if (dx < 0 && state->Cursor > 0) state->Cursor--;
                    }
                    break;
                }
                case Input::Unit::Word:
                {
                    if (masked) state->Cursor = dx > 0 ? length : 0;
                    else state->Cursor = dx > 0 ? FindWordBoundaryRight(buffer.Data->Base, length, state->Cursor, multiline)
                                                : FindWordBoundaryLeft(buffer.Data->Base, state->Cursor, multiline);
                    break;
                }
                case Input::Unit::Line:
                {
                    MoveToLineEdge(state, lines, dx);
                    break;
                }
                case Input::Unit::Document:
                {
                    state->Cursor = dx > 0 ? length : 0;
                    break;
                }
                default:
                    break;
                }

                state->DesiredXValid = false;
                if (!keepMark) state->Mark = state->Cursor;
            }

            // Vertical navigation stays unconsumed in a single-line field on purpose:
            // FilterableListView forwards it to the list underneath the filter box.
            if (dy != 0 && multiline)
            {
                MoveVertical(state, lines, dy, nav.DeltaUnit, keepMark);
            }
            else if (dx == 0 && !keepMark)
            {
                state->Mark = state->Cursor;
            }
        }

        if (result.Edit.Valid)
        {
            const Input::EditInfo& edit = result.Edit;

            switch (edit.Op)
            {
            case Input::EditOp::Delete:
            {
                if (state->Cursor != state->Mark)
                {
                    changed = ReplaceRange(state, SelectionLow(state), SelectionHigh(state), nullptr, 0, false, scratch) || changed;
                }
                else
                {
                    i8 dx = edit.DeltaX;
                    u32 length = buffer.Data->Length;
                    if (dx > 0 && state->Cursor < length)
                    {
                        u32 end = edit.DeltaUnit == Input::Unit::Word
                                      ? (masked ? length : FindWordBoundaryRight(buffer.Data->Base, length, state->Cursor, multiline))
                                      : state->Cursor + 1;
                        changed = ReplaceRange(state, state->Cursor, end, nullptr, 0, false, scratch) || changed;
                    }
                    else if (dx < 0 && state->Cursor > 0)
                    {
                        u32 start = edit.DeltaUnit == Input::Unit::Word
                                        ? (masked ? 0 : FindWordBoundaryLeft(buffer.Data->Base, state->Cursor, multiline))
                                        : state->Cursor - 1;
                        changed = ReplaceRange(state, start, state->Cursor, nullptr, 0, false, scratch) || changed;
                    }
                }
                break;
            }
            case Input::EditOp::Copy:
            case Input::EditOp::Cut:
            {
                if (state->Cursor != state->Mark && !masked)
                {
                    u32 start = SelectionLow(state);
                    u32 end = SelectionHigh(state);
                    Runtime::Clipboard::SetText(buffer.Data->Base + start, end - start);

                    if (edit.Op == Input::EditOp::Cut)
                    {
                        changed = ReplaceRange(state, start, end, nullptr, 0, false, scratch) || changed;
                    }
                }
                break;
            }
            case Input::EditOp::Paste:
            {
                u32 clipboardLength = 0;
                SChar* clipboardText = Runtime::Clipboard::GetText(scratch, &clipboardLength);
                if (clipboardText && clipboardLength > 0)
                {
                    changed = ApplyInput(state, clipboardText, clipboardLength, false, scratch) || changed;
                }
                break;
            }
            case Input::EditOp::SelectAll:
                SelectAll(state);
                break;
            case Input::EditOp::Undo:
                changed = ApplyHistory(state, false) || changed;
                break;
            case Input::EditOp::Redo:
                changed = ApplyHistory(state, true) || changed;
                break;
            case Input::EditOp::None:
                break;
            }
        }

        if (insertLineBreak && multiline)
        {
            const SChar newline[1] = { u'\n' };
            changed = ReplaceRange(state, SelectionLow(state), SelectionHigh(state), newline, 1, false, scratch) || changed;
        }

        if (!SString_IsEmpty(result.Text))
        {
            changed = ApplyInput(state, result.Text.Data->Base, result.Text.Data->Length, true, scratch) || changed;
        }

        ClampSelection(state);
        return changed;
    }

    namespace
    {
        constexpr u64 c_caretBlinkUs = 530000;

        Renderer::TextAlign LineAlign(bool multiline) { return multiline ? Renderer::TextAlign::TopLeft : Renderer::TextAlign::MiddleLeft; }

        void FillRangeBands(const Frame& frame, const Rect32& content, u32 firstLine, u32 lastLine, u32 rangeStart, u32 rangeEnd,
            Color color, const TextCore::PreparedLines* prepared)
        {
            const TextCore::Layout* layout = frame.Layout;

            for (u32 i = firstLine; i < lastLine; i++)
            {
                const TextCore::Line& line = layout->Lines[i];
                u32 lineEnd = line.Start + line.Length;
                u32 start = max(rangeStart, line.Start);
                u32 end = min(rangeEnd, lineEnd);
                if (end < start) continue;

                TextCore::ShapedRange shaped = {};
                if (!TextCore::GetShapedRange(layout, i, prepared, &shaped)) continue;
                const f32 startX = TextCore::XFromIndex(shaped, start - line.Start);
                const f32 endX = TextCore::XFromIndex(shaped, end - line.Start);

                Rect32 band = LineRect(content, i, frame.ScrollLine, layout->LineHeight, frame.Multiline);
                band.Left = content.Left + (i32)min(startX, endX);
                band.Right = content.Left + (i32)max(startX, endX);

                // A range continuing past this line covers the break itself, so an empty line in
                // the middle of a selection still reads as selected.
                if (rangeEnd > lineEnd && frame.Multiline)
                {
                    band.Right = max(band.Right, band.Left + (i32)(layout->LineHeight * 0.35f));
                }

                if (band.Right > band.Left)
                {
                    Renderer::FillRect(band, color);
                }
            }
        }
    }

    Rect32 LineRect(const Rect32& content, u32 lineIndex, u32 baseLine, f32 lineHeight, bool multiline)
    {
        if (!multiline) return content;
        Rect32 rect = content;
        rect.Top = content.Top + (i32)((f32)((i64)lineIndex - (i64)baseLine) * lineHeight);
        rect.Bottom = rect.Top + (i32)ceilf(lineHeight);
        return rect;
    }

    void VisibleLineRange(const TextCore::Layout* layout, const Rect32& content, u32 scrollLine, f32 scrollOffsetY, bool multiline,
        u32* outFirst, u32* outLast)
    {
        *outFirst = 0;
        *outLast = layout ? layout->LineCount : 0;
        if (!layout || !multiline || layout->LineHeight <= 0.0f) return;

        f32 viewportHeight = (f32)(content.Bottom - content.Top);
        i64 first = (i64)scrollLine + (i64)floorf(scrollOffsetY / layout->LineHeight);
        i64 last = (i64)scrollLine + (i64)ceilf((scrollOffsetY + viewportHeight) / layout->LineHeight) + 1;
        *outFirst = (u32)max(0LL, min(first, (i64)layout->LineCount));
        *outLast = (u32)max(0LL, min(last, (i64)layout->LineCount));
    }

    void Paint(const Frame& frame, const Rect32& content, const Palette& palette)
    {
        const TextCore::Layout* layout = frame.Layout;
        if (!layout) return;

        bool hasText = layout->TextLength > 0;
        bool hasSelection = frame.Cursor != frame.Mark;

        Renderer::PushClipRect(content);

        bool translated = frame.ScrollX != 0.0f || frame.ScrollOffsetY != 0.0f;
        if (translated)
        {
            Renderer::PushMatrix({ 1, 0, 0, 1, -frame.ScrollX, -frame.ScrollOffsetY });
        }

        u32 firstLine = 0;
        u32 lastLine = 0;
        VisibleLineRange(layout, content, frame.ScrollLine, frame.ScrollOffsetY, frame.Multiline, &firstLine, &lastLine);
        TextCore::PreparedLines prepared = {};
        TextCore::PrepareLines(layout, firstLine, lastLine, &prepared);

        if (frame.Focused && hasText && hasSelection)
        {
            FillRangeBands(frame, content, firstLine, lastLine, min(frame.Cursor, frame.Mark), max(frame.Cursor, frame.Mark),
                palette.Selection, &prepared);
        }

        if (hasText)
        {
            for (u32 i = firstLine; i < lastLine; i++)
            {
                const TextCore::Line& line = layout->Lines[i];
                if (line.Length == 0) continue;

                TextCore::ShapedRange range = {};
                if (TextCore::GetShapedRange(layout, i, &prepared, &range))
                {
                    TextCore::Draw(range,
                        LineRect(content, i, frame.ScrollLine, layout->LineHeight, frame.Multiline), palette.Text,
                        LineAlign(frame.Multiline), Renderer::TextOverflow::Visible);
                }
            }
        }
        else if (frame.Placeholder)
        {
            u32 placeholderLength = (u32)SStr_Length(frame.Placeholder);
            Renderer::DrawString(SString_Make(GetArena(), placeholderLength + 1, frame.Placeholder, placeholderLength),
                LineRect(content, 0, frame.ScrollLine, layout->LineHeight, frame.Multiline), palette.Placeholder, layout->FontFamily,
                layout->FontSize, LineAlign(frame.Multiline), Renderer::TextOverflow::Visible, layout->StyleFlags);
        }

        if (frame.Focused)
        {
            TextCore::Caret caret = TextCore::CaretFromIndex(layout, frame.Cursor, &prepared);
            Rect32 caretLine = LineRect(content, caret.LineIndex, frame.ScrollLine, layout->LineHeight, frame.Multiline);
            i32 caretX = content.Left + (i32)caret.X;

            const u64 nowUs = Runtime::GetFrameTimeUs();
            const u64 sinceLastUs = nowUs - frame.LastActivityTimeUs;
            const bool caretVisible = ((sinceLastUs / c_caretBlinkUs) % 2) == 0;
            if (caretVisible)
            {
                Renderer::FillRect({ caretX, caretLine.Top, caretX + 1, caretLine.Bottom }, palette.Caret);
            }

            Runtime::RequestFrameAfter(c_caretBlinkUs - (sinceLastUs % c_caretBlinkUs));
        }
        TextCore::ReleasePreparedLines(&prepared);
        if (translated) Renderer::PopMatrix();
        Renderer::PopClipRect();
    }

}
