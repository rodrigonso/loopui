#include "loopui/pch.h"
#include "loopui/ui/components/controls/text_editor_internal.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/scroll_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/renderer/renderer.h"
#include "loopui/platform/input/input.h"

namespace UI::TextEditor
{
    static_assert(BufferReserve == TextCore::DocumentBufferReserve);

    struct PlacedGutterColumn
    {
        GutterColumn Column = {};
        i32 OffsetX = 0;
        i32 Width = 0;
    };

    struct Result::Data
    {
        TextCore::EditRenderData Edit = {};
        Color GutterColor = {};
        i32 GutterWidth = 0;
        i32 NumbersLeftOffset = 0;
        i32 NumbersRightOffset = 0;
        const PlacedGutterColumn* GutterColumns = nullptr;
        u32 GutterColumnCount = 0;
        ValidationState Status = ValidationState::None;
        bool LineNumbers = false;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 11);
        TextCore::CaptureEditData(arena, &value, data.Edit);
        Json::ObjectSet(arena, &value, S("lineNumbers"), Json::MakeBool(data.LineNumbers));
        Json::ObjectSet(arena, &value, S("gutterColumns"), Json::MakeNumber(data.GutterColumnCount));
        Json::ObjectSet(arena, &value, S("lineGaps"), Json::MakeNumber(data.Edit.Frame.Map.GapCount));
        Json::ObjectSet(arena, &value, S("firstVisibleLine"), Json::MakeNumber(data.Edit.Frame.ScrollLine));
        Json::ObjectSet(arena, &value, S("scrollOffsetY"), CaptureLength(data.Edit.Frame.ScrollOffsetY));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    namespace
    {
        constexpr u16 c_minThumbDesign = 24;
        constexpr u16 c_gutterGapDesign = 8;

        struct ViewportController
        {
            ScrollCore::State Vertical = {};
            f32 Horizontal = 0.0f;
            f32 Width = 0.0f;
            f32 Height = 0.0f;
            f32 PendingScrollY = 0.0f;
            f32 PendingScrollX = 0.0f;
            f32 MaxY = 0.0f;
            f32 Scale = 0.0f;
            u32 LastBuildFrame = 0;
            ViewportInfo Frame = {};
            u8 ScrollPastEnd : 1 = true;
            u8 WrapText : 1 = true;
            u8 HasPendingScrollY : 1 = false;
            u8 HasPendingScrollX : 1 = false;
            u8 HasBounds : 1 = false;

            void Reset()
            {
                Vertical = {};
                Horizontal = 0.0f;
                MaxY = 0.0f;
                LastBuildFrame = 0;
                HasPendingScrollY = false;
                HasPendingScrollX = false;
                HasBounds = false;
                Frame = {};
            }

            void FollowScale()
            {
                const f32 ratio = UI::Internal::TakeScaleChange(&Scale);
                ScrollCore::Rescale(&Vertical, ratio);
                f32* const lengths[] = { &Horizontal, &Width, &Height, &PendingScrollY, &PendingScrollX, &MaxY };
                for (f32* length : lengths) *length *= ratio;
            }

            void UpdateBounds(const TextCore::LineMap& map, u32 buildFrame)
            {
                const ScrollCore::Metrics metrics = Metrics(map);
                MaxY = ScrollCore::ToPixels(metrics, ScrollCore::MaxPt(metrics));
                LastBuildFrame = buildFrame;
                HasBounds = true;
            }

            ScrollCore::Metrics Metrics(const TextCore::LineMap& map) const
            {
                ScrollCore::Metrics metrics = {};
                if (!map.Layout) return metrics;
                metrics.RowCount = (i64)map.TotalRows();
                if (map.Layout->RowTops)
                {
                    metrics.Context = (void*)map.Layout;
                    metrics.RowStart = [](i64 row, void* layout) { return (f32)((const TextCore::Layout*)layout)->RowTops[row]; };
                    metrics.RowExtent = [](i64 row, void* layout)
                    {
                        const u32* tops = ((const TextCore::Layout*)layout)->RowTops;
                        return (f32)(tops[row + 1] - tops[row]);
                    };
                    metrics.RowAtPixel = [](f32 pixel, void* layout) { return (i64)((const TextCore::Layout*)layout)->RowAtPixel((u32)pixel); };
                }
                else metrics.Stride = map.LineHeight();
                metrics.ViewportExtent = ScrollPastEnd ? min(Height, LastRowHeight(map)) : Height;
                return metrics;
            }

            static f32 LastRowHeight(const TextCore::LineMap& map)
            {
                const u32* tops = map.Layout->RowTops;
                const u32 rows = map.TotalRows();
                return tops && rows ? (f32)(tops[rows] - tops[rows - 1]) : map.LineHeight();
            }

            ScrollCore::Pt DisplayedPt(const TextCore::LineMap& map) const
            {
                return ScrollCore::Displayed(Metrics(map), Vertical);
            }

            f32 ScrollPixels(const TextCore::LineMap& map) const
            {
                const ScrollCore::Metrics metrics = Metrics(map);
                return ScrollCore::ToPixels(metrics, ScrollCore::Displayed(metrics, Vertical));
            }

            f32 ContentHeight(const TextCore::LineMap& map) const
            {
                if (!map.Layout) return 0.0f;
                const f32 document = map.TotalHeight();
                if (!ScrollPastEnd) return document;
                return document + max(0.0f, Height - LastRowHeight(map));
            }

            f32 MaxScrollX(const TextCore::Layout* layout) const
            {
                return WrapText || !layout ? 0.0f : max(0.0f, layout->ContentWidth - Width);
            }

            void ApplyPendingY(const TextCore::LineMap& map)
            {
                const ScrollCore::Metrics metrics = Metrics(map);
                if (HasPendingScrollY)
                {
                    ScrollCore::SnapToPixels(metrics, &Vertical, PendingScrollY);
                    HasPendingScrollY = false;
                }
                ScrollCore::ClampState(metrics, &Vertical);
            }

            void ApplyPendingX(const TextCore::LineMap& map)
            {
                if (HasPendingScrollX)
                {
                    Horizontal = PendingScrollX;
                    const bool awaitingBounds = !HasBounds && Width <= 0;
                    HasPendingScrollX = !WrapText && PendingScrollX > 0
                        && (awaitingBounds || TextCore::AdvanceContentWidth(map.Layout, PendingScrollX + Width));
                    if (HasPendingScrollX) UI::RequestNextFrame(UI::FrameReason::Layout);
                }
                Horizontal = max(0.0f, min(Horizontal, MaxScrollX(map.Layout)));
            }

            void ApplyWheel(const TextCore::LineMap& map, WheelDelta delta, bool precise, bool rowSnap)
            {
                const ScrollCore::Metrics metrics = Metrics(map);
                ScrollCore::ApplyDelta(metrics, &Vertical, delta.Y, !precise, rowSnap);
                if (delta.X != 0.0f)
                {
                    const f32 origin = HasPendingScrollX && delta.X > 0 ? PendingScrollX : Horizontal;
                    PendingScrollX = max(0.0f, origin + delta.X);
                    HasPendingScrollX = true;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }

            void ApplyScrollbar(const TextCore::LineMap& map, f32 scrollPixels, bool rowSnap)
            {
                const ScrollCore::Metrics metrics = Metrics(map);
                if (rowSnap)
                    ScrollCore::SnapTo(metrics, &Vertical, ScrollCore::AlignToRow(metrics, ScrollCore::FromPixels(metrics, scrollPixels)));
                else
                    ScrollCore::SnapToPixels(metrics, &Vertical, scrollPixels);
            }

            void RevealCaret(const TextCore::LineMap& map, u32 cursor, bool programmaticReveal, RevealAlignment alignment)
            {
                if (!map.Layout || Height <= 0.0f) return;
                HasPendingScrollX = false;

                const TextCore::Caret caret = TextCore::CaretFromIndex(map.Layout, cursor);
                const ScrollCore::Metrics metrics = Metrics(map);
                const ScrollCore::Pt current = ScrollCore::Displayed(metrics, Vertical);
                const i64 caretRow = (i64)TextCore::VisualRowOfLine(map, caret.LineIndex);
                const i64 totalRows = (i64)map.TotalRows();
                const f32 lineHeight = ScrollCore::RowExtentAt(metrics, caretRow);
                const f32 lineTopInView = ScrollCore::Distance(metrics, current, { caretRow, 0.0f });

                if (programmaticReveal && alignment == RevealAlignment::Center)
                {
                    const f32 targetPixels = ScrollCore::ToPixels(metrics, { caretRow, 0.0f }) - (Height - lineHeight) * 0.5f;
                    ScrollCore::SnapToPixels(metrics, &Vertical, targetPixels);
                }
                else if (programmaticReveal && caretRow == totalRows - 1)
                {
                    ScrollCore::SnapTo(metrics, &Vertical, { caretRow, 0.0f });
                }
                else if (lineTopInView < 0.0f)
                {
                    ScrollCore::SnapTo(metrics, &Vertical, { caretRow, 0.0f });
                }
                else if (lineTopInView + lineHeight > Height)
                {
                    ScrollCore::SnapTo(metrics, &Vertical, { caretRow, lineHeight - Height });
                }

                if (WrapText || Width <= 0.0f)
                {
                    Horizontal = 0.0f;
                    return;
                }
                Horizontal = TextCore::ScrollCaretX(caret.X, Horizontal, map.Layout->ContentWidth, Width);
            }

            TextCore::Frame TextFrame(const TextCore::LineMap& map) const
            {
                const ScrollCore::Pt pt = DisplayedPt(map);
                return {
                    .Layout = map.Layout,
                    .ScrollX = Horizontal,
                    .ScrollLine = (u32)max(0LL, pt.Idx),
                    .ScrollOffsetY = pt.Off,
                    .Multiline = true,
                    .Map = map,
                };
            }

            ViewportInfo Snapshot(const TextCore::Frame& frame) const
            {
                const TextCore::LineMap& map = frame.Map;
                return {
                    .FirstVisibleLine = frame.ScrollLine,
                    .ScrollOffsetY = frame.ScrollOffsetY,
                    .LineHeight = map.LineHeight(),
                    .ScrollY = ScrollCore::ToPixels(Metrics(map), { frame.ScrollLine, frame.ScrollOffsetY }),
                    .ScrollX = frame.ScrollX,
                    .ContentHeight = ContentHeight(map),
                    .ViewportHeight = Height,
                    .TotalVisualRows = map.TotalRows(),
                };
            }
        };
    }

    struct State
    {
        TextCore::State* Edit = nullptr;
        ViewportController View = {};
        TextCore::EditSession Session = {};
        const TextCore::EditHooks* Hooks = nullptr;

        u8 SelectionRequested : 1 = false;
        u8 SelectionFocusRequested : 1 = false;
        u8 RevealSelectionRequested : 1 = false;

        u32 RequestedSelectionStart = 0;
        u32 RequestedSelectionEnd = 0;
        RevealAlignment RequestedRevealAlignment = RevealAlignment::Nearest;
        f32 RevealViewportWidth = -1.0f;
        f32 RevealViewportHeight = -1.0f;

        Element* _FrameOuter = nullptr;
        ElementResult _FrameContentResult = {};
        u8 _FrameChanged : 1 = false;
    };

    namespace
    {
        void DestroyState(State* state) { TextCore::ReleaseState(state->Edit); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TextEditor::State");
    }

    State* MakeState(u32 initialCapacity)
    {
        State* state = g_statePool.Alloc();
        state->Edit = TextCore::MakeState(
            { .Editable = true, .DocumentEditor = true, .InitialCapacity = initialCapacity });
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    TextCore::State* EditState(State* state) { return state->Edit; }
    void SetHooks(State* state, const TextCore::EditHooks* hooks) { state->Hooks = hooks; }

    TextView Text(const State* state)
    {
        const SString text = state ? TextCore::PeekText(state->Edit) : SString{};
        return text.Data ? TextView{ text.Data->Base, text.Data->Length } : TextView{};
    }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (!state) return;
        TextCore::SetText(state->Edit, text, length);
        TextCore::SetSelection(state->Edit, 0, 0);
        state->View.Reset();
        state->SelectionRequested = false;
        state->SelectionFocusRequested = false;
        state->RevealSelectionRequested = false;
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
    }

    bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length)
    {
        if (!state) return false;
        return TextCore::ReplaceRange(state->Edit, start, end, text, length);
    }

    void Clear(State* state)
    {
        SetText(state, nullptr, 0);
    }

    namespace
    {
        bool IsWordChar(SChar c)
        {
            return SChar_IsDigitAscii(c) || SChar_IsLetterAscii(c) || c == u'_';
        }

        bool MatchesAt(const SChar* buf, u32 len, u32 at, const SChar* query, u32 queryLen, const FindOptions& options)
        {
            if (at + queryLen > len) return false;
            if (!SStr_EqualsCounted(buf + at, queryLen, query, queryLen, options.CaseSensitive)) return false;
            if (options.WholeWord)
            {
                if (at > 0 && IsWordChar(buf[at - 1])) return false;
                if (at + queryLen < len && IsWordChar(buf[at + queryLen])) return false;
            }
            return true;
        }
    }

    Match FindNext(const State* state, const SChar* query, u32 queryLength, u32 fromOffset, const FindOptions& options)
    {
        if (!state || !query || queryLength == 0) return {};
        const TextView text = Text(state);
        const u32 len = text.Length;
        if (queryLength > len) return {};
        const SChar* buf = text.Data;
        const u32 maxStart = len - queryLength;
        const u32 start = min(fromOffset, len);

        for (u32 i = start; i <= maxStart; ++i)
        {
            if (MatchesAt(buf, len, i, query, queryLength, options)) return { i, i + queryLength, true };
        }
        if (options.WrapAround)
        {
            const u32 wrapEnd = min(start, maxStart + 1);
            for (u32 i = 0; i < wrapEnd; ++i)
            {
                if (MatchesAt(buf, len, i, query, queryLength, options)) return { i, i + queryLength, true };
            }
        }
        return {};
    }

    Match FindPrevious(const State* state, const SChar* query, u32 queryLength, u32 fromOffset, const FindOptions& options)
    {
        if (!state || !query || queryLength == 0) return {};
        const TextView text = Text(state);
        const u32 len = text.Length;
        if (queryLength > len) return {};
        const SChar* buf = text.Data;
        const u32 maxStart = len - queryLength;
        const u32 limit = min(fromOffset, len);

        if (limit >= queryLength)
        {
            const u32 first = min(limit - queryLength, maxStart);
            for (u32 i = first + 1; i > 0; --i)
            {
                const u32 at = i - 1;
                if (MatchesAt(buf, len, at, query, queryLength, options)) return { at, at + queryLength, true };
            }
        }
        if (options.WrapAround)
        {
            const u32 stop = limit >= queryLength ? min(limit - queryLength, maxStart) + 1 : 0;
            for (u32 i = maxStart + 1; i > stop; --i)
            {
                const u32 at = i - 1;
                if (MatchesAt(buf, len, at, query, queryLength, options)) return { at, at + queryLength, true };
            }
        }
        return {};
    }

    u32 CountMatches(const State* state, const SChar* query, u32 queryLength, const FindOptions& options)
    {
        if (!state || !query || queryLength == 0) return 0;
        FindOptions noWrap = options;
        noWrap.WrapAround = false;
        u32 count = 0;
        u32 pos = 0;
        while (true)
        {
            const Match m = FindNext(state, query, queryLength, pos, noWrap);
            if (!m.Found) break;
            count++;
            pos = m.End;
        }
        return count;
    }

    u32 ReplaceAll(State* state, const SChar* query, u32 queryLength, const SChar* replacement, u32 replacementLength,
        const FindOptions& options)
    {
        if (!state || !query || queryLength == 0 || (replacementLength > 0 && !replacement)) return 0;
        const TextView text = Text(state);
        const u32 len = text.Length;
        if (queryLength > len) return 0;
        const SChar* buf = text.Data;

        FindOptions noWrap = options;
        noWrap.WrapAround = false;

        u32 count = 0;
        u32 firstStart = 0;
        u32 lastEnd = 0;
        for (u32 pos = 0;;)
        {
            const Match m = FindNext(state, query, queryLength, pos, noWrap);
            if (!m.Found) break;
            if (count == 0) firstStart = m.Start;
            lastEnd = m.End;
            count++;
            pos = m.End;
        }
        if (count == 0) return 0;

        const u64 spanLen = (u64)(lastEnd - firstStart);
        const u64 outLen64 = spanLen - (u64)count * queryLength + (u64)count * replacementLength;
        if (outLen64 > UINT32_MAX) return 0;
        const u32 outLen = (u32)outLen64;

        const SArenaTemp scratch = SArena_BeginScratch();
        SChar* out = outLen > 0 ? SArena_PushArray<SChar>(scratch.Arena, outLen) : nullptr;
        u32 write = 0;
        u32 cursor = firstStart;
        for (u32 n = 0; n < count; ++n)
        {
            const Match m = FindNext(state, query, queryLength, cursor, noWrap);
            if (m.Start > cursor)
            {
                const u32 gap = m.Start - cursor;
                memcpy(out + write, buf + cursor, gap * sizeof(SChar));
                write += gap;
            }
            if (replacementLength > 0)
            {
                memcpy(out + write, replacement, replacementLength * sizeof(SChar));
                write += replacementLength;
            }
            cursor = m.End;
        }
        const bool ok = ReplaceRange(state, firstStart, lastEnd, out, outLen);
        SArena_EndScratch(scratch);
        if (ok) TextCore::ResetEdits(state->Edit);
        return ok ? count : 0;
    }

    u64 Revision(const State* state)
    {
        return state ? TextCore::GetRevision(state->Edit) : 0;
    }

    Opt<u32> EditsSince(const State* state, u64 sinceRevision, EditDelta* out, u32 capacity)
    {
        if (!state) return {};
        return TextCore::EditsSince(state->Edit, sinceRevision, out, capacity);
    }

    SelectionRange Selection(const State* state)
    {
        if (!state) return {};
        const u32 cursor = TextCore::GetCursor(state->Edit);
        const u32 mark = TextCore::GetMark(state->Edit);
        return { min(cursor, mark), max(cursor, mark) };
    }

    void SelectRange(State* state, u32 start, u32 end, bool focus, RevealAlignment alignment)
    {
        if (!state) return;

        const u32 low = min(start, end);
        const u32 high = max(start, end);
        TextCore::SetSelection(state->Edit, low, high);

        const SelectionRange selection = Selection(state);
        state->RequestedSelectionStart = selection.Start;
        state->RequestedSelectionEnd = selection.End;
        state->SelectionRequested = true;
        state->SelectionFocusRequested = focus;
        state->RevealSelectionRequested = true;
        state->RequestedRevealAlignment = alignment;
        state->RevealViewportWidth = -1.0f;
        state->RevealViewportHeight = -1.0f;
    }

    void RequestFocus(State* state, bool selectAll)
    {
        if (state) TextCore::RequestEditFocus(&state->Session, selectAll);
    }

    bool IsFocused(const State* state) { return state && state->Session.WasKeyboardActive; }

    namespace
    {
        struct ViewportResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("textEditorViewport");
        };

        Physical::Rect TextRect(const Physical::Rect& content, i32 gutterWidth)
        {
            Physical::Rect rect = content;
            rect.Left = content.Left + gutterWidth;
            return rect;
        }

        struct GutterGeometry
        {
            const TextCore::Block* Block = nullptr;
            Physical::Rect LaneRect = {};

            static Physical::Rect LineRect(const void* ctx, u32 paragraphIndex)
            {
                const auto* g = (const GutterGeometry*)ctx;
                const TextCore::Layout* layout = g->Block->Layout;
                if (!layout || layout->LineCount == 0 || paragraphIndex >= layout->ParagraphCount) return {};
                const u32 firstWrapped = TextCore::FirstLineOfParagraph(layout, paragraphIndex);
                u32 lastWrapped = firstWrapped;
                while (lastWrapped + 1 < layout->LineCount && layout->ParagraphAtLine(lastWrapped + 1) == paragraphIndex)
                    lastWrapped++;
                Physical::Rect r = TextCore::LineRect(*g->Block, firstWrapped);
                if (lastWrapped != firstWrapped) r.Bottom = TextCore::LineRect(*g->Block, lastWrapped).Bottom;
                r.Left = g->LaneRect.Left;
                r.Right = g->LaneRect.Right;
                return r;
            }

            static i32 BoundaryY(const void* ctx, u32 beforeLine)
            {
                const auto* g = (const GutterGeometry*)ctx;
                const TextCore::Layout* layout = g->Block->Layout;
                if (!layout || layout->LineCount == 0) return g->LaneRect.Top;
                if (beforeLine < layout->ParagraphCount)
                    return TextCore::LineRect(*g->Block, TextCore::FirstLineOfParagraph(layout, beforeLine)).Top;
                return TextCore::RowTop(*g->Block, (i64)g->Block->Map.TotalRows());
            }
        };

        void RenderGutter(const Result::Data* d, const Physical::Rect& bandBounds, const Physical::Rect& content)
        {
            const TextCore::Layout* layout = d->Edit.Frame.Layout;
            const bool hasCols = d->GutterColumns && d->GutterColumnCount > 0;
            if (!layout || (!d->LineNumbers && !hasCols)) return;

            i32 gutterRight = min(bandBounds.Right, content.Left + d->GutterWidth);
            if (d->GutterWidth <= 0 && hasCols)
            {
                for (u32 i = 0; i < d->GutterColumnCount; i++)
                {
                    const PlacedGutterColumn& placed = d->GutterColumns[i];
                    if (placed.Column.Side == GutterSide::LeftEdge && placed.Width > 0)
                        gutterRight = max(gutterRight, min(bandBounds.Right, bandBounds.Left + placed.Width));
                }
            }

            Renderer::PushClipRect({ bandBounds.Left, content.Top, gutterRight, content.Bottom });
            const f32 scrollY = d->Edit.Frame.ScrollOffsetY;
            const bool translated = scrollY != 0.0f;
            if (translated) Renderer::PushMatrix({ 1, 0, 0, 1, 0, -scrollY });

            const i32 drawTop = content.Top + (i32)floorf(scrollY);
            const i32 drawBottom = content.Bottom + (i32)ceilf(scrollY);
            const Physical::Rect gutterBand = { bandBounds.Left, drawTop, gutterRight, drawBottom };

            const TextCore::Block block = TextCore::FrameBlock(d->Edit.Frame, content);
            u32 firstWrapped = 0;
            u32 lastWrapped = 0;
            TextCore::VisibleLines(block, &firstWrapped, &lastWrapped);

            const u32 firstLogical = firstWrapped < lastWrapped ? layout->ParagraphAtLine(firstWrapped) : 0;
            const u32 lastLogical = firstWrapped < lastWrapped ? layout->ParagraphAtLine(lastWrapped - 1) + 1 : 0;

            auto drawColumns = [&](bool leftEdgeOnly)
            {
                if (!hasCols) return;
                for (u32 i = 0; i < d->GutterColumnCount; i++)
                {
                    const PlacedGutterColumn& placed = d->GutterColumns[i];
                    const bool isLeftEdge = placed.Column.Side == GutterSide::LeftEdge;
                    if (isLeftEdge != leftEdgeOnly || !placed.Column.Draw) continue;

                    Physical::Rect lane = { content.Left + placed.OffsetX, drawTop,
                                    content.Left + placed.OffsetX + placed.Width, drawBottom };
                    if (isLeftEdge)
                    {
                        lane.Left = bandBounds.Left;
                        lane.Right = placed.Width > 0 ? min(gutterRight, bandBounds.Left + placed.Width) : gutterRight;
                    }

                    GutterGeometry geom = { &block, lane };
                    const GutterDrawContext drawCtx = {
                        .LaneRect = lane,
                        .BandRect = gutterBand,
                        .FirstLine = firstLogical,
                        .LastLine = lastLogical,
                        .LineCount = layout->ParagraphCount,
                        .LineHeight = layout->LineHeight,
                        ._LineRect = GutterGeometry::LineRect,
                        ._BoundaryY = GutterGeometry::BoundaryY,
                        ._Ctx = &geom,
                    };
                    placed.Column.Draw(placed.Column.UserData, drawCtx);
                }
            };

            drawColumns(true);

            if (d->LineNumbers)
            {
                const i32 numbersLeft = content.Left + d->NumbersLeftOffset;
                const i32 numbersRight = content.Left + d->NumbersRightOffset;
                for (u32 i = firstWrapped; i < lastWrapped; i++)
                {
                    const u32 paragraph = layout->ParagraphAtLine(i);
                    if (i == 0 || layout->ParagraphAtLine(i - 1) != paragraph)
                    {
                        SChar text[16] = {};
                        SStr_Format(text, S("%u"), paragraph + 1);
                        Physical::Rect row = TextCore::LineRect(block, i);
                        row.Left = numbersLeft;
                        row.Right = numbersRight;
                        Renderer::DrawString(SString_FromCStr(GetArena(), text), row, d->GutterColor, layout->Font,
                            Renderer::TextAlign::MiddleRight, Renderer::TextOverflow::Visible);
                    }
                }
            }

            drawColumns(false);

            if (translated) Renderer::PopMatrix();
            Renderer::PopClipRect();
        }

        const Result::Data* EditorData(const Element* viewport)
        {
            const Element* owner = VisualParentOf(viewport);
            return owner && owner->Is<Result>() ? &owner->DataAs<Result>() : nullptr;
        }

        void RenderEditor(Element* element)
        {
            const Result::Data* d = EditorData(element);
            if (!d || !d->Edit.Frame.Layout) return;

            const Physical::Rect content = element->Geometry.ContentRect;
            const Physical::Rect fullWidth = element->Geometry.PaddingRect;
            const Physical::Rect bandBounds = { fullWidth.Left, content.Top, fullWidth.Right, content.Bottom };

            TextCore::PaintGapBands(d->Edit, bandBounds, content);
            TextCore::PaintLineBands(d->Edit, bandBounds, content);
            RenderGutter(d, bandBounds, content);
            TextCore::PaintEditContent(d->Edit, TextRect(content, d->GutterWidth));
        }

        TextCore::Block WindowBlock(const State* state)
        {
            if (!state || !Internal::IsFrameDataActive() || state->View.LastBuildFrame != GetCurrentFrame()) return {};
            const Element* viewport = state->_FrameContentResult.Box;
            const Result::Data* data = EditorData(viewport);
            const TextCore::Layout* layout = TextCore::GetLayout(state->Edit);
            if (!data || !layout || !layout->LineCount || layout != data->Edit.Frame.Layout) return {};

            const Physical::Rect rect = TextRect(viewport->Geometry.ContentRect, data->GutterWidth);
            if (rect.Left >= rect.Right || rect.Top >= rect.Bottom) return {};
            TextCore::Block block = TextCore::FrameBlock(data->Edit.Frame, Internal::WindowRect(viewport, rect));
            block.Viewport = RectIntersection(block.Content, Internal::HitRect(viewport));
            return block;
        }
    }

    ViewportInfo Viewport(const State* state)
    {
        return state ? state->View.Frame : ViewportInfo{};
    }

    Opt<Physical::Rect> CaretRect(const State* state, u32 offset)
    {
        const TextCore::Block block = WindowBlock(state);
        if (!block.Layout || offset > block.Layout->TextLength) return {};
        return TransformRect(TextCore::CaretRect(block, offset),
            Physical::Offset{ -(i32)roundf(block.ScrollX), -(i32)roundf(block.ScrollY) });
    }

    Opt<u32> OffsetAtPoint(const State* state, Physical::Point point)
    {
        return TextCore::OffsetAtPoint(WindowBlock(state), point);
    }

    void SetScrollY(State* state, f32 scrollY)
    {
        if (!state) return;
        const f32 target = isfinite(scrollY) ? max(0.0f, scrollY) : 0.0f;
        const f32 effective = state->View.HasBounds ? min(target, state->View.MaxY) : target;
        const bool movesDisplayed = !state->View.HasBounds
            || state->View.Vertical.Debt != 0.0f
            || fabsf(state->View.Frame.ScrollY - effective) > 1e-3f;
        const bool changedPending = !state->View.HasPendingScrollY || state->View.PendingScrollY != target;
        if (!movesDisplayed && !changedPending) return;
        if (changedPending && (movesDisplayed || state->View.LastBuildFrame != UI::GetCurrentFrame()))
        {
            state->View.PendingScrollY = target;
            state->View.HasPendingScrollY = true;
        }
        if (movesDisplayed && (!state->View.HasBounds || state->View.LastBuildFrame == UI::GetCurrentFrame()))
            UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void SetScrollX(State* state, f32 scrollX)
    {
        if (!state) return;
        const f32 target = isfinite(scrollX) ? max(0.0f, scrollX) : 0.0f;
        const TextCore::Layout* layout = TextCore::GetLayout(state->Edit);
        const bool bounded = state->View.HasBounds && layout && !layout->HasUnmeasuredWidth();
        const f32 effective = bounded ? min(target, state->View.MaxScrollX(layout)) : target;
        const bool movesDisplayed = !state->View.HasBounds || fabsf(state->View.Frame.ScrollX - effective) > 1e-3f;
        const bool changedPending = !state->View.HasPendingScrollX || state->View.PendingScrollX != target;
        if (changedPending && (movesDisplayed || state->View.HasPendingScrollX || state->View.LastBuildFrame != UI::GetCurrentFrame()))
        {
            state->View.PendingScrollX = target;
            state->View.HasPendingScrollX = true;
        }
        if (movesDisplayed && (!state->View.HasBounds || state->View.LastBuildFrame == UI::GetCurrentFrame()))
            UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void SetScroll(State* state, f32 scrollY, f32 scrollX)
    {
        SetScrollY(state, scrollY);
        SetScrollX(state, scrollX);
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);
        const u64 frameTimeUs = UI::GetFrameTimeUs();

        TextCore::BeginEditFrame(&state->Session, state->Edit, true, options._ReadOnly, false, options._MaxLength);
        state->View.ScrollPastEnd = options._ScrollPastEnd;
        state->View.WrapText = options._WrapText;
        state->View.FollowScale();

        const ElementText mergedText = IsComponentPart(id) ? options.Text : options.Text.WithDefaults(GetInheritedStyle().Text);
        const Renderer::FontSpec font = mergedText.ToFontSpec((u16)Theme::FontSize());
        const u8 decorations = options.Text.ResolvedDecorations();
        f32 lineHeightOverride = 0.0f;
        const UI::LineHeight resolvedLineHeight = mergedText.ResolvedLineHeight();
        if (resolvedLineHeight.IsSet())
        {
            const f32 naturalLineHeight = Renderer::MeasureFontMetrics(font).LineHeight;
            lineHeightOverride = max(1.0f, ceilf(resolvedLineHeight.Resolve(naturalLineHeight, font.Size)));
        }

        ElementOptions defaults = Chrome::FieldFrame(options._Size, options._Style, options._Status)
                                      .Width(SizeFill())
                                      .Height(SizeFill())
                                      .Row()
                                      .Overflow(Overflow::Hidden)
                                      .Clickable()
                                      .Hoverable()
                                      .KeyboardActivatable()
                                      .AcceptsText(!options._ReadOnly);
        defaults.Layout.MinHeight = {};
        ElementOptions outerOpts = options.WithDefaults(defaults);
        ElementOptions contentOpts = {};
        contentOpts.Behavior = UI::Internal::TakeFocusOptions(outerOpts.Behavior);
        outerOpts.SuppressHoverOverlay().SuppressPressedOverlay();
        const Padding textPadding = *outerOpts.Layout.Padding;
        outerOpts.Layout.Padding = Padding(0);

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        const f32 wrapWidth = options._WrapText ? max(0.0f, state->View.Width) : 0.0f;
        const auto resolveLayout = [&]() {
            return TextCore::ResolveLayout(state->Edit, GetArena(), wrapWidth, font, nullptr, 0, lineHeightOverride, !options._WrapText);
        };
        const TextCore::Layout* layout = resolveLayout();

        auto buildMap = [&](const TextCore::Layout* activeLayout) -> TextCore::LineMap {
            return (options._LineGaps && options._LineGapCount > 0)
                ? TextCore::BuildLineMap(GetArena(), activeLayout, options._LineGaps, options._LineGapCount)
                : TextCore::BuildLineMap(nullptr, activeLayout);
        };

        TextCore::LineMap lineMap = buildMap(layout);

        i32 gutterWidth = 0;
        i32 numbersLeftOffset = 0;
        i32 numbersRightOffset = 0;
        PlacedGutterColumn* placedCols = nullptr;
        const u32 colCount = options._GutterColumns ? options._GutterColumnCount : 0;
        bool hasDedicatedCol = false;
        if (colCount > 0)
        {
            placedCols = SArena_PushArray<PlacedGutterColumn>(GetArena(), colCount);
            for (u32 i = 0; i < colCount; i++)
            {
                placedCols[i] = { options._GutterColumns[i], 0, ToPhysical(options._GutterColumns[i].Width) };
                if (options._GutterColumns[i].Side != GutterSide::LeftEdge) hasDedicatedCol = true;
            }
        }
        const u16 defaultGutterPad = Sp(c_gutterGapDesign);
        const u16 gutterLeftPad = ToPhysical(options._GutterLeftPad.Or(defaultGutterPad));
        const u16 gutterRightPad = ToPhysical(options._GutterRightPad.Or(defaultGutterPad));
        if (options._LineNumbers || hasDedicatedCol)
        {
            i32 cursorX = gutterLeftPad;
            bool hasBefore = false;
            u16 pendingGap = 0;
            for (u32 i = 0; i < colCount; i++)
            {
                if (placedCols[i].Column.Side != GutterSide::BeforeNumbers) continue;
                if (hasBefore) cursorX += ToPhysical(pendingGap);
                placedCols[i].OffsetX = cursorX;
                cursorX += placedCols[i].Width;
                pendingGap = placedCols[i].Column.Gap;
                hasBefore = true;
            }
            if (options._LineNumbers)
            {
                if (hasBefore) cursorX += ToPhysical(pendingGap);
                u32 digits = 1;
                for (u32 value = layout->ParagraphCount; value >= 10; value /= 10) digits++;
                const u32 minDigits = min(max(1u, options._GutterMinDigits), 15u);
                if (digits < minDigits) digits = minDigits;

                SChar sample[16] = {};
                for (u32 i = 0; i < digits; i++) sample[i] = u'0';
                const Physical::Size measured = Renderer::MeasureString(sample, digits, font);
                numbersLeftOffset = cursorX;
                cursorX += (i32)measured.Width;
                numbersRightOffset = cursorX;
                pendingGap = 0;
            }
            for (u32 i = 0; i < colCount; i++)
            {
                if (placedCols[i].Column.Side != GutterSide::AfterNumbers) continue;
                if (cursorX > gutterLeftPad) cursorX += ToPhysical(max(pendingGap, placedCols[i].Column.Gap));
                pendingGap = 0;
                placedCols[i].OffsetX = cursorX;
                cursorX += placedCols[i].Width;
            }
            gutterWidth = cursorX + gutterRightPad;
        }

        Result::Data* renderData = &outer.DataAs<Result>();
        *renderData = {};
        renderData->Edit.ReadOnly = options._ReadOnly;
        renderData->Edit.Hooks = state->Hooks;
        renderData->Edit.Decorations = decorations;
        renderData->Edit.DecorationColor = options.Text.DecorationColorOpt();
        renderData->Edit.DecorationThickness = options.Text.ResolvedDecorationThickness();

        state->View.ApplyPendingY(lineMap);
        const ScrollCore::Metrics scrollMetrics = state->View.Metrics(lineMap);
        ScrollAxes scrollAxes = ScrollAxes::None;
        if (ScrollCore::ToPixels(scrollMetrics, ScrollCore::MaxPt(scrollMetrics)) > 0.0f) scrollAxes = ScrollAxes::Vertical;
        if (layout->HasUnmeasuredWidth() || state->View.MaxScrollX(layout) > 0.0f)
            scrollAxes = scrollAxes | ScrollAxes::Horizontal;

        contentOpts.Layout.Width = SizeFill();
        contentOpts.Layout.Height = SizeFill();
        contentOpts.Layout.FlexGrow = 1;
        contentOpts.Layout.Padding = textPadding;
        contentOpts.Layout.Overflow = scrollAxes != ScrollAxes::None ? Overflow::Scroll : Overflow::Hidden;
        contentOpts.Behavior.MouseClickable = true;
        contentOpts.Behavior.Hoverable = true;
        contentOpts.Behavior.SuppressHoverOverlay = true;
        contentOpts.Behavior.SuppressPressedOverlay = true;
        contentOpts.Style.Cursor = Cursor::IBeam;
        contentOpts.Style.RenderBackground = RenderEditor;
        Element& content = MakeElement<ViewportResult>(S("__te_content"), contentOpts);
        const Physical::Rect textRect = TextRect(content.Geometry.ContentRect, gutterWidth);
        state->View.Width = (f32)max(0, textRect.Right - textRect.Left);

        ConsumeScrollEvents(content.ID, scrollAxes, [&](const Event& evt, WheelDelta delta)
        {
            state->View.ApplyWheel(lineMap, delta, evt.IsPreciseScroll(), options._RowSnap);
        });

        state->View.ApplyPendingX(lineMap);
        ScrollCore::Advance(&state->View.Vertical);
        ReportScrollEnds(&content,
            ScrollCore::Compare(state->View.Vertical.Target, {}) <= 0,
            ScrollCore::Compare(state->View.Vertical.Target, ScrollCore::MaxPt(scrollMetrics)) >= 0,
            !state->View.HasPendingScrollX && state->View.Horizontal <= 0.0f,
            !layout->HasUnmeasuredWidth() && state->View.Horizontal >= state->View.MaxScrollX(layout));

        state->_FrameContentResult = ResultFromElement(&content);

        TextCore::ApplyFocusRequests(&state->Session, state->Edit, content.ID, options._AutoFocus);

        if (state->SelectionRequested)
        {
            TextCore::SetSelection(state->Edit, state->RequestedSelectionStart, state->RequestedSelectionEnd);
            if (state->SelectionFocusRequested)
            {
                SetKeyboardFocus(content.ID);
                state->Session.LastActivityTimeUs = frameTimeUs;
            }
            state->SelectionRequested = false;
            state->SelectionFocusRequested = false;
        }

        TextCore::EditView view = {};
        view.FocusTarget = content.ID;
        view.TextElement = &content;
        view.Frame = state->View.TextFrame(lineMap);
        view.TextRect = textRect;
        view.ViewportHeight = state->View.Height;
        const TextCore::EditOutcome outcome = TextCore::ProcessEditInput(&state->Session, state->Edit, state->_FrameContentResult, view, state->Hooks);
        UI::Internal::ApplyFocusedBorder(outer, state->Session.WasKeyboardActive);

        if (outcome.Changed || outcome.CaretMoved || state->RevealSelectionRequested || state->Hooks)
        {
            layout = resolveLayout();
            lineMap = buildMap(layout);
        }
        const u32 cursor = TextCore::GetCursor(state->Edit);

        if (outcome.CaretMoved || state->RevealSelectionRequested)
        {
            state->View.RevealCaret(lineMap, cursor, state->RevealSelectionRequested,
                state->RevealSelectionRequested ? state->RequestedRevealAlignment : RevealAlignment::Nearest);
            state->Session.LastActivityTimeUs = frameTimeUs;
        }

        renderData->Edit.EditorIdentity = content.ID;
        renderData->Edit.Palette = TextCore::PaletteFor(mergedText.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)));
        renderData->GutterColor = options._GutterColor.Or(Theme::GetColor(Theme::ColorToken::TextSecondary));
        renderData->GutterWidth = gutterWidth;
        renderData->NumbersLeftOffset = numbersLeftOffset;
        renderData->NumbersRightOffset = numbersRightOffset;
        renderData->GutterColumns = placedCols;
        renderData->GutterColumnCount = colCount;
        renderData->Status = options._Status;
        renderData->LineNumbers = options._LineNumbers;

        state->View.Height = (f32)(view.TextRect.Bottom - view.TextRect.Top);
        state->View.UpdateBounds(lineMap, UI::GetCurrentFrame());

        if (state->RevealSelectionRequested)
        {
            const bool viewportMeasured = state->View.Width > 0.0f && state->View.Height > 0.0f;
            const bool viewportUnchanged = state->View.Width == state->RevealViewportWidth && state->View.Height == state->RevealViewportHeight;
            if (viewportMeasured && viewportUnchanged)
            {
                state->RevealSelectionRequested = false;
            }
            else if (!viewportUnchanged)
            {
                state->RevealViewportWidth = state->View.Width;
                state->RevealViewportHeight = state->View.Height;
                UI::RequestNextFrame(UI::FrameReason::Layout);
            }
        }

        if (!options._HideScrollbar)
        {
            ScrollbarResult scrollbarResult = Scrollbar(S("__te_scrollbar"), ScrollbarParams{
                                                                                 .ViewportExtent = state->View.Height,
                                                                                 .ContentExtent = state->View.ContentHeight(lineMap),
                                                                                 .ScrollPixels = state->View.ScrollPixels(lineMap),
                                                                                 .MinThumbDesign = c_minThumbDesign,
                                                                             });
            if (scrollbarResult.Changed) state->View.ApplyScrollbar(lineMap, scrollbarResult.ScrollPixels, options._RowSnap);
        }

        const TextCore::Frame frame = state->View.TextFrame(lineMap);
        TextCore::CommitEditFrame(&renderData->Edit, state->Edit, frame, CopyFrameText(options._Placeholder), state->Session);
        state->View.Frame = state->View.Snapshot(frame);

        if (options._Highlights)
        {
            TextCore::CollectEditHighlights(&renderData->Edit, state->Edit, state->View.Height,
                options._Highlights, options._HighlightsUserData);
        }
        if (options._WhitespaceMode != WhitespaceMode::None)
        {
            auto& layers = renderData->Edit.Highlights;
            layers.Whitespace = options._WhitespaceMode;
            layers.WhitespaceColor = options._WhitespaceColor.Or(Theme::GetColor(Theme::ColorToken::TextMuted));
        }

        state->_FrameOuter = &outer;
        state->_FrameChanged = outcome.Changed;

        return outer;
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!state->_FrameOuter);

        Element& outer = *state->_FrameOuter;
        state->_FrameOuter = nullptr;

        EndParent();

        Result result = MakeResult<Result>(state->_FrameContentResult, &outer);
        result.Box = ResultFromElement(&outer).Box;
        result.Changed = state->_FrameChanged;
        return result;
    }

    Result Build(const SChar* id, State* state, const Options& options)
    {
        Begin(id, state, options);
        return End(state);
    }

    struct FindBarResult::Data
    {
        u32 MatchCount = 0;
        u32 CurrentMatch = 0;
        u8 Open : 1 = false;
        u8 ShowReplace : 1 = false;
        u8 CaseSensitive : 1 = false;
        u8 WholeWord : 1 = false;
    };

    Json::Value FindBarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("showReplace"), Json::MakeBool(data.ShowReplace));
        Json::ObjectSet(arena, &value, S("caseSensitive"), Json::MakeBool(data.CaseSensitive));
        Json::ObjectSet(arena, &value, S("wholeWord"), Json::MakeBool(data.WholeWord));
        Json::ObjectSet(arena, &value, S("matchCount"), Json::MakeNumber(data.MatchCount));
        Json::ObjectSet(arena, &value, S("currentMatch"), Json::MakeNumber(data.CurrentMatch));
        return value;
    }

    struct FindBarState
    {
        TextInput::State* Query = nullptr;
        TextInput::State* Replace = nullptr;
        u8 Open : 1 = false;
        u8 ShowReplace : 1 = false;
        u8 CaseSensitive : 1 = false;
        u8 WholeWord : 1 = false;
    };

    namespace
    {
        void DestroyFindBarState(FindBarState* bar)
        {
            TextInput::ReleaseState(bar->Query);
            TextInput::ReleaseState(bar->Replace);
        }

        UI::Internal::StatePool<FindBarState, DestroyFindBarState> g_findBarPool("UI::TextEditor::FindBarState");
    }

    FindBarState* MakeFindBarState()
    {
        FindBarState* bar = g_findBarPool.Alloc();
        bar->Query = TextInput::MakeState(128);
        bar->Replace = TextInput::MakeState(128);
        return bar;
    }

    void ReleaseFindBarState(FindBarState* bar) { g_findBarPool.Free(bar); }

    void OpenFindBar(FindBarState* bar, bool showReplace)
    {
        if (!bar) return;
        bar->Open = true;
        bar->ShowReplace = showReplace;
        TextInput::RequestFocus(bar->Query, true);
    }

    void CloseFindBar(FindBarState* bar)
    {
        if (!bar) return;
        bar->Open = false;
    }

    bool IsFindBarOpen(const FindBarState* bar) { return bar && bar->Open; }

    SString FindBarQuery(const FindBarState* bar) { return bar && bar->Query ? TextInput::Text(bar->Query) : SString{}; }

    namespace
    {
        void CountAndLocateMatch(State* editor, SString query, const FindOptions& findOpts, u32* outTotal, u32* outCurrent)
        {
            *outTotal = 0;
            *outCurrent = 0;
            if (!editor || SString_IsEmpty(query)) return;

            const SelectionRange sel = Selection(editor);
            const u32 selStart = min(sel.Start, sel.End);
            const u32 selEnd = max(sel.Start, sel.End);

            FindOptions noWrap = findOpts;
            noWrap.WrapAround = false;
            u32 offset = 0;
            u32 total = 0;
            u32 current = 0;
            while (true)
            {
                const Match m = FindNext(editor, query.Data->Base, query.Data->Length, offset, noWrap);
                if (!m.Found) break;
                total++;
                if (current == 0 && m.Start == selStart && m.End == selEnd) current = total;
                offset = m.End > offset ? m.End : offset + 1;
            }
            *outTotal = total;
            *outCurrent = current;
        }

        bool NavigateMatch(State* editor, SString query, const FindOptions& findOpts, bool forward, bool fromSelectionStart)
        {
            if (!editor || SString_IsEmpty(query)) return false;
            const SelectionRange sel = Selection(editor);
            const u32 selStart = min(sel.Start, sel.End);
            const u32 selEnd = max(sel.Start, sel.End);
            const Match m = forward
                ? FindNext(editor, query.Data->Base, query.Data->Length, fromSelectionStart ? selStart : selEnd, findOpts)
                : FindPrevious(editor, query.Data->Base, query.Data->Length, selStart, findOpts);
            if (!m.Found) return false;
            SelectRange(editor, m.Start, m.End, false, RevealAlignment::Center);
            return true;
        }
    }

    FindBarResult BuildFindBar(const SChar* id, State* editor, FindBarState* bar, const FindBarOptions& options)
    {
        S_FAIL_IF(!editor);
        S_FAIL_IF(!bar);
        if (!bar->Open) return {};

        const ComponentSize size = options._Size.Or(ComponentSize::Small);
        const u16 gap = Sp(Theme::Spacing::XS);
        const ElementOptions defaults = Chrome::Panel(size)
                                            .Column()
                                            .Width(SizeFill())
                                            .Height(SizeFit())
                                            .Padding(Padding(Sp(Theme::Spacing::S)))
                                            .Gap(gap);
        ElementOptions surface = options.WithDefaults(defaults);
        if (!options.Layout.Padding) surface.Layout.Padding = Chrome::SafePadding(Chrome::InnerCorners(surface), *surface.Layout.Padding);
        Element& root = BeginContainer<FindBarResult>(id, surface);

        bool navigated = false;
        bool replaced = false;
        bool closed = false;
        bool requestNext = false;
        bool requestPrev = false;
        bool requestReplaceOne = false;
        bool requestReplaceAll = false;
        bool queryOrOptsChanged = false;

        FindOptions findOpts = {};
        findOpts.CaseSensitive = bar->CaseSensitive;
        findOpts.WholeWord = bar->WholeWord;
        findOpts.WrapAround = true;

        BeginContainer(S("__find_row"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(gap));

        if (options._AllowReplace)
        {
            const Icons::Id chevron = bar->ShowReplace ? Icons::Id::ChevronDown : Icons::Id::ChevronRight;
            if (Button::BuildIcon(S("__toggle_replace"), chevron, Button::Options{}.Ghost().Size(size)).Activated())
            {
                bar->ShowReplace = !bar->ShowReplace;
            }
        }

        const TextInput::Result queryResult = TextInput::Build(S("__find_query"), bar->Query,
            TextInput::Options{}
                .Placeholder(S("Find"))
                .LeadingIcon(Icons::Id::Search)
                .Clearable()
                .Width(SizeFill())
                .Size(size));
        queryResult.Box->Behavior.HandlesCancel = true;
        if (queryResult.Changed || queryResult.Cleared) queryOrOptsChanged = true;
        if (queryResult.Cancelled) closed = true;
        else if (queryResult.Submitted)
        {
            if (queryResult.SubmitModifiers & ::Input::Modifier::Shift) requestPrev = true;
            else requestNext = true;
        }

        const Button::Options caseBtnOpts = bar->CaseSensitive ? Button::Options{}.Primary().Size(size) : Button::Options{}.Ghost().Size(size);
        if (Button::Build(S("__find_case"), SString_Literal(GetArena(), S("Aa")), caseBtnOpts).Activated())
        {
            bar->CaseSensitive = !bar->CaseSensitive;
            findOpts.CaseSensitive = bar->CaseSensitive;
            queryOrOptsChanged = true;
        }

        const Button::Options wordBtnOpts = bar->WholeWord ? Button::Options{}.Primary().Size(size) : Button::Options{}.Ghost().Size(size);
        if (Button::Build(S("__find_word"), SString_Literal(GetArena(), S("W")), wordBtnOpts).Activated())
        {
            bar->WholeWord = !bar->WholeWord;
            findOpts.WholeWord = bar->WholeWord;
            queryOrOptsChanged = true;
        }

        const SString query = TextInput::Text(bar->Query);
        if (queryOrOptsChanged && !SString_IsEmpty(query) && !closed && !requestNext && !requestPrev)
        {
            if (NavigateMatch(editor, query, findOpts, true, true)) navigated = true;
        }

        u32 matchCount = 0;
        u32 currentMatch = 0;
        CountAndLocateMatch(editor, query, findOpts, &matchCount, &currentMatch);

        SString statusText = {};
        if (!SString_IsEmpty(query))
        {
            if (matchCount == 0)
            {
                statusText = SString_Literal(GetArena(), S("No matches"));
            }
            else
            {
                SChar buf[48] = {};
                if (currentMatch > 0) SStr_Format(buf, S("%u of %u"), currentMatch, matchCount);
                else SStr_Format(buf, matchCount == 1 ? S("%u match") : S("%u matches"), matchCount);
                statusText = SString_FromCStr(GetArena(), buf);
            }
        }
        Text(S("__find_count"), statusText,
            TextOptions{}
                .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                .FontSize(Em(Theme::Type::Caption))
                .FlexShrink(0));

        if (Button::BuildIcon(S("__find_prev"), Icons::Id::ChevronUp, Button::Options{}.Ghost().Size(size).Disabled(matchCount == 0)).Activated())
        {
            requestPrev = true;
        }
        if (Button::BuildIcon(S("__find_next"), Icons::Id::ChevronDown, Button::Options{}.Ghost().Size(size).Disabled(matchCount == 0)).Activated())
        {
            requestNext = true;
        }
        if (Button::BuildIcon(S("__find_close"), Icons::Id::Close, Button::Options{}.Ghost().Size(size)).Activated())
        {
            closed = true;
        }

        EndContainer();

        if (options._AllowReplace && bar->ShowReplace)
        {
            BeginContainer(S("__replace_row"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(gap));

            const TextInput::Result replaceResult = TextInput::Build(S("__replace_input"), bar->Replace,
                TextInput::Options{}.Placeholder(S("Replace")).Width(SizeFill()).Size(size));
            replaceResult.Box->Behavior.HandlesCancel = true;
            if (replaceResult.Cancelled) closed = true;
            else if (replaceResult.Submitted) requestReplaceOne = true;

            if (Button::Build(S("__replace_one"), SString_Literal(GetArena(), S("Replace")), Button::Options{}.Secondary().Size(size).Disabled(matchCount == 0)).Activated())
            {
                requestReplaceOne = true;
            }
            if (Button::Build(S("__replace_all"), SString_Literal(GetArena(), S("All")), Button::Options{}.Secondary().Size(size).Disabled(matchCount == 0)).Activated())
            {
                requestReplaceAll = true;
            }

            EndContainer();
        }

        const SString rep = TextInput::Text(bar->Replace);
        const SChar* repData = rep.Data ? rep.Data->Base : S("");
        const u32 repLen = rep.Data ? rep.Data->Length : 0;

        bool postEmittedMutation = false;
        if (closed)
        {
            bar->Open = false;
            RequestFocus(editor, false);
            postEmittedMutation = true;
        }
        else if (requestReplaceAll && !SString_IsEmpty(query))
        {
            if (ReplaceAll(editor, query.Data->Base, query.Data->Length, repData, repLen, findOpts) > 0)
            {
                replaced = true;
                postEmittedMutation = true;
            }
        }
        else if (requestReplaceOne && !SString_IsEmpty(query))
        {
            const SelectionRange sel = Selection(editor);
            const u32 selStart = min(sel.Start, sel.End);
            const u32 selEnd = max(sel.Start, sel.End);
            FindOptions noWrap = findOpts;
            noWrap.WrapAround = false;
            const Match atSel = FindNext(editor, query.Data->Base, query.Data->Length, selStart, noWrap);
            if (atSel.Found && atSel.Start == selStart && atSel.End == selEnd)
            {
                if (ReplaceRange(editor, selStart, selEnd, repData, repLen))
                {
                    replaced = true;
                    const Match next = FindNext(editor, query.Data->Base, query.Data->Length, selStart + repLen, findOpts);
                    if (next.Found)
                    {
                        SelectRange(editor, next.Start, next.End, false, RevealAlignment::Center);
                        navigated = true;
                    }
                    postEmittedMutation = true;
                }
            }
            else if (NavigateMatch(editor, query, findOpts, true, true))
            {
                navigated = true;
                postEmittedMutation = true;
            }
        }
        else if (requestNext)
        {
            if (NavigateMatch(editor, query, findOpts, true, false))
            {
                navigated = true;
                postEmittedMutation = true;
            }
        }
        else if (requestPrev)
        {
            if (NavigateMatch(editor, query, findOpts, false, false))
            {
                navigated = true;
                postEmittedMutation = true;
            }
        }

        if (postEmittedMutation)
        {
            CountAndLocateMatch(editor, query, findOpts, &matchCount, &currentMatch);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        root.DataAs<FindBarResult>() = {
            .MatchCount = matchCount,
            .CurrentMatch = currentMatch,
            .Open = bar->Open,
            .ShowReplace = (u8)(options._AllowReplace && bar->ShowReplace),
            .CaseSensitive = bar->CaseSensitive,
            .WholeWord = bar->WholeWord,
        };

        FindBarResult result = MakeResult<FindBarResult>(EndContainer());
        result.MatchCount = matchCount;
        result.CurrentMatch = currentMatch;
        result.Open = bar->Open;
        result.Navigated = navigated;
        result.Replaced = replaced;
        result.Closed = closed;
        return result;
    }
}
