#include "loopui/pch.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/theme.h"
#include "loopui/core/emoji_internal.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/input/input.h"

#include <float.h>

namespace UI::TextCore
{
    namespace
    {
        struct Boundary { u32 Position = 0; u32 LogicalCluster = 0; };
        struct Bounds { f32 Left = 0.0f; f32 Right = 0.0f; };
        struct RunStorage
        {
            SArena Arena = {};
            u32 References = 0;
        };
        enum WrapUnitFlags : u8
        {
            WrapUnit_None = 0, WrapUnit_BreakingSpace = 1 << 0, WrapUnit_BreakAfter = 1 << 1,
        };
        struct WrapUnit { u32 End = 0; f32 BoundaryX = 0.0f; };
        constexpr size_t WrapUnitFlagBytes(u32 count) { return ((size_t)count + 3u) / 4u; }
        WrapUnitFlags WrapUnitFlagAt(const u8* flags, u32 index)
        {
            return flags ? (WrapUnitFlags)((flags[index >> 2] >> ((index & 3u) * 2u)) & 3u) : WrapUnit_None;
        }
        struct ParagraphShape
        {
            Run* Retained = nullptr;
            WrapUnit* WrapUnits = nullptr;
            u8* WrapFlags = nullptr;
            u32 WrapUnitCount = 0;
            f32 InitialCaret = 0.0f;
            u8 HasMetrics : 1 = false;
        };
        struct UndoRecord
        {
            SChar* Removed;
            SChar* Inserted;
            u64 TimeUs;
            u32 Start;
            u32 RemovedLength;
            u32 InsertedLength;
            u32 InsertedCapacity;
            u32 CursorBefore;
            u32 MarkBefore;
            u32 CursorAfter;
            u32 MarkAfter;
            u8 Coalescable : 1;
        };
        static_assert(sizeof(UndoRecord) == 64);
        // Two arenas that take turns: the next layout is built in one while the current one is read.
        struct ArenaPair
        {
            SArena Halves[2] = {};
            u8 Index = 0;
        };
    }

    struct Run
    {
        Renderer::Text::ShapedText Shaped = {};
        Renderer::Text::ShapeRequest Request = {};
        Boundary* Boundaries = nullptr;
        u32 BoundaryCount = 0;
        Bounds* RangeTree = nullptr;
        RunStorage* Storage = nullptr;
        u32 References = 1;
        u32* VisualClusters = nullptr;
        ShapedRange Prepared = {};
        Run* Ellipsis = nullptr;
        Run* NextHashMatch = nullptr;
        u32 LastUsed = 0;
        size_t Bytes = 0;
        Renderer::InlineMetrics WholeMetrics = {};
        PreparedRange* Whole = nullptr; // in the run's storage, for as long as the run
        u8 HasWholeMetrics : 1 = false;
        u8 HasBreakOpportunity : 1 = false;
        u8 HasTrailingSpace : 1 = false;
    };

    struct Paragraph
    {
        u32 Start = 0;
        u32 Length = 0;
        u64 Hash = 0;
        u32 LineCount = 0;
        u32 LinesOrigin = 0; // the text position Lines' starts count from: 0 for fresh, Start once in a layout
        Line* Lines = nullptr;
        f32 ContentWidth = 0.0f;
        ParagraphShape* Shape = nullptr;
    };

    struct State
    {
        Config Configuration = {};
        SArena* TransientArena = nullptr;
        State* RunSource = nullptr;
        SSparseSet<Run*> Runs = {};
        RunStorage* RetainedStorage = nullptr;
        size_t LastLiveBytes = 0;
        u32 RunGeneration = 0;
        u32 RunFontGeneration = 0;
        u32 RunClock = 0;
        u32 OldestRunClock = 0;
        u32 ClearEpoch = 1;
        u32 LiveRunCount = 0;
        u32 RunsTouchedThisClock = 0;
        u8 HasRunGarbage : 1 = false;
        ArenaPair Metrics = {};
        ParagraphShape* Shapes = nullptr;
        ArenaPair Layouts = {};
        Layout* Current = nullptr;
        Paragraph* Paragraphs = nullptr;
        u32 ParagraphCount = 0;
        u32 TextRevision = 0;
        u32 PaintedFrame = 0;
        f32 WrapWidth = 0.0f;
        const SChar* FontFamily = nullptr; // the current layout's copy
        u16 FontSize = 0;
        u16 StyleFlags = 0;
        u32 MetricsGeneration = 0;
        SArena ContentArena = {};
        SString Buffer = {};
        UndoRecord* Records = nullptr;
        SArena RecordArena = {};
        SArena UndoArenas[2] = {};
        size_t UndoBudgetBytes = DocumentUndoBudget;
        u32 Cursor = 0;
        u32 Mark = 0;
        u32 RecordCount = 0;
        u32 RecordPosition = 0;
        f32 DesiredX = 0.0f;
        u8 UndoArenaIndex = 0;
        u8 DesiredXValid : 1 = false;
        u8 LayoutInvalid : 1 = false;
    };

    namespace
    {
        void ReleaseLayoutStorage(State* state);
        u32 CaretStop(const Layout* layout, u32 index, bool forward, u32 fallback);

        constexpr Bounds c_emptyBounds = { FLT_MAX, -FLT_MAX };
        constexpr u32 c_storagePoolCapacity = 32;
        constexpr size_t c_pooledStorageCommitBytes = 64u * 1024u;
        // A standard storage holds a paragraph of a few thousand characters and is pooled; a longer
        // one gets a reservation sized to it. Shaping takes about 80 bytes for each UTF-16 unit,
        // more for scripts that make several glyphs from one, so the estimate is generous.
        constexpr size_t c_pooledStorageReserve = 1u << 20;
        constexpr size_t c_storageBytesPerUnit = 256;
        constexpr size_t c_storageSlackBytes = 64u * 1024u;
        // A state's retained runs share one storage.
        constexpr size_t c_sharedStorageReserve = 4ULL << 30;
        SArena g_storagePool[c_storagePoolCapacity] = {};
        u32 g_storagePoolCount = 0;

        constexpr u32 c_labelRunMaxAge = 120;
        constexpr u32 c_labelRunPressureMaxAge = 1;
        constexpr size_t c_labelRunGarbageFloor = 1024u * 1024u;
        constexpr size_t c_labelCacheBudgetBytes = 4u * 1024u * 1024u;
        constexpr size_t c_frameTextRetainBytes = 256u * 1024u;
        constexpr size_t c_frameTextTrimBytes = 1024u * 1024u;

        SArena* g_frameTextArena = nullptr;
        SArray<State*> g_frameStates = {};
        SArray<Run*> g_frameRuns = {};

        // The label cache: one state for the process, so it needs no arena of its own.
        State g_labelState;
        State* g_labels = nullptr;
        u32 g_labelCheckedFrame = 0;

#if defined(_DEBUG)
        u64 g_textThread = 0;

        void CheckThread()
        {
            const u64 self = SCurrentThreadId();
            if (!g_textThread) g_textThread = self;
            S_FAIL_IF(g_textThread != self, S("Text was used from a second thread. Run storage and the label cache belong to the process and "
                                             "take no lock, so the thread that first used text keeps it until process shutdown: lay out, "
                                             "shape and draw text on the UI thread."));
        }

        void ForgetThread() { g_textThread = 0; }
#else
        inline void CheckThread() {}
        inline void ForgetThread() {}
#endif

        size_t StorageBytesFor(const Renderer::Text::ShapeRequest& request)
        {
            const size_t units = (size_t)request.Length + request.SpanCount + (request.FontFamily ? SStr_Length(request.FontFamily) : 0);
            return c_storageSlackBytes + units * c_storageBytesPerUnit;
        }

        RunStorage* MakeStorage(size_t reserve)
        {
            CheckThread();
            const bool standard = reserve <= c_pooledStorageReserve;
            SArena arena = standard && g_storagePoolCount ? g_storagePool[--g_storagePoolCount]
                                                          : SArena_MakeWithReserve(standard ? c_pooledStorageReserve : reserve, "text run");
            RunStorage* storage = SArena_PushAndZeroStruct(&arena, RunStorage);
            storage->Arena = arena;
            return storage;
        }

        void ReleaseStorage(RunStorage* storage)
        {
            if (!storage) return;
            CheckThread();
            if (--storage->References) return;
            SArena arena = storage->Arena;
            if (g_storagePoolCount < c_storagePoolCapacity && arena.Reserved == c_pooledStorageReserve)
            {
                SArena_Reset(&arena);
                SArena_Trim(&arena, c_pooledStorageCommitBytes);
                g_storagePool[g_storagePoolCount++] = arena;
                return;
            }
            SArena_Release(&arena);
        }

        void ReleaseStoragePool()
        {
            while (g_storagePoolCount) SArena_Release(&g_storagePool[--g_storagePoolCount]);
        }

        Bounds Unite(Bounds a, Bounds b)
        {
            return { min(a.Left, b.Left), max(a.Right, b.Right) };
        }

        u32 BoundaryIndex(const Run& run, u32 position)
        {
            position = min(position, run.Request.Length);
            u32 low = 0;
            u32 high = run.BoundaryCount;
            while (low < high)
            {
                const u32 mid = low + (high - low) / 2;
                if (run.Boundaries[mid].Position < position) low = mid + 1;
                else high = mid;
            }
            return low < run.BoundaryCount ? low : run.BoundaryCount - 1;
        }

        struct Range
        {
            u32 First;
            u32 Last;
        };

        Range Normalize(const Run& run, u32 start, u32 length)
        {
            start = min(start, run.Request.Length);
            const u32 end = start + min(length, run.Request.Length - start);
            u32 first = BoundaryIndex(run, start);
            if (run.Boundaries[first].Position > start) first--;
            return { first, end == start ? first : BoundaryIndex(run, end) };
        }

        Bounds RangeBounds(const Run& run, Range range)
        {
            const u32 start = run.Boundaries[range.First].Position;
            const u32 end = run.Boundaries[range.Last].Position;
            if (start == end) return {};
            if (start == 0 && end == run.Request.Length) return { 0.0f, run.Shaped.Width };

            u32 first = run.Boundaries[range.First].LogicalCluster + run.Shaped.ClusterCount;
            u32 last = run.Boundaries[range.Last].LogicalCluster + run.Shaped.ClusterCount;
            Bounds bounds = c_emptyBounds;
            for (; first < last; first /= 2, last /= 2)
            {
                if (first & 1) bounds = Unite(bounds, run.RangeTree[first++]);
                if (last & 1) bounds = Unite(bounds, run.RangeTree[--last]);
            }
            if (bounds.Left == FLT_MAX)
            {
                const f32 left = run.Shaped.CaretOffsets ? run.Shaped.CaretOffsets[start] : 0.0f;
                const f32 right = run.Shaped.CaretOffsets ? run.Shaped.CaretOffsets[end] : left;
                return { min(left, right), max(left, right) };
            }
            bounds.Right = max(bounds.Left, bounds.Right);
            return bounds;
        }

        SChar* CopyText(SArena* arena, const SChar* text, size_t length)
        {
            SChar* copy = (SChar*)SArena_Alloc(arena, (length + 1) * sizeof(SChar), alignof(SChar));
            if (length) memcpy(copy, text, length * sizeof(SChar));
            copy[length] = 0;
            return copy;
        }

        void BuildIndex(Run* run)
        {
            if (run->BoundaryCount) return;
            const size_t before = run->Storage->Arena.Used;
            auto& shaped = run->Shaped;
            if (shaped.ClusterCount && !shaped.LogicalClusters)
            {
                shaped.LogicalClusters = (u32*)SArena_Alloc(&run->Storage->Arena, (size_t)shaped.ClusterCount * sizeof(u32), alignof(u32));
                for (u32 i = 0; i < shaped.ClusterCount; i++) shaped.LogicalClusters[i] = i;
                SArray_Sort(shaped.LogicalClusters, shaped.ClusterCount,
                    [&shaped](u32 a, u32 b)
                    {
                        const auto& left = shaped.Clusters[a];
                        const auto& right = shaped.Clusters[b];
                        if (left.TextStart != right.TextStart) return left.TextStart < right.TextStart;
                        return left.TextLength < right.TextLength;
                    });
            }

            run->Boundaries = (Boundary*)SArena_Alloc(&run->Storage->Arena,
                ((size_t)run->Request.Length + 1) * sizeof(Boundary), alignof(Boundary));
            run->Boundaries[run->BoundaryCount++] = {};
            u32 logicalIndex = 0;
            u32 coveredEnd = 0;
            for (u32 position = 0; position < run->Request.Length;)
            {
                u32 codepoint = 0;
                u32 units = 0;
                Emoji::DecodeUtf16(run->Request.Text, run->Request.Length, position, &codepoint, &units);
                const u32 emojiUnits = Emoji::MatchEmojiCluster(run->Request.Text, run->Request.Length, position);
                position += emojiUnits ? emojiUnits : max(units, 1u);
                while (logicalIndex < shaped.ClusterCount)
                {
                    const auto& cluster = shaped.Clusters[shaped.LogicalClusters[logicalIndex]];
                    if (cluster.TextStart >= position) break;
                    const u32 start = min(cluster.TextStart, run->Request.Length);
                    coveredEnd = max(coveredEnd, start + min((u32)cluster.TextLength, run->Request.Length - start));
                    logicalIndex++;
                }
                if (position >= coveredEnd) run->Boundaries[run->BoundaryCount++] = { position, logicalIndex };
            }

            const u32 count = shaped.ClusterCount;
            if (count)
            {
                run->RangeTree = (Bounds*)SArena_Alloc(&run->Storage->Arena, (size_t)count * 2 * sizeof(Bounds), alignof(Bounds));
                for (u32 i = 0; i < count; i++)
                {
                    const auto& cluster = shaped.Clusters[shaped.LogicalClusters[i]];
                    run->RangeTree[count + i] = { cluster.X, cluster.X + cluster.Advance };
                }
                for (u32 i = count; --i > 0;)
                    run->RangeTree[i] = Unite(run->RangeTree[i * 2], run->RangeTree[i * 2 + 1]);
            }
            run->Bytes += run->Storage->Arena.Used - before;
        }

        void EnsureIndex(const Run& run)
        {
            if (!run.BoundaryCount) BuildIndex(const_cast<Run*>(&run));
        }

        Run* MakeRun(const Renderer::Text::ShapeRequest& request, RunStorage* storage = nullptr)
        {
            if ((!request.Text && request.Length) || (!request.Spans && request.SpanCount))
            {
                Log::Error("TextCore: invalid shape request");
                return nullptr;
            }
            if (!storage) storage = MakeStorage(StorageBytesFor(request));
            storage->References++;
            SArena* arena = &storage->Arena;
            const SArenaMark start = SArena_Mark(arena);
            Run* owner = SArena_PushAndZeroStruct(arena, Run);
            Run& run = *owner;
            run.References = 1;
            run.Storage = storage;
            run.Request = request;
            run.Request.Text = CopyText(arena, request.Text, request.Length);
            run.Request.FontFamily = request.FontFamily ? CopyText(arena, request.FontFamily, SStr_Length(request.FontFamily)) : nullptr;
            if (request.SpanCount)
            {
                auto* spans = (Renderer::Text::StyleSpan*)SArena_Alloc(arena,
                    (size_t)request.SpanCount * sizeof(Renderer::Text::StyleSpan), alignof(Renderer::Text::StyleSpan));
                for (u32 i = 0; i < request.SpanCount; i++)
                {
                    spans[i] = request.Spans[i];
                    spans[i].Start = min(spans[i].Start, request.Length);
                    spans[i].Length = min(spans[i].Length, request.Length - spans[i].Start);
                }
                run.Request.Spans = spans;
            }
            else run.Request.Spans = nullptr;
            if (!Renderer::Text::ShapeOwned(run.Request, arena, &run.Shaped))
            {
                Log::Error("TextCore: shaping failed (%u UTF16 units)", request.Length);
                Renderer::Text::Release(&run.Shaped);
                SArena_PopTo(start);
                ReleaseStorage(storage);
                return nullptr;
            }
            run.Bytes = arena->Used - start.Used;
            return owner;
        }

        void AddRef(Run* run) { if (run) run->References++; }

        void ReleaseRun(Run* run)
        {
            if (!run || --run->References) return;
            ReleaseRun(run->Ellipsis);
            Renderer::Text::Release(&run->Shaped);
            ReleaseStorage(run->Storage);
        }

        u32 BoundaryBefore(const Run& run, u32 position)
        {
            EnsureIndex(run);
            if (!run.BoundaryCount) return 0;
            const u32 index = BoundaryIndex(run, position);
            return run.Boundaries[index].Position > position ? run.Boundaries[index - 1].Position : run.Boundaries[index].Position;
        }

        u32 NextBoundary(const Run& run, u32 position)
        {
            EnsureIndex(run);
            if (!run.BoundaryCount) return 0;
            u32 index = BoundaryIndex(run, position);
            if (run.Boundaries[index].Position <= position && index + 1 < run.BoundaryCount) index++;
            return run.Boundaries[index].Position;
        }

        u32 Fit(const Run& run, u32 start, u32 length, f32 width)
        {
            EnsureIndex(run);
            if (!run.BoundaryCount) return 0;
            const Range range = Normalize(run, start, length);
            if (!(width > 0.0f)) return run.Boundaries[range.First].Position;
            u32 low = range.First;
            u32 high = range.Last;
            while (low < high)
            {
                const u32 mid = low + (high - low + 1) / 2;
                const Bounds bounds = RangeBounds(run, { range.First, mid });
                if (bounds.Right - bounds.Left <= width) low = mid;
                else high = mid - 1;
            }
            return run.Boundaries[low].Position;
        }

        u32 HitTest(const Run& run, u32 start, u32 length, f32 x)
        {
            EnsureIndex(run);
            if (!run.BoundaryCount) return 0;
            const Range range = Normalize(run, start, length);
            start = run.Boundaries[range.First].Position;
            const u32 end = run.Boundaries[range.Last].Position;
            const u32 hit = Renderer::Text::HitTestRange(run.Shaped, start, end - start, x);
            const u32 before = BoundaryBefore(run, hit);
            if (before == hit) return hit;

            const u32 first = BoundaryIndex(run, before);
            const Bounds group = RangeBounds(run, { first, first + 1 });
            const Bounds whole = RangeBounds(run, range);
            const u32 logical = run.Boundaries[first].LogicalCluster;
            const bool rtl = logical < run.Shaped.ClusterCount
                && (run.Shaped.Clusters[run.Shaped.LogicalClusters[logical]].BidiLevel & 1);
            const bool right = whole.Left + max(x, 0.0f) >= (group.Left + group.Right) * 0.5f;
            return run.Boundaries[first + (right != rtl ? 1 : 0)].Position;
        }

        ShapedRange PrepareGeometry(Run* run, u32 start, u32 length)
        {
            if (!run) return {};
            if (start == 0 && length >= run->Request.Length)
            {
                return { run, 0, run->Request.Length, 0.0f, max(0.0f, run->Shaped.Width), nullptr, 0 };
            }
            EnsureIndex(*run);
            if (!run->BoundaryCount) return {};
            const Range range = Normalize(*run, start, length);
            start = run->Boundaries[range.First].Position;
            length = run->Boundaries[range.Last].Position - start;
            if (run->Prepared.Text && run->Prepared.Start == start && run->Prepared.Length == length) return run->Prepared;

            const Bounds bounds = RangeBounds(*run, range);
            ShapedRange prepared = { run, start, length, bounds.Left, max(0.0f, bounds.Right - bounds.Left) };
            const u32 first = run->Boundaries[range.First].LogicalCluster;
            const u32 last = run->Boundaries[range.Last].LogicalCluster;
            if (first < last)
            {
                if (!run->VisualClusters)
                {
                    const size_t bytes = (size_t)run->Shaped.ClusterCount * sizeof(u32);
                    run->VisualClusters = (u32*)SArena_Alloc(&run->Storage->Arena, bytes, alignof(u32));
                    run->Bytes += bytes;
                }
                prepared.VisualClusters = run->VisualClusters;
                prepared.VisualClusterCount = last - first;
                memcpy(run->VisualClusters, run->Shaped.LogicalClusters + first, (size_t)(last - first) * sizeof(u32));
                SArray_Sort(run->VisualClusters, prepared.VisualClusterCount, [](u32 a, u32 b) { return a < b; });
            }
            run->Prepared = prepared;
            return prepared;
        }

        void DrawNative(const ShapedRange& range, Rect32 rect, Color color,
            Renderer::TextAlign align, Renderer::TextOverflow overflow)
        {
            Run* run = range.Text;
            Renderer::Text::DrawRange(&run->Shaped, run->Request.Text, range.Start, range.Length, rect, color, align, overflow,
                range.VisualClusters, range.VisualClusterCount);
        }

        bool EnsureOverflowMarker(Run* run, Renderer::TextOverflow overflow)
        {
            if (overflow != Renderer::TextOverflow::Ellipsis || run->Ellipsis) return true;
            auto request = run->Request;
            request.Text = S("\u2026");
            request.Length = 1;
            request.Spans = nullptr;
            request.SpanCount = 0;
            run->Ellipsis = MakeRun(request, run->Storage);
            if (!run->Ellipsis) return false;
            PrepareGeometry(run->Ellipsis, 0, request.Length);
            return true;
        }

        // A range with its own copy of the cluster order, which the run's next preparation overwrites.
        PreparedRange* CopyRange(Run* run, u32 start, u32 length, SArena* arena)
        {
            const ShapedRange view = PrepareGeometry(run, start, length);
            const size_t indexBytes = (size_t)view.VisualClusterCount * sizeof(u32);
            PreparedRange* prepared = (PreparedRange*)SArena_Alloc(arena, sizeof(PreparedRange) + indexBytes, alignof(PreparedRange));
            prepared->View = view;
            if (indexBytes)
            {
                u32* indices = (u32*)(prepared + 1);
                memcpy(indices, view.VisualClusters, indexBytes);
                prepared->View.VisualClusters = indices;
            }
            return prepared;
        }

        bool SameString(const SChar* a, const SChar* b)
        {
            return a == b || (a && b && SStr_Compare(a, b) == 0);
        }

        u64 RequestHash(const Renderer::Text::ShapeRequest& request)
        {
            u64 hash = 14695981039346656037ull;
            const auto add = [&hash](u32 value) { hash = (hash ^ value) * 1099511628211ull; };
            for (u32 i = 0; i < request.Length; i++) add((u16)request.Text[i]);
            add(request.Length);
            if (request.FontFamily)
                for (const SChar* c = request.FontFamily; *c; c++) add((u16)*c);
            add(request.FontFamily != nullptr);
            add(request.FontSize);
            add(request.StyleFlags);
            add(request.SpanCount);
            for (u32 i = 0; i < request.SpanCount; i++)
            {
                const auto& span = request.Spans[i];
                const u32 start = min(span.Start, request.Length);
                add(start);
                add(min(span.Length, request.Length - start));
                add(span.StyleFlags);
            }
            return hash;
        }

        bool SameRequest(const Renderer::Text::ShapeRequest& a, const Renderer::Text::ShapeRequest& b)
        {
            if (a.Length != b.Length || a.FontSize != b.FontSize || a.StyleFlags != b.StyleFlags
                || a.SpanCount != b.SpanCount || !SameString(a.FontFamily, b.FontFamily)
                || (a.Length && memcmp(a.Text, b.Text, (size_t)a.Length * sizeof(SChar)))) return false;
            for (u32 i = 0; i < a.SpanCount; i++)
            {
                const auto& x = a.Spans[i];
                const auto& y = b.Spans[i];
                const u32 start = min(y.Start, b.Length);
                if (x.Start != start || x.Length != min(y.Length, b.Length - start) || x.StyleFlags != y.StyleFlags) return false;
            }
            return true;
        }

        size_t ContentStorageBytes(u32 length)
        {
            return sizeof(SStringData) + ((size_t)length + 1) * sizeof(SChar);
        }

        void ClearHistory(State* state)
        {
            state->RecordCount = state->RecordPosition = 0;
            for (SArena& arena : state->UndoArenas)
                if (arena.Base) SArena_ResetAndDecommit(&arena);
        }

        void EnsureContent(State* state)
        {
            if (state->Buffer.Data) return;
            if (state->Configuration.Editable)
                state->Buffer = SStringInternal::MakeGrowableInOwnedArena(&state->ContentArena,
                    state->Configuration.InitialCapacity, state->Configuration.BufferReserve);
            else if (state->TransientArena)
                state->Buffer = SString_MakeEmpty(state->TransientArena, 1);
            else
            {
                state->ContentArena = SArena_MakeWithReserve(ContentStorageBytes(0), "text content");
                state->Buffer = SString_MakeEmpty(&state->ContentArena, 1);
            }
        }

        void TouchRun(State* state, Run* run)
        {
            if (!state || !run) return;
            if (run->LastUsed != state->RunClock)
            {
                run->LastUsed = state->RunClock;
                state->RunsTouchedThisClock++;
            }
        }

        void TrimLabelRuns(State* state)
        {
            if (!state) return;
            const auto advanceClock = [state]
            {
                state->RunsTouchedThisClock = 0;
                state->RunClock++;
            };

            if (state->RunsTouchedThisClock == state->LiveRunCount && !state->HasRunGarbage)
            {
                state->OldestRunClock = state->RunClock;
                return advanceClock();
            }

            RunStorage* storage = state->RetainedStorage;
            const size_t used = storage ? storage->Arena.Used : 0;
            // Under budget, keep unused runs warm across brief unmounts; under churn past the budget,
            // fall back to 1-frame retention (never 0, so TryReuseLabelRun never sees an evicted run).
            const bool overBudget = used > c_labelCacheBudgetBytes && used > state->LastLiveBytes + c_labelRunGarbageFloor;
            const u32 maxAge = overBudget ? c_labelRunPressureMaxAge : c_labelRunMaxAge;
            if (!overBudget && !state->HasRunGarbage && state->RunClock - state->OldestRunClock <= maxAge)
            {
                return advanceClock();
            }

            bool emptiedChain = false;
            size_t liveBytes = 0;
            u32 liveCount = 0;
            u32 oldestClock = state->RunClock;
            for (u32 i = 0; i < state->Runs.HighWater; i++)
            {
                if (!state->Runs.Alive[i]) continue;
                Run** link = &state->Runs.Values[i];
                while (Run* run = *link)
                {
                    if (state->RunClock - run->LastUsed <= maxAge)
                    {
                        liveBytes += run->Bytes + (run->Ellipsis ? run->Ellipsis->Bytes : 0);
                        liveCount++;
                        oldestClock = min(oldestClock, run->LastUsed);
                        link = &run->NextHashMatch;
                        continue;
                    }
                    *link = run->NextHashMatch;
                    run->NextHashMatch = nullptr;
                    ReleaseRun(run);
                }
                emptiedChain |= state->Runs.Values[i] == nullptr;
            }
            state->LiveRunCount = liveCount;
            state->OldestRunClock = liveCount ? oldestClock : state->RunClock;
            if (emptiedChain) SSparseSet_Prune(&state->Runs, [](u64, Run* head) { return head == nullptr; });

            if (storage)
            {
                const SSparseSet<Run*>& runs = state->Runs;
                liveBytes += sizeof(RunStorage)
                    + (size_t)runs.DenseCapacity * (sizeof(Run*) + sizeof(u64) + sizeof(u8) + sizeof(u32))
                    + (size_t)runs.SparseCapacity * sizeof(SSparseSetInternal::Slot);
                state->LastLiveBytes = liveBytes;
                const size_t garbage = used > liveBytes ? used - liveBytes : 0;
                state->HasRunGarbage = garbage > c_labelRunGarbageFloor;
                if (garbage > c_labelRunGarbageFloor && garbage > liveBytes) ClearRuns(state);
            }
            advanceClock();
        }

        void EnsureFrameArrays()
        {
            CheckThread();
            if (g_frameRuns.Arena) return;
            if (!g_frameTextArena)
            {
                g_frameTextArena = SArena_Create({ .Name = "frame text", .Trim = SArenaTrim::Adaptive, .RetainFloor = c_frameTextRetainBytes,
                    .TrimMinimum = c_frameTextTrimBytes });
            }
            g_frameStates = SArray_Make<State*>(g_frameTextArena);
            g_frameRuns = SArray_Make<Run*>(g_frameTextArena);
        }

        State* Labels()
        {
            CheckThread();
            if (!g_labels)
            {
                memset(&g_labelState, 0, sizeof(g_labelState));
                g_labelState.ClearEpoch = 1;
                g_labelState.UndoBudgetBytes = 1;
                g_labels = &g_labelState;
            }
            const u32 frame = GetCurrentFrame();
            if (g_labelCheckedFrame != frame)
            {
                g_labelCheckedFrame = frame;
                const u32 metricsGen = Renderer::GetFontMetricsGeneration();
                const u32 fontGen = Renderer::GetDefaultFontGeneration();
                if (g_labels->RetainedStorage && (g_labels->RunGeneration != metricsGen || g_labels->RunFontGeneration != fontGen))
                {
                    ClearRuns(g_labels);
                }
            }
            return g_labels;
        }
    }

    f32 Measure(const Run& run, u32 start, u32 length)
    {
        if (start == 0 && length >= run.Request.Length) return max(0.0f, run.Shaped.Width);
        EnsureIndex(run);
        if (!run.BoundaryCount) return 0.0f;
        const Bounds bounds = RangeBounds(run, Normalize(run, start, length));
        return max(0.0f, bounds.Right - bounds.Left);
    }

    const SChar* RunText(const Run& run) { return run.Request.Text; }

    u32 RunLength(const Run& run) { return run.Request.Length; }

    void Draw(const ShapedRange& range, Rect32 rect, Color color,
        Renderer::TextAlign align, Renderer::TextOverflow overflow)
    {
        if (!range.Text || !range.Length || !color.A) return;
        Run* run = range.Text;
        const f32 available = (f32)max(0, rect.Right - rect.Left);
        if (overflow != Renderer::TextOverflow::Ellipsis || range.Width <= available)
        {
            DrawNative(range, rect, color, align,
                overflow == Renderer::TextOverflow::Ellipsis ? Renderer::TextOverflow::Hidden : overflow);
            return;
        }
        if (!run->Ellipsis)
        {
            Log::Error("TextCore: ellipsis must be prepared before drawing");
            return;
        }

        Run* marker = run->Ellipsis;
        const ShapedRange markerRange = PrepareGeometry(marker, 0, marker->Request.Length);
        const i32 markerWidth = (i32)ceilf(markerRange.Width);
        const u32 end = Fit(*run, range.Start, range.Length, max(0.0f, available - (f32)markerWidth));
        const ShapedRange prefix = PrepareGeometry(run, range.Start, end - range.Start);
        const i32 prefixWidth = (i32)ceilf(prefix.Width);
        const i32 slack = max(0, (i32)available - prefixWidth - markerWidth);
        i32 left = rect.Left;
        switch (align)
        {
        case Renderer::TextAlign::TopCenter:
        case Renderer::TextAlign::Center:
        case Renderer::TextAlign::BottomCenter: left += slack / 2; break;
        case Renderer::TextAlign::TopRight:
        case Renderer::TextAlign::MiddleRight:
        case Renderer::TextAlign::BottomRight: left += slack; break;
        default: break;
        }
        switch (align)
        {
        case Renderer::TextAlign::TopCenter:
        case Renderer::TextAlign::TopRight: align = Renderer::TextAlign::TopLeft; break;
        case Renderer::TextAlign::BottomCenter:
        case Renderer::TextAlign::BottomRight: align = Renderer::TextAlign::BottomLeft; break;
        case Renderer::TextAlign::Center:
        case Renderer::TextAlign::MiddleRight: align = Renderer::TextAlign::MiddleLeft; break;
        default: break;
        }
        const u32 logical = run->Boundaries[BoundaryIndex(*run, range.Start)].LogicalCluster;
        const bool rtl = logical < run->Shaped.ClusterCount
            && (run->Shaped.Clusters[run->Shaped.LogicalClusters[logical]].BidiLevel & 1);
        Rect32 prefixRect = rect;
        Rect32 markerRect = rect;
        prefixRect.Left = left + (rtl ? markerWidth : 0);
        prefixRect.Right = min(rect.Right, prefixRect.Left + prefixWidth);
        markerRect.Left = rtl ? left : prefixRect.Right;
        markerRect.Right = min(rect.Right, markerRect.Left + markerWidth);
        if (prefix.Length)
            DrawNative(prefix, prefixRect, color, align, Renderer::TextOverflow::Hidden);
        DrawNative(markerRange, markerRect, color, align, Renderer::TextOverflow::Hidden);
    }

    PreparedRange* PrepareRange(Run* run, u32 start, u32 length, SArena* arena, Renderer::TextOverflow overflow)
    {
        if (!run || !arena || !EnsureOverflowMarker(run, overflow)) return nullptr;
        AddRef(run);
        return CopyRange(run, start, length, arena);
    }

    void ReleasePreparedRange(PreparedRange* range)
    {
        if (!range) return;
        ReleaseRun(range->View.Text);
    }

    void Draw(const PreparedRange* range, Rect32 rect, Color color,
        Renderer::TextAlign align, Renderer::TextOverflow overflow)
    {
        if (range) Draw(range->View, rect, color, align, overflow);
    }

    Run* AcquireLabelRun(const Renderer::Text::ShapeRequest& request, u32* outEpoch, LabelMetrics* outMetrics)
    {
        State* labels = Labels();
        Run* run = Retain(labels, request);
        if (!run) return nullptr;
        if (!run->HasWholeMetrics)
        {
            run->WholeMetrics = Renderer::MeasureInlineFaceMetrics(request.FontFamily, request.FontSize, request.StyleFlags);
            run->WholeMetrics.Natural.Width = run->WholeMetrics.LineBox.Width =
                (u16)min(ceilf(Measure(*run, 0, run->Request.Length)), (f32)UINT16_MAX);
            bool hasBreak = false;
            for (u32 i = 0; i < run->Request.Length; ++i)
            {
                const SChar ch = run->Request.Text[i];
                if (ch == u' ' || ch == u'\t' || ch == u'-' || ch == u'/' || ch >= 0x2000)
                {
                    hasBreak = true;
                    break;
                }
            }
            run->HasBreakOpportunity = hasBreak;
            const SChar last = run->Request.Length ? run->Request.Text[run->Request.Length - 1] : 0;
            run->HasTrailingSpace = last == u' ' || last == u'\t';
            run->HasWholeMetrics = true;
        }
        if (outEpoch) *outEpoch = labels->ClearEpoch;
        if (outMetrics)
        {
            outMetrics->Face = run->WholeMetrics;
            outMetrics->HasBreakOpportunity = run->HasBreakOpportunity;
            outMetrics->HasTrailingSpace = run->HasTrailingSpace;
        }
        AddRef(run);
        EnsureFrameArrays();
        SArray_Push(&g_frameRuns, run);
        return run;
    }

    bool TryReuseLabelRun(Run* run, u32 epoch, const Renderer::Text::ShapeRequest& request, LabelMetrics* outMetrics)
    {
        if (!run) return false;
        State* labels = Labels();
        if (epoch != labels->ClearEpoch || !run->HasWholeMetrics || run->Request.Length != request.Length
            || (request.Length && memcmp(run->Request.Text, request.Text, (size_t)request.Length * sizeof(SChar)) != 0))
        {
            return false;
        }
        TouchRun(labels, run);
        if (outMetrics)
        {
            outMetrics->Face = run->WholeMetrics;
            outMetrics->HasBreakOpportunity = run->HasBreakOpportunity;
            outMetrics->HasTrailingSpace = run->HasTrailingSpace;
        }
        return true;
    }

    PreparedRange* PrepareLabelWhole(Run* run, Renderer::TextOverflow overflow)
    {
        if (!run || !EnsureOverflowMarker(run, overflow)) return nullptr;
        if (!run->Whole)
        {
            run->Whole = CopyRange(run, 0, run->Request.Length, &run->Storage->Arena);
            run->Bytes += sizeof(PreparedRange) + (size_t)run->Whole->View.VisualClusterCount * sizeof(u32);
        }
        return run->Whole;
    }

    State* MakeFrameLabelState()
    {
        EnsureFrameArrays();
        State* state = MakeState(g_frameTextArena);
        if (state)
        {
            state->TransientArena = g_frameTextArena;
            state->RunSource = Labels();
            SArray_Push(&g_frameStates, state);
        }
        return state;
    }

    void EndLabelFrame()
    {
        if (!g_frameTextArena && !g_labels && g_frameRuns.Count == 0 && g_frameStates.Count == 0) return;
        CheckThread();
        for (u32 i = 0; i < g_frameRuns.Count; i++) ReleaseRun(g_frameRuns.Data[i]);
        for (u32 i = 0; i < g_frameStates.Count; i++) ReleaseState(g_frameStates.Data[i]);
        g_frameRuns = {};
        g_frameStates = {};
        TrimLabelRuns(g_labels);
        SArena_Reset(g_frameTextArena);
    }

    void ShutdownLabels()
    {
        // The process is shutting down after its UI threads: this thread takes text over, then lets go.
        ForgetThread();
        EndLabelFrame();
        ReleaseState(g_labels);
        g_labels = nullptr;
        g_labelCheckedFrame = 0;
        SArena_Release(g_frameTextArena);
        g_frameTextArena = nullptr;
        ReleaseStoragePool();
        ForgetThread();
    }

    State* MakeState(SArena* arena, const Config& config)
    {
        if (!arena)
        {
            Log::Error("TextCore: state requires an arena");
            return nullptr;
        }
        State* state = SArena_PushAndZeroStruct(arena, State);
        SetConfig(state, config);
        return state;
    }

    void SetConfig(State* state, const Config& config)
    {
        if (!state) return;
        const u32 initialCapacity = config.InitialCapacity ? config.InitialCapacity : 64;
        if (config.Editable && sizeof(SStringData) + (size_t)initialCapacity * sizeof(SChar) > config.BufferReserve)
        {
            Log::Error("TextCore: initial editing capacity exceeds its reservation");
            return;
        }
        S_FAIL_IF(state->Buffer.Data && (bool)config.Editable != SString_IsGrowable(state->Buffer));
        state->Configuration = config;
        if (!state->UndoArenas[0].Base && !state->UndoArenas[1].Base)
            state->UndoBudgetBytes = config.UndoBudgetBytes ? config.UndoBudgetBytes : 1;
    }

    Config GetConfig(const State* state) { return state ? state->Configuration : Config{}; }

    SString GetText(State* state)
    {
        if (!state) return {};
        EnsureContent(state);
        return state->Buffer;
    }

    SString PeekText(const State* state) { return state ? state->Buffer : SString{}; }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (!state) return;
        if ((!text && length) || length == UINT32_MAX)
        {
            Log::Error("TextCore: invalid content range");
            return;
        }
        u32 aliasOffset = UINT32_MAX;
        if (state->Buffer.Data && text)
        {
            const uintptr_t p = (uintptr_t)text;
            const uintptr_t first = (uintptr_t)state->Buffer.Data->Base;
            if (p >= first && p <= first + (size_t)state->Buffer.Data->Length * sizeof(SChar))
            {
                const size_t offset = (p - first) / sizeof(SChar);
                if (length > state->Buffer.Data->Length - offset)
                {
                    Log::Error("TextCore: aliased content exceeds the current buffer");
                    return;
                }
                aliasOffset = (u32)offset;
            }
        }
        const u32 sourceLength = length;
        if (state->Configuration.MaxLength) length = min(length, state->Configuration.MaxLength);
        if (length && length < sourceLength && SChar_IsHighSurrogate(text[length - 1])
            && SChar_IsLowSurrogate(text[length])) --length;
        if (aliasOffset != UINT32_MAX)
        {
            SString_RemoveRange(state->Buffer, aliasOffset + length, state->Buffer.Data->Length);
            SString_RemoveRange(state->Buffer, 0, aliasOffset);
        }
        else if (!state->Configuration.Editable)
        {
            SArena* arena = state->TransientArena;
            if (!arena)
            {
                const size_t bytes = ContentStorageBytes(length);
                if (state->ContentArena.Reserved < bytes)
                {
                    if (state->ContentArena.Base) SArena_Release(&state->ContentArena);
                    state->ContentArena = SArena_MakeWithReserve(bytes, "text content");
                }
                arena = &state->ContentArena;
                SArena_Reset(arena);
            }
            state->Buffer = SString_Make(arena, length + 1, text, length);
        }
        else
        {
            EnsureContent(state);
            if (!SString_Reserve(state->Buffer, length + 1))
            {
                Log::Error("TextCore: content exceeds the editing buffer reservation");
                return;
            }
            SString_Clear(state->Buffer);
            if (length) SString_InsertRange(state->Buffer, 0, text, length);
        }
        state->Cursor = state->Mark = length;
        state->DesiredXValid = false;
        state->LayoutInvalid = true;
        ClearHistory(state);
    }

    void Clear(State* state) { SetText(state, nullptr, 0); }

    Run* Retain(State* state, const Renderer::Text::ShapeRequest& request)
    {
        if (!state || (!request.Text && request.Length) || (!request.Spans && request.SpanCount))
        {
            Log::Error("TextCore: invalid retained text request");
            return nullptr;
        }
        const u32 generation = Renderer::GetFontMetricsGeneration();
        const u32 fontGeneration = Renderer::GetDefaultFontGeneration();
        if (state->RunGeneration != generation || state->RunFontGeneration != fontGeneration) ClearRuns(state);
        state->RunGeneration = generation;
        state->RunFontGeneration = fontGeneration;
        if (!state->RetainedStorage)
        {
            state->RetainedStorage = MakeStorage(c_sharedStorageReserve);
            state->RetainedStorage->References = 1;
            state->Runs = SSparseSet_MakeInArena<Run*>(&state->RetainedStorage->Arena, 16);
        }
        const u64 hash = RequestHash(request);
        Run** head = SSparseSet_Find(&state->Runs, hash);
        for (Run* candidate = head ? *head : nullptr; candidate; candidate = candidate->NextHashMatch)
        {
            if (!SameRequest(candidate->Request, request)) continue;
            if (candidate->LastUsed != state->RunClock)
            {
                candidate->LastUsed = state->RunClock;
                state->RunsTouchedThisClock++;
            }
            return candidate;
        }
        Run* run = MakeRun(request, state->RetainedStorage);
        if (!run) return nullptr;
        head = SSparseSet_GetOrCreate(&state->Runs, hash);
        if (!head)
        {
            ReleaseRun(run);
            Log::Error("TextCore: could not index retained text");
            return nullptr;
        }
        if (state->LiveRunCount == 0) state->OldestRunClock = state->RunClock;
        run->LastUsed = state->RunClock;
        run->NextHashMatch = *head;
        *head = run;
        state->LiveRunCount++;
        state->RunsTouchedThisClock++;
        return run;
    }

    void ClearRuns(State* state)
    {
        if (!state) return;
        for (u32 i = 0; i < state->Runs.HighWater; i++)
        {
            if (!state->Runs.Alive[i]) continue;
            for (Run* run = state->Runs.Values[i]; run;)
            {
                Run* next = run->NextHashMatch;
                run->NextHashMatch = nullptr;
                ReleaseRun(run);
                run = next;
            }
        }
        state->Runs = {};
        state->ClearEpoch++;
        state->OldestRunClock = state->RunClock;
        state->LastLiveBytes = 0;
        state->LiveRunCount = 0;
        state->RunsTouchedThisClock = 0;
        state->HasRunGarbage = false;
        ReleaseStorage(state->RetainedStorage);
        state->RetainedStorage = nullptr;
    }

    const Layout* GetLayout(const State* state)
    {
        if (!state || state->LayoutInvalid || !state->Current
            || state->MetricsGeneration != Renderer::GetFontMetricsGeneration()) return nullptr;
        if (SString_Revision(state->Buffer) != state->TextRevision) return nullptr;
        return state->Current;
    }

    void NotePainted(State* state)
    {
        if (state) state->PaintedFrame = UI::GetCurrentFrame();
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        S_FAIL_IF(state->PaintedFrame != 0 && UI::Internal::IsFrameRendering() && state->PaintedFrame == UI::GetCurrentFrame(),
            S("A text field's state was released in the frame that built it, before the frame was drawn. Release it in "
              "App::End or the next App::Begin, or before building the field this frame."));
        ClearRuns(state);
        ReleaseLayoutStorage(state);
        if (state->ContentArena.Base) SArena_Release(&state->ContentArena);
        if (state->RecordArena.Base) SArena_Release(&state->RecordArena);
        for (SArena& arena : state->UndoArenas)
            if (arena.Base) SArena_Release(&arena);
        // The configuration outlives the content, so a state built again edits as it did.
        const Config configuration = state->Configuration;
        const size_t undoBudget = state->UndoBudgetBytes;
        *state = {};
        state->Configuration = configuration;
        state->UndoBudgetBytes = undoBudget;
    }

    namespace
    {
        constexpr size_t c_layoutReserveFloor = 1u * 1024u * 1024u;
        constexpr size_t c_layoutReserveSlack = 64u * 1024u;

        // The half the next layout is built in, emptied and able to hold `bytes`. One too small is
        // made again at the size needed, which is safe as it holds nothing in use.
        SArena* NextHalf(State* state, ArenaPair* pair, size_t bytes)
        {
            if (state->TransientArena) return state->TransientArena;
            SArena* half = &pair->Halves[pair->Index ^ 1];
            bytes += c_layoutReserveSlack;
            if (half->Base && half->Reserved < bytes) SArena_Release(half);
            if (half->Base) SArena_Reset(half);
            else *half = SArena_MakeWithReserve(bytes > c_layoutReserveFloor ? bytes : c_layoutReserveFloor, "text layout");
            return half;
        }

        // The most a layout's half holds: its paragraphs, its lines, and the lines wrapped for it
        // before CreateLayout copies them in. A line holds at least one character, or ends a paragraph.
        size_t LayoutBytes(u32 paragraphCount, u32 length)
        {
            const size_t lines = (size_t)length + 2 * (size_t)paragraphCount + 1;
            return (size_t)paragraphCount * (sizeof(Paragraph) + 2 * alignof(Line)) + 2 * lines * sizeof(Line) + sizeof(Layout);
        }

        // A metric half holds the paragraphs' shapes and the wrap metrics cloned within their budget.
        size_t MetricBytes(u32 paragraphCount) { return (size_t)paragraphCount * sizeof(ParagraphShape) + ReflowMetricMemoryBudget; }

        void Flip(ArenaPair* pair, bool decommit = false)
        {
            SArena* old = &pair->Halves[pair->Index];
            pair->Index ^= 1;
            if (!old->Base) return;
            if (decommit) SArena_ResetAndDecommit(old);
            else SArena_Reset(old);
        }

        void ReleasePair(ArenaPair* pair)
        {
            for (SArena& half : pair->Halves) SArena_Release(&half);
            pair->Index = 0;
        }

        struct Candidate
        {
            u32 VisibleEnd;
            f32 VisibleX;
            u32 Next;
            u32 NextUnit;
        };

        const SChar* NormalizeText(const SChar* text, u32* length)
        {
            if (text) return text;
            *length = 0;
            return S("");
        }

        bool IsBreakingSpace(u32 codepoint)
        {
            return codepoint == u' '
                || codepoint == u'\t'
                || codepoint == 0x1680
                || (codepoint >= 0x2000 && codepoint <= 0x2006)
                || codepoint == 0x2008
                || codepoint == 0x2009
                || codepoint == 0x200A
                || codepoint == 0x205F
                || codepoint == 0x3000;
        }

        bool IsBreakAfterChar(u32 codepoint)
        {
            return codepoint == u'-'
                || codepoint == u'/'
                || codepoint == 0x00AD
                || codepoint == 0x2010
                || codepoint == 0x2013
                || codepoint == 0x2014;
        }

        bool IsCjk(u32 codepoint)
        {
            return (codepoint >= 0x1100 && codepoint <= 0x11FF) || (codepoint >= 0x2E80 && codepoint <= 0x303E)
                || (codepoint >= 0x3041 && codepoint <= 0x33FF) || (codepoint >= 0x3400 && codepoint <= 0x4DBF)
                || (codepoint >= 0x4E00 && codepoint <= 0x9FFF) || (codepoint >= 0xA000 && codepoint <= 0xA4CF)
                || (codepoint >= 0xAC00 && codepoint <= 0xD7A3) || (codepoint >= 0xF900 && codepoint <= 0xFAFF)
                || (codepoint >= 0xFF00 && codepoint <= 0xFF60) || (codepoint >= 0x20000 && codepoint <= 0x2FA1F);
        }

        bool IsNoBreakBefore(u32 codepoint)
        {
            return codepoint == 0x3001 || codepoint == 0x3002
                || codepoint == 0x3009 || codepoint == 0x300B || codepoint == 0x300D
                || codepoint == 0x300F || codepoint == 0x3011 || codepoint == 0x3015
                || codepoint == 0xFF01 || codepoint == 0xFF09 || codepoint == 0xFF0C
                || codepoint == 0xFF0E || codepoint == 0xFF1A || codepoint == 0xFF1B
                || codepoint == 0xFF1F || codepoint == 0xFF3D || codepoint == 0xFF5D;
        }

        bool IsNoBreakAfter(u32 codepoint)
        {
            return codepoint == 0x3008
                || codepoint == 0x300A
                || codepoint == 0x300C
                || codepoint == 0x300E
                || codepoint == 0x3010
                || codepoint == 0x3014
                || codepoint == 0xFF08
                || codepoint == 0xFF3B
                || codepoint == 0xFF5B;
        }

        u32 CodepointAt(const SChar* text, u32 length, u32 index)
        {
            if (index >= length) return 0;
            const u32 first = (u32)(u16)text[index];
            if (first < 0xD800 || first > 0xDFFF) return first;
            u32 codepoint = 0;
            u32 units = 0;
            Emoji::DecodeUtf16(text, length, index, &codepoint, &units);
            return codepoint;
        }

        f32 CaretBoundaryX(const Renderer::Text::ShapedText& shaped, u32 index)
        {
            index = min(index, shaped.TextLength);
            if (shaped.CaretOffsets) return shaped.CaretOffsets[index];

            f32 left = 0.0f;
            f32 right = 0.0f;
            Renderer::Text::RangeBounds(shaped, 0, index, &left, &right);
            return index ? right : left;
        }

        WrapUnitFlags ClassifyWrapUnit(u32 codepoint, u32 nextCodepoint, bool atEnd)
        {
            if (codepoint <= 0x7F)
            {
                if (codepoint == u' ' || codepoint == u'\t') return WrapUnit_BreakingSpace;
                else if (atEnd || codepoint == u'-' || codepoint == u'/') return WrapUnit_BreakAfter;
                return WrapUnit_None;
            }
            if (IsBreakingSpace(codepoint)) return WrapUnit_BreakingSpace;
            if (atEnd || IsBreakAfterChar(codepoint)
                || ((IsCjk(codepoint) || IsCjk(nextCodepoint)) && !IsNoBreakAfter(codepoint) && !IsNoBreakBefore(nextCodepoint)))
            {
                return WrapUnit_BreakAfter;
            }
            return WrapUnit_None;
        }

        void SetWrapUnitFlag(u8* packedFlags, u32 unitIndex, WrapUnitFlags flags)
        {
            const u32 shift = (unitIndex & 3u) * 2u;
            u8& packed = packedFlags[unitIndex >> 2];
            packed = (u8)((packed & ~(3u << shift)) | ((u32)flags << shift));
        }

        void ClassifyWrapUnits(const SChar* text, u32 length, const WrapUnit* units, u8* packedFlags, u32 unitCount)
        {
            u32 codepoint = unitCount ? CodepointAt(text, length, 0) : 0;
            for (u32 i = 0; i < unitCount; i++)
            {
                const WrapUnit& unit = units[i];
                const bool atEnd = unit.End >= length;
                const u32 nextStart = unit.End;
                const u32 nextCodepoint = !atEnd && i + 1 < unitCount ? CodepointAt(text, length, nextStart) : 0;
                SetWrapUnitFlag(packedFlags, i, ClassifyWrapUnit(codepoint, nextCodepoint, atEnd));
                codepoint = nextCodepoint;
            }
        }

        u32 BuildWrapUnits(SArena* scratch, const SChar* text, u32 length, const Run& run, WrapUnit** outUnits,
            u8** outFlags)
        {
            EnsureIndex(run);
            const auto& shaped = run.Shaped;
            SArray<WrapUnit> units = SArray_Make<WrapUnit>(scratch, max(run.BoundaryCount, 1u));
            for (u32 i = 1; i < run.BoundaryCount; i++)
            {
                const u32 end = run.Boundaries[i].Position;
                SArray_Push(&units, WrapUnit{ end, CaretBoundaryX(shaped, end) });
            }

            const size_t flagBytes = WrapUnitFlagBytes(units.Count);
            u8* packedFlags = flagBytes ? (u8*)SArena_Alloc(scratch, flagBytes, alignof(u8)) : nullptr;
            if (flagBytes) memset(packedFlags, 0, flagBytes);
            ClassifyWrapUnits(text, length, units.Data, packedFlags, units.Count);

            *outUnits = units.Data;
            *outFlags = packedFlags;
            return units.Count;
        }

        u64 HashParagraph(const SChar* text, u32 length)
        {
            u64 hash = 14695981039346656037ull;
            for (u32 i = 0; i < length; i++)
            {
                hash ^= (u64)(u16)text[i];
                hash *= 1099511628211ull;
            }
            hash ^= (u64)length * 1099511628211ull;
            return hash;
        }

        u32 CountParagraphs(const SChar* text, u32 length)
        {
            u32 count = 1;
            for (u32 i = 0; i < length; i++)
            {
                if (text[i] == u'\n') count++;
            }
            return count;
        }

        Renderer::Text::ShapeRequest ShapeRequestFor(const SChar* text, u32 length, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            return { text, length, fontFamily, fontSize, styleFlags, nullptr, 0 };
        }

        void InitializeParagraphs(const SChar* text, u32 length, Paragraph* paragraphs, ParagraphShape* shapes, u32 count)
        {
            u32 offset = 0;
            for (u32 i = 0; i < count; i++)
            {
                u32 end = offset;
                while (end < length && text[end] != u'\n') end++;

                paragraphs[i].Start = offset;
                paragraphs[i].Length = end - offset;
                paragraphs[i].Hash = HashParagraph(text + offset, end - offset);
                paragraphs[i].Shape = shapes ? &shapes[i] : nullptr;
                offset = end + 1;
            }
        }

        bool AnalyzeParagraph(State* cache, SArena* metricArena, const SChar* text, u32 length, const SChar* fontFamily, u16 fontSize,
            u16 styleFlags, ParagraphShape* outShape)
        {
            *outShape = {};
            const Renderer::Text::ShapeRequest request = ShapeRequestFor(text, length, fontFamily, fontSize, styleFlags);
            State* runs = cache->RunSource ? cache->RunSource : cache;
            outShape->Retained = cache->TransientArena ? Retain(runs, request) : MakeRun(request);
            if (!outShape->Retained) return false;
            if (cache->TransientArena) AddRef(outShape->Retained);
            outShape->WrapUnitCount =
                BuildWrapUnits(metricArena, text, length, *outShape->Retained, &outShape->WrapUnits, &outShape->WrapFlags);
            outShape->InitialCaret = CaretBoundaryX(outShape->Retained->Shaped, 0);
            outShape->HasMetrics = true;
            return true;
        }

        bool BreaksWords(const State* cache) { return cache && cache->Configuration.Editable; }

        void PushLine(SArray<Line>* lines, u32 start, u32 visibleEnd, f32 startX, f32 visibleEndX, bool hardBreak)
        {
            Line line = {};
            line.Start = start;
            line.Length = visibleEnd - start;
            line.Left = min(startX, visibleEndX);
            line.Width = fabsf(visibleEndX - startX);
            line.HardBreak = hardBreak;
            SArray_Push(lines, line);
        }

        void LayoutParagraph(SArray<Line>* lines, u32 length, f32 wrapWidth, f32 initialCaret, const WrapUnit* units, const u8* packedFlags,
            u32 unitCount, bool breakWords)
        {
            if (length == 0)
            {
                PushLine(lines, 0, 0, initialCaret, initialCaret, true);
                return;
            }
            const f32 paragraphEndX = units && unitCount ? units[unitCount - 1].BoundaryX : initialCaret;
            if (wrapWidth <= 0.0f || !units || unitCount == 0)
            {
                PushLine(lines, 0, length, initialCaret, paragraphEndX, true);
                return;
            }

            u32 lineStart = 0;
            u32 firstUnit = 0;

            while (lineStart < length)
            {
                Candidate fitting = {};
                bool hasFitting = false;
                bool committed = false;
                u32 overlongEnd = lineStart;
                u32 overlongNextUnit = firstUnit;
                f32 overlongEndX = firstUnit ? units[firstUnit - 1].BoundaryX : initialCaret;
                const f32 lineStartX = overlongEndX;

                for (u32 i = firstUnit; i < unitCount;)
                {
                    const WrapUnit& unit = units[i];
                    const WrapUnitFlags unitFlags = WrapUnitFlagAt(packedFlags, i);
                    const u32 unitStart = i ? units[i - 1].End : 0;
                    const f32 unitStartX = i ? units[i - 1].BoundaryX : initialCaret;

                    Candidate candidate = {};
                    bool hasCandidate = false;
                    if ((unitFlags & WrapUnit_BreakingSpace) != 0)
                    {
                        const u32 visibleEnd = unitStart;
                        const f32 visibleX = unitStartX;
                        u32 next = unit.End;
                        i++;
                        while (i < unitCount && (WrapUnitFlagAt(packedFlags, i) & WrapUnit_BreakingSpace) != 0)
                        {
                            next = units[i].End;
                            i++;
                        }
                        candidate = { visibleEnd, visibleX, next, i };
                        hasCandidate = true;
                    }
                    else
                    {
                        i++;
                        if ((unitFlags & WrapUnit_BreakAfter) != 0)
                        {
                            candidate = { unit.End, unit.BoundaryX, unit.End, i };
                            hasCandidate = true;
                        }
                    }

                    const u32 reached = hasCandidate ? candidate.VisibleEnd : unit.End;
                    const f32 reachedX = hasCandidate ? candidate.VisibleX : unit.BoundaryX;
                    const f32 reachedWidth = fabsf(reachedX - lineStartX);
                    if (reached > lineStart && reachedWidth <= wrapWidth)
                    {
                        overlongEnd = reached;
                        overlongEndX = reachedX;
                        overlongNextUnit = hasCandidate ? candidate.NextUnit : i;
                    }
                    if (hasCandidate && reachedWidth <= wrapWidth)
                    {
                        fitting = candidate;
                        hasFitting = true;
                    }

                    if (hasCandidate && candidate.Next >= length && candidate.VisibleEnd < length)
                    {
                        const f32 fullWidth = fabsf(paragraphEndX - lineStartX);
                        if (fullWidth <= wrapWidth)
                        {
                            fitting = { length, paragraphEndX, length, unitCount };
                            hasFitting = true;
                        }
                        else if (hasFitting)
                        {
                            PushLine(lines, lineStart, fitting.VisibleEnd, lineStartX, fitting.VisibleX, true);
                            lineStart = fitting.Next;
                            firstUnit = fitting.NextUnit;
                            committed = true;
                            break;
                        }
                    }

                    if (reachedWidth > wrapWidth && (hasFitting || hasCandidate))
                    {
                        const Candidate& end = hasFitting ? fitting : candidate;
                        PushLine(lines, lineStart, end.VisibleEnd, lineStartX, end.VisibleX, end.Next >= length);
                        lineStart = end.Next;
                        firstUnit = end.NextUnit;
                        committed = true;
                        break;
                    }
                    if (reachedWidth > wrapWidth && breakWords)
                    {
                        const bool usedFittingEnd = overlongEnd > lineStart;
                        const u32 end = usedFittingEnd ? overlongEnd : unit.End;
                        const f32 endX = usedFittingEnd ? overlongEndX : unit.BoundaryX;
                        PushLine(lines, lineStart, end, lineStartX, endX, end >= length);
                        firstUnit = usedFittingEnd ? overlongNextUnit : i;
                        lineStart = end;
                        committed = true;
                        break;
                    }
                }

                if (committed) continue;
                if (hasFitting)
                {
                    PushLine(lines, lineStart, fitting.VisibleEnd, lineStartX, fitting.VisibleX, true);
                    lineStart = fitting.Next;
                    firstUnit = fitting.NextUnit;
                    continue;
                }

                PushLine(lines, lineStart, length, lineStartX, paragraphEndX, true);
                lineStart = length;
            }
        }

        // Wraps into the arena given: CreateLayout copies the lines into the layout and points the paragraph there.
        void WrapParagraph(Paragraph* paragraph, SArena* arena, SArena* scratch, f32 wrapWidth, const ParagraphShape& shape, bool breakWords)
        {
            SArenaScope scratchScope(scratch);
            Line inlineLines[8] = {};
            SArray<Line> lines = { inlineLines, 0, (u32)(sizeof(inlineLines) / sizeof(inlineLines[0])), scratch, nullptr };
            LayoutParagraph(&lines, paragraph->Length, wrapWidth, shape.InitialCaret, shape.WrapUnits, shape.WrapFlags,
                shape.WrapUnitCount, breakWords);

            paragraph->LineCount = lines.Count;
            paragraph->LinesOrigin = 0;
            paragraph->Lines = (Line*)SArena_Alloc(arena, sizeof(Line) * max(lines.Count, 1u), alignof(Line));
            paragraph->ContentWidth = 0.0f;
            for (u32 i = 0; i < lines.Count; i++)
            {
                paragraph->Lines[i] = lines.Data[i];
                paragraph->ContentWidth = max(paragraph->ContentWidth, lines.Data[i].Width);
            }
        }

        template <typename T> T* CloneArray(SArena* arena, const T* source, size_t count)
        {
            if (count == 0) return nullptr;
            T* copy = (T*)SArena_Alloc(arena, count * sizeof(T), alignof(T));
            if (source) memcpy(copy, source, count * sizeof(T));
            else memset(copy, 0, count * sizeof(T));
            return copy;
        }

        size_t ProjectAllocation(size_t used, size_t bytes, size_t alignment)
        {
            if (bytes == 0) return used;
            const size_t aligned = (used + alignment - 1) & ~(alignment - 1);
            if (aligned < used || bytes > SIZE_MAX - aligned) return SIZE_MAX;
            return aligned + bytes;
        }

        bool CloneWrapMetrics(const ParagraphShape& source, SArena* arena, size_t budget, ParagraphShape* outShape)
        {
            const size_t unitBytes = (size_t)source.WrapUnitCount * sizeof(WrapUnit);
            const size_t flagBytes = WrapUnitFlagBytes(source.WrapUnitCount);
            size_t projected = ProjectAllocation(arena->Used, unitBytes, alignof(WrapUnit));
            projected = ProjectAllocation(projected, flagBytes, alignof(u8));
            if (projected > budget) return false;
            outShape->WrapUnits = CloneArray(arena, source.WrapUnits, source.WrapUnitCount);
            outShape->WrapFlags = CloneArray(arena, source.WrapFlags, flagBytes);
            outShape->WrapUnitCount = source.WrapUnitCount;
            outShape->InitialCaret = source.InitialCaret;
            outShape->HasMetrics = true;
            return true;
        }

        bool RetainFullShape(Run* run, size_t* used, ParagraphShape* outShape)
        {
            if (used)
            {
                const size_t bytes = run->Storage->Arena.Used
                    + (run->VisualClusters ? 0 : (size_t)run->Shaped.ClusterCount * sizeof(u32));
                if (bytes > FullShapeMemoryBudget - *used) return false;
                *used += bytes;
            }
            outShape->Retained = run;
            AddRef(run);
            return true;
        }

        Layout* CreateLayout(SArena* arena, Paragraph* paragraphs, u32 paragraphCount, f32 lineHeight, const SChar* text,
            const SChar* fontFamily, u16 fontSize, u16 styleFlags)
        {
            Layout* layout = SArena_PushAndZeroStruct(arena, Layout);
            layout->Paragraphs = paragraphs;
            layout->ParagraphCount = paragraphCount;
            layout->LineHeight = lineHeight;
            u32 lineCount = 0;
            for (u32 i = 0; i < paragraphCount; i++) lineCount += paragraphs[i].LineCount;
            layout->Lines = (Line*)SArena_Alloc(arena, sizeof(Line) * max(lineCount, 1u), alignof(Line));
            layout->LineCount = lineCount;
            layout->Text = text;
            layout->TextLength = paragraphCount ? paragraphs[paragraphCount - 1].Start + paragraphs[paragraphCount - 1].Length : 0;
            if (fontFamily)
            {
                const size_t bytes = (SStr_Length(fontFamily) + 1) * sizeof(SChar);
                SChar* copy = (SChar*)SArena_Alloc(arena, bytes, alignof(SChar));
                memcpy(copy, fontFamily, bytes);
                layout->FontFamily = copy;
            }
            layout->FontSize = fontSize;
            layout->StyleFlags = styleFlags;
            u32 written = 0;
            for (u32 i = 0; i < paragraphCount; i++)
            {
                Paragraph& paragraph = paragraphs[i];
                Line* slice = layout->Lines + written;
                for (u32 j = 0; j < paragraph.LineCount; j++)
                {
                    Line line = paragraph.Lines[j];
                    line.Start = line.Start - paragraph.LinesOrigin + paragraph.Start;
                    line.ParagraphIndex = i;
                    layout->Lines[written++] = line;
                }
                // The paragraph's lines are kept once, in the layout, where the next layout reuses them.
                if (paragraph.Lines)
                {
                    paragraph.Lines = slice;
                    paragraph.LinesOrigin = paragraph.Start;
                }
                layout->ContentWidth = max(layout->ContentWidth, paragraph.ContentWidth);
            }
            return layout;
        }

        void ReleaseShapes(ParagraphShape* shapes, u32 count)
        {
            if (!shapes) return;
            for (u32 i = 0; i < count; i++)
            {
                ReleaseRun(shapes[i].Retained);
                shapes[i] = {};
            }
        }

        void ReleaseLayoutStorage(State* cache)
        {
            if (!cache) return;
            ReleaseShapes(cache->Shapes, cache->ParagraphCount);
            ReleasePair(&cache->Metrics);
            ReleasePair(&cache->Layouts);
            cache->Shapes = nullptr;
            cache->Current = nullptr;
            cache->FontFamily = nullptr;
            cache->Paragraphs = nullptr;
            cache->ParagraphCount = 0;
        }

        bool RewrapWidth(State* cache, SArena* scratch, const SChar* text, u32 length, f32 wrapWidth)
        {
            text = NormalizeText(text, &length);
            Paragraph* previous = cache->Paragraphs;
            const u32 count = cache->ParagraphCount;
            for (u32 i = 0; i < count; i++)
            {
                if (!previous[i].Shape || !previous[i].Shape->HasMetrics) return false;
            }

            SArena* layoutArena = NextHalf(cache, &cache->Layouts, LayoutBytes(count, length));
            Paragraph* paragraphs = (Paragraph*)SArena_Alloc(layoutArena, (size_t)count * sizeof(Paragraph), alignof(Paragraph));
            memset(paragraphs, 0, (size_t)count * sizeof(Paragraph));

            for (u32 i = 0; i < count; i++)
            {
                paragraphs[i].Start = previous[i].Start;
                paragraphs[i].Length = previous[i].Length;
                paragraphs[i].Hash = previous[i].Hash;
                paragraphs[i].Shape = previous[i].Shape;
                WrapParagraph(&paragraphs[i], layoutArena, scratch, wrapWidth, *paragraphs[i].Shape, BreaksWords(cache));
            }

            Layout* layout = CreateLayout(layoutArena, paragraphs, count, cache->Current->LineHeight, text, cache->FontFamily,
                cache->FontSize, cache->StyleFlags);

            cache->Paragraphs = paragraphs;
            cache->ParagraphCount = count;
            cache->Current = layout;
            Flip(&cache->Layouts);
            return true;
        }

        void Rebuild(State* cache, SArena* scratch, const SChar* text, u32 length, f32 wrapWidth, const SChar* fontFamily, u16 fontSize,
            u16 styleFlags, bool shapeUsable, bool linesUsable)
        {
            const Renderer::FontMetrics metrics = Renderer::MeasureFontMetrics(fontFamily, fontSize, styleFlags);
            text = NormalizeText(text, &length);

            Paragraph* ownedPrevious = cache->Paragraphs;
            const u32 ownedPreviousCount = cache->ParagraphCount;
            ParagraphShape* ownedPreviousShapes = cache->Shapes;
            Paragraph* previous = shapeUsable ? ownedPrevious : nullptr;
            const u32 previousCount = shapeUsable ? ownedPreviousCount : 0;

            const u32 count = CountParagraphs(text, length);
            SArena* layoutArena = NextHalf(cache, &cache->Layouts, LayoutBytes(count, length));
            Paragraph* paragraphs = (Paragraph*)SArena_Alloc(layoutArena, (size_t)count * sizeof(Paragraph), alignof(Paragraph));
            memset(paragraphs, 0, (size_t)count * sizeof(Paragraph));

            SArena* nextMetricArena = NextHalf(cache, &cache->Metrics, MetricBytes(count));
            ParagraphShape* shapes =
                (ParagraphShape*)SArena_Alloc(nextMetricArena, (size_t)count * sizeof(ParagraphShape), alignof(ParagraphShape));
            memset(shapes, 0, (size_t)count * sizeof(ParagraphShape));
            InitializeParagraphs(text, length, paragraphs, shapes, count);
            // The budget is for the wrap metrics cloned below, not the paragraph array before them.
            const size_t metricBudget = cache->TransientArena ? SIZE_MAX : nextMetricArena->Used + ReflowMetricMemoryBudget;

            const Paragraph** sources = (const Paragraph**)SArena_Alloc(scratch, (size_t)count * sizeof(Paragraph*), alignof(Paragraph*));
            memset(sources, 0, (size_t)count * sizeof(Paragraph*));

            u32 prefix = 0;
            while (prefix < count && prefix < previousCount && previous[prefix].Start == paragraphs[prefix].Start
                   && previous[prefix].Hash == paragraphs[prefix].Hash)
            {
                sources[prefix] = &previous[prefix];
                prefix++;
            }

            u32 suffix = 0;
            while (suffix < count - prefix && suffix < previousCount - prefix
                   && previous[previousCount - 1 - suffix].Hash == paragraphs[count - 1 - suffix].Hash)
            {
                sources[count - 1 - suffix] = &previous[previousCount - 1 - suffix];
                suffix++;
            }

            if (linesUsable)
            {
                for (u32 i = 0; i < count; i++)
                {
                    if (!sources[i]) continue;
                    paragraphs[i].Lines = sources[i]->Lines;
                    paragraphs[i].LinesOrigin = sources[i]->LinesOrigin;
                    paragraphs[i].LineCount = sources[i]->LineCount;
                    paragraphs[i].ContentWidth = sources[i]->ContentWidth;
                }
            }

            size_t fullShapeBytes = 0;
            size_t* fullShapeBudget = cache->TransientArena ? nullptr : &fullShapeBytes;
            const bool breakWords = BreaksWords(cache);

            // Each paragraph that needs shaping is analyzed, measured, wrapped and kept or let go
            // before the next, so its run's storage goes back to the pool and its scratch is reused:
            // a large document holds one paragraph's analysis at a time, not all of them.
            u8* analyzedHere = (u8*)SArena_Alloc(scratch, count, alignof(u8));
            memset(analyzedHere, 0, count);
            const bool scratchIsOwn = scratch != nextMetricArena && scratch != layoutArena;
            for (u32 i = 0; i < count; i++)
            {
                const Paragraph* source = sources[i];
                const bool sourceHasMetrics = source && source->Shape && source->Shape->HasMetrics;
                if (sourceHasMetrics || (source && paragraphs[i].Lines)) continue;

                const SArenaMark mark = SArena_Mark(scratch);
                ParagraphShape analyzed = {};
                if (AnalyzeParagraph(cache, scratch, text + paragraphs[i].Start, paragraphs[i].Length, fontFamily, fontSize, styleFlags,
                        &analyzed))
                {
                    analyzedHere[i] = 1;
                    CloneWrapMetrics(analyzed, nextMetricArena, metricBudget, &shapes[i]);
                    if (!paragraphs[i].Lines) WrapParagraph(&paragraphs[i], layoutArena, scratch, wrapWidth, analyzed, breakWords);
                    RetainFullShape(analyzed.Retained, fullShapeBudget, &shapes[i]);
                }
                ReleaseShapes(&analyzed, 1);
                if (scratchIsOwn) SArena_PopTo(mark);
            }

            // Then the paragraphs kept from the previous layout, after the new ones in the budgets.
            for (u32 i = 0; i < count; i++)
            {
                if (analyzedHere[i]) continue;
                ParagraphShape* sourceShape = sources[i] ? sources[i]->Shape : nullptr;
                if (!sourceShape) continue;
                if (sourceShape->HasMetrics) CloneWrapMetrics(*sourceShape, nextMetricArena, metricBudget, &shapes[i]);
                if (!paragraphs[i].Lines && sourceShape->HasMetrics)
                    WrapParagraph(&paragraphs[i], layoutArena, scratch, wrapWidth, *sourceShape, breakWords);
                if (sourceShape->Retained) RetainFullShape(sourceShape->Retained, fullShapeBudget, &shapes[i]);
            }

            Layout* layout =
                CreateLayout(layoutArena, paragraphs, count, metrics.LineHeight, text, fontFamily, fontSize, styleFlags);

            cache->Paragraphs = paragraphs;
            cache->ParagraphCount = count;
            cache->Shapes = shapes;
            cache->Current = layout;

            ReleaseShapes(ownedPreviousShapes, ownedPreviousCount);

            Flip(&cache->Metrics, true);
            if (!cache->TransientArena) SArena_Trim(nextMetricArena, nextMetricArena->Used);
            Flip(&cache->Layouts);
        }

        struct ShapedRangeLease
        {
            ShapedRange Range = {};
            PreparedLines Prepared = {};
        };

        bool AcquireShapedRange(const Layout* layout, u32 lineIndex, const PreparedLines* prepared, SArena* arena, ShapedRangeLease* lease)
        {
            *lease = {};
            if (GetShapedRange(layout, lineIndex, prepared, &lease->Range)) return true;
            PrepareLines(layout, lineIndex, lineIndex + 1, &lease->Prepared, arena);
            return GetShapedRange(layout, lineIndex, &lease->Prepared, &lease->Range);
        }

        void ReleaseShapedRange(ShapedRangeLease* lease)
        {
            ReleasePreparedLines(&lease->Prepared);
            *lease = {};
        }

        u32 CaretStop(const Layout* layout, u32 index, bool forward, u32 fallback)
        {
            if (!layout || layout->LineCount == 0) return fallback;
            u32 lineIndex = LineIndexFromIndex(layout, index);
            if (!forward && lineIndex > 0 && layout->Lines[lineIndex].Start == index) lineIndex--;
            const Line& line = layout->Lines[lineIndex];
            const u32 lineEnd = line.Start + line.Length;
            if (forward ? (index < line.Start || index >= lineEnd) : (index <= line.Start || index > lineEnd)) return fallback;

            const u32 paragraphStart = layout->Paragraphs[line.ParagraphIndex].Start;
            const u32 position = index - paragraphStart;
            const u32 low = line.Start - paragraphStart;
            const u32 high = lineEnd - paragraphStart;
            u32 result = fallback;
            SArenaScope scratch = SArena_Scratch();
            ShapedRangeLease lease = {};
            if (AcquireShapedRange(layout, lineIndex, nullptr, scratch, &lease) && lease.Range.Text)
            {
                const u32 stop = forward ? min(NextBoundary(*lease.Range.Text, position), high) : max(BoundaryBefore(*lease.Range.Text, position - 1), low);
                if (forward ? stop > position : stop < position) result = paragraphStart + stop;
            }
            ReleaseShapedRange(&lease);
            return result;
        }
    }

    const Layout* ResolveLayout(State* cache, SArena* scratch, f32 wrapWidth, const SChar* fontFamily, u16 fontSize, u16 styleFlags)
    {
        if (!cache || !scratch) return nullptr;
        S_FAIL_IF(cache->TransientArena == scratch);
        const SString content = GetText(cache);
        const SChar* text = content.Data->Base;
        const u32 length = content.Data->Length;
        const u32 revision = SString_Revision(content);
        const u32 metricsGeneration = Renderer::GetFontMetricsGeneration();
        const bool sameText =
            !cache->LayoutInvalid && cache->Current && cache->Current->TextLength == length
            && cache->Current->Text == text && cache->TextRevision == revision;
        const bool sameFont = cache->FontFamily == fontFamily
            || (cache->FontFamily && fontFamily && SStr_Compare(cache->FontFamily, fontFamily) == 0);
        const bool sameShape = sameFont && cache->FontSize == fontSize && cache->StyleFlags == styleFlags
                               && cache->MetricsGeneration == metricsGeneration;
        const bool sameWrap = cache->WrapWidth == wrapWidth;

        if (sameText && sameShape && sameWrap) return cache->Current;

        SArenaScope scratchScope(scratch);
        const bool widthOnly = sameText && sameShape && !sameWrap;
        const bool rewrapped = widthOnly && RewrapWidth(cache, scratch, text, length, wrapWidth);
        if (!rewrapped)
        {
            Rebuild(cache, scratch, text, length, wrapWidth, fontFamily, fontSize, styleFlags, sameShape && cache->Current != nullptr,
                sameShape && sameWrap && cache->Current != nullptr);
        }

        cache->TextRevision = revision;
        cache->LayoutInvalid = false;
        cache->WrapWidth = wrapWidth;
        cache->FontFamily = cache->Current->FontFamily;
        cache->FontSize = fontSize;
        cache->StyleFlags = styleFlags;
        cache->MetricsGeneration = metricsGeneration;
        return cache->Current;
    }

    f32 UnwrappedContentWidth(const Layout* layout)
    {
        f32 width = 0.0f;
        if (layout)
            for (u32 i = 0; i < layout->ParagraphCount; i++)
            {
                const ParagraphShape* shape = layout->Paragraphs[i].Shape;
                if (shape && shape->Retained) width = max(width, shape->Retained->Shaped.Width);
                else if (shape && shape->WrapUnitCount)
                    width = max(width, fabsf(shape->WrapUnits[shape->WrapUnitCount - 1].BoundaryX - shape->InitialCaret));
            }
        return width;
    }

    u32 LineIndexFromIndex(const Layout* layout, u32 index)
    {
        if (!layout || layout->LineCount == 0) return 0;
        u32 low = 0;
        u32 high = layout->LineCount - 1;
        while (low < high)
        {
            const u32 mid = (low + high + 1) / 2;
            if (index >= layout->Lines[mid].Start) low = mid;
            else high = mid - 1;
        }
        return low;
    }

    u32 LineStart(const Layout* layout, u32 lineIndex)
    {
        return layout && lineIndex < layout->LineCount ? layout->Lines[lineIndex].Start : 0;
    }

    u32 LineEnd(const Layout* layout, u32 lineIndex)
    {
        if (!layout || lineIndex >= layout->LineCount) return 0;
        return layout->Lines[lineIndex].Start + layout->Lines[lineIndex].Length;
    }

    void PrepareLines(const Layout* layout, u32 firstLine, u32 lastLine, PreparedLines* outPrepared, SArena* arena,
        Renderer::TextOverflow overflow)
    {
        if (!outPrepared) return;
        *outPrepared = {};
        if (!layout || layout->LineCount == 0 || !arena) return;

        firstLine = min(firstLine, layout->LineCount);
        lastLine = max(firstLine, min(lastLine, layout->LineCount));
        const u32 lineCount = lastLine - firstLine;

        outPrepared->Layout = layout;
        outPrepared->FirstLine = firstLine;
        outPrepared->LineCount = lineCount;
        Run* temporary = nullptr;
        u32 temporaryParagraph = UINT32_MAX;
        for (u32 i = firstLine; i < lastLine; i++)
        {
            const Line& line = layout->Lines[i];
            if (line.ParagraphIndex >= layout->ParagraphCount) continue;
            const Paragraph& paragraph = layout->Paragraphs[line.ParagraphIndex];
            Run* run = paragraph.Shape ? paragraph.Shape->Retained : nullptr;
            if (!run)
            {
                if (temporaryParagraph != line.ParagraphIndex)
                {
                    ReleaseRun(temporary);
                    temporary = MakeRun(ShapeRequestFor(layout->Text + paragraph.Start,
                        paragraph.Length, layout->FontFamily, layout->FontSize, layout->StyleFlags));
                    temporaryParagraph = line.ParagraphIndex;
                }
                run = temporary;
            }
            PreparedRange* range = PrepareRange(run, line.Start - paragraph.Start, line.Length, arena, overflow);
            if (!range) continue;
            if (!outPrepared->Leases) outPrepared->Leases = SArena_PushArray<PreparedRange*>(arena, lineCount);
            outPrepared->Leases[i - firstLine] = range;
        }
        ReleaseRun(temporary);
    }

    void ReleasePreparedLines(PreparedLines* prepared)
    {
        if (!prepared) return;
        if (prepared->Leases)
        {
            for (u32 i = 0; i < prepared->LineCount; ++i)
                ReleasePreparedRange(prepared->Leases[i]);
        }
        *prepared = {};
    }

    bool GetShapedRange(const Layout* layout, u32 lineIndex, const PreparedLines* prepared, ShapedRange* outRange)
    {
        if (!outRange) return false;
        if (prepared && prepared->Layout == layout && lineIndex >= prepared->FirstLine
            && lineIndex - prepared->FirstLine < prepared->LineCount)
        {
            const auto* lease = prepared->Leases ? prepared->Leases[lineIndex - prepared->FirstLine] : nullptr;
            if (!lease) return false;
            *outRange = lease->View;
            return true;
        }
        if (!layout || lineIndex >= layout->LineCount) return false;
        const Line& line = layout->Lines[lineIndex];
        if (line.ParagraphIndex >= layout->ParagraphCount) return false;
        const Paragraph& paragraph = layout->Paragraphs[line.ParagraphIndex];
        Run* run = paragraph.Shape ? paragraph.Shape->Retained : nullptr;
        if (!run) return false;
        const u32 start = line.Start - paragraph.Start;
        *outRange = PrepareGeometry(run, start, line.Length);
        return true;
    }

    f32 XFromIndex(const ShapedRange& range, u32 lineOffset)
    {
        if (!range.Text || !range.Text->Shaped.CaretOffsets) return 0.0f;
        const u32 position = min(range.Text->Shaped.TextLength, range.Start + min(lineOffset, range.Length));
        return max(0.0f, min(range.Width, range.Text->Shaped.CaretOffsets[position] - range.Left));
    }

    Caret CaretFromIndex(const Layout* layout, u32 index, const PreparedLines* prepared)
    {
        Caret caret = {};
        if (!layout || layout->LineCount == 0) return caret;
        caret.LineIndex = LineIndexFromIndex(layout, index);
        const Line& line = layout->Lines[caret.LineIndex];
        if (line.Length == 0) return caret;

        SArenaScope scratch = SArena_Scratch();
        ShapedRangeLease lease = {};
        if (AcquireShapedRange(layout, caret.LineIndex, prepared, scratch, &lease))
        {
            const u32 offset = min(index, line.Start + line.Length) - line.Start;
            caret.X = XFromIndex(lease.Range, offset);
        }
        ReleaseShapedRange(&lease);
        return caret;
    }

    u32 IndexFromLineX(const Layout* layout, u32 lineIndex, f32 x, const PreparedLines* prepared)
    {
        if (!layout || layout->LineCount == 0) return 0;
        const u32 clamped = min(lineIndex, layout->LineCount - 1);
        const Line& line = layout->Lines[clamped];
        if (line.Length == 0) return line.Start;

        u32 result = line.Start;
        SArenaScope scratch = SArena_Scratch();
        ShapedRangeLease lease = {};
        if (AcquireShapedRange(layout, clamped, prepared, scratch, &lease))
        {
            const u32 offset = HitTest(*lease.Range.Text, lease.Range.Start, lease.Range.Length, max(x, 0.0f));
            result = layout->Paragraphs[line.ParagraphIndex].Start + offset;
        }
        ReleaseShapedRange(&lease);
        return result;
    }

    namespace
    {
        constexpr u32 c_undoMax = 128;
        constexpr u32 c_undoInsertSlack = 64;
        constexpr u64 c_undoCoalesceWindowUs = 2000000;
        constexpr size_t c_undoMaxRecordBytes = 1u * 1024u * 1024u;
        constexpr u64 c_caretBlinkUs = 530000;

        void EnsureUndoRecords(State* state)
        {
            if (state->Records) return;
            state->RecordArena = SArena_MakeWithReserve((size_t)c_undoMax * sizeof(UndoRecord), "text undo records");
            state->Records = (UndoRecord*)SArena_Alloc(&state->RecordArena,
                (size_t)c_undoMax * sizeof(UndoRecord), alignof(UndoRecord));
            memset(state->Records, 0, (size_t)c_undoMax * sizeof(UndoRecord));
        }

        SArena* EnsureUndoArena(State* state, u8 index)
        {
            SArena* arena = &state->UndoArenas[index];
            if (!arena->Base) *arena = SArena_MakeWithReserve(state->UndoBudgetBytes, "text undo");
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

            SArena_Trim(next, next->Used);
            SArena_ResetAndDecommit(&state->UndoArenas[state->UndoArenaIndex]);
            state->UndoArenaIndex = nextIndex;
        }

        size_t RecordBytes(const UndoRecord& record)
        {
            return ((size_t)record.RemovedLength + record.InsertedCapacity) * sizeof(SChar);
        }

        void DropOldestRecords(State* state, u32 dropCount)
        {
            if (dropCount == 0 || state->RecordCount == 0) return;
            if (dropCount >= state->RecordCount)
            {
                state->RecordCount = 0;
                state->RecordPosition = 0;
                return;
            }
            const u32 remaining = state->RecordCount - dropCount;
            memmove(state->Records, state->Records + dropCount, (size_t)remaining * sizeof(UndoRecord));
            state->RecordCount = remaining;
            state->RecordPosition = state->RecordPosition > dropCount ? state->RecordPosition - dropCount : 0;
        }

        void PushRecord(State* state, u32 start, const SChar* removed, u32 removedLength, const SChar* inserted, u32 insertedLength,
            u32 cursorBefore, u32 markBefore, u32 cursorAfter, u32 markAfter, bool coalescable)
        {
            const u64 nowUs = UI::GetFrameTimeUs();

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

            state->RecordCount = state->RecordPosition;

            u32 insertedCapacity = insertedLength;
            if (coalescable && removedLength == 0) insertedCapacity += c_undoInsertSlack;

            size_t recordBytes = ((size_t)removedLength + insertedCapacity) * sizeof(SChar);
            if (recordBytes > c_undoMaxRecordBytes || recordBytes > state->UndoBudgetBytes)
            {
                ClearHistory(state);
                return;
            }

            u32 drop = state->RecordCount == c_undoMax ? 1 : 0;
            size_t liveBytes = 0;
            for (u32 i = drop; i < state->RecordCount; i++) liveBytes += RecordBytes(state->Records[i]);
            while (drop < state->RecordCount && liveBytes + recordBytes > state->UndoBudgetBytes)
            {
                liveBytes -= RecordBytes(state->Records[drop++]);
            }
            DropOldestRecords(state, drop);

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

        u32 StepCharacter(const State* state, const Layout* layout, u32 index, bool forward)
        {
            const SChar* text = state->Buffer.Data->Base;
            const u32 length = state->Buffer.Data->Length;
            if (forward ? index >= length : index == 0) return index;
            u32 next = forward ? index + 1 : index - 1;
            if (next > 0 && next < length && SChar_IsHighSurrogate(text[next - 1]) && SChar_IsLowSurrogate(text[next]))
            {
                next = forward ? next + 1 : next - 1;
            }
            if (!layout || layout->Text != text || layout->TextLength != length) return next;
            return CaretStop(layout, index, forward, next);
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

            if (!SString_Reserve(buffer, postDeleteLength + limit + 1))
            {
                u32 headroom = buffer.Data->Capacity - 1 - postDeleteLength;
                if (limit > headroom) limit = headroom;
            }

            if (limit > 0 && limit < length && SChar_IsHighSurrogate(text[limit - 1]))
            {
                limit--;
            }
            return limit;
        }

        bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length, bool coalescable, SArena* scratch)
        {
            if (!state->Configuration.Editable || state->Configuration.ReadOnly) return false;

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
            if (!state->Configuration.Editable || state->Configuration.ReadOnly) return false;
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

        // Letters, digits and marks of every script are word characters; whitespace, punctuation and
        // symbols, emoji among them, separate words. Scripts written without spaces, such as Chinese
        // or Thai, are one word per run.
        bool IsWordCodePoint(u32 cp)
        {
            if (cp < 0x80) return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9') || cp == '_';
            if (cp <= 0xBF) return cp == 0xAA || cp == 0xB5 || cp == 0xBA;
            if (cp == 0xD7 || cp == 0xF7 || cp == 0x037E || cp == 0x0387 || cp == 0x1680) return false;
            if (cp >= 0x2000 && cp <= 0x2BFF) return false;
            if (cp >= 0x2E00 && cp <= 0x2E7F) return false;
            if ((cp >= 0x3000 && cp <= 0x3004) || (cp >= 0x3008 && cp <= 0x3020) || cp == 0x3030 || (cp >= 0x303D && cp <= 0x303F)
                || cp == 0x30FB)
                return false;
            if (cp >= 0xFE10 && cp <= 0xFE1F) return false;
            if (cp >= 0xFE30 && cp <= 0xFE6F) return false;
            if (cp == 0xFEFF) return false;
            if ((cp >= 0xFF01 && cp <= 0xFF0F) || (cp >= 0xFF1A && cp <= 0xFF20) || (cp >= 0xFF3B && cp <= 0xFF40 && cp != 0xFF3F)
                || (cp >= 0xFF5B && cp <= 0xFF65))
                return false;
            if (cp >= 0xFFF0 && cp <= 0xFFFF) return false;
            if (cp >= 0x1F000 && cp <= 0x1FAFF) return false;
            if (cp >= 0xE0000 && cp <= 0xE007F) return false;
            return true;
        }

        // Joiners and variation selectors belong to the character before them, so an emoji sequence
        // or a word joined with ZWNJ is never split.
        bool IsExtender(u32 cp) { return cp == 0x200C || cp == 0x200D || (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xE0100 && cp <= 0xE01EF); }

        u32 CodePointStart(const SChar* base, u32 length, u32 i)
        {
            if (i > 0 && i < length && SChar_IsLowSurrogate(base[i]) && SChar_IsHighSurrogate(base[i - 1])) return i - 1;
            return i;
        }

        u32 CodePointAt(const SChar* base, u32 length, u32 start)
        {
            if (start + 1 < length && SChar_IsHighSurrogate(base[start]) && SChar_IsLowSurrogate(base[start + 1]))
            {
                return SChar_DecodeSurrogatePair(base[start], base[start + 1]);
            }
            return (u32)(u16)base[start];
        }

        // Both halves of a surrogate pair take the class of their code point.
        bool IsWordAt(const SChar* base, u32 length, u32 i)
        {
            u32 start = CodePointStart(base, length, i);
            u32 cp = CodePointAt(base, length, start);
            while (IsExtender(cp) && start > 0)
            {
                start = CodePointStart(base, length, start - 1);
                cp = CodePointAt(base, length, start);
            }
            return IsWordCodePoint(cp);
        }

        u32 FindWordBoundaryLeft(const SChar* base, u32 length, u32 pos, bool multiline)
        {
            if (pos == 0) return 0;
            if (multiline && base[pos - 1] == u'\n') return pos - 1;

            u32 p = pos;
            while (p > 0 && !IsWordAt(base, length, p - 1) && !(multiline && base[p - 1] == u'\n')) p--;
            while (p > 0 && IsWordAt(base, length, p - 1)) p--;
            return p;
        }

        u32 FindWordBoundaryRight(const SChar* base, u32 length, u32 pos, bool multiline)
        {
            if (pos >= length) return length;
            if (multiline && base[pos] == u'\n') return pos + 1;

            u32 p = pos;
            while (p < length && IsWordAt(base, length, p)) p++;
            while (p < length && !IsWordAt(base, length, p) && !(multiline && base[p] == u'\n')) p++;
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

            bool wordRun = IsWordAt(base, length, pos);
            u32 start = pos;
            u32 end = pos;
            while (start > 0 && IsWordAt(base, length, start - 1) == wordRun && !(multiline && base[start - 1] == u'\n')) start--;
            while (end < length && IsWordAt(base, length, end) == wordRun && !(multiline && base[end] == u'\n')) end++;

            *outStart = start;
            *outEnd = end;
        }

        void MoveVertical(State* state, const LineContext& lines, i8 deltaY, Input::Unit unit, bool keepMark)
        {
            const Layout* layout = lines.Layout;
            if (!layout || layout->LineCount == 0) return;

            u32 length = state->Buffer.Data->Length;
            u32 line = LineIndexFromIndex(layout, state->Cursor);

            if (!state->DesiredXValid)
            {
                Caret caret = CaretFromIndex(layout, state->Cursor);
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

                state->Cursor = IndexFromLineX(layout, (u32)target, state->DesiredX);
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

            u32 line = LineIndexFromIndex(lines.Layout, state->Cursor);
            state->Cursor = direction > 0 ? LineEnd(lines.Layout, line) : LineStart(lines.Layout, line);
        }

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

        Renderer::TextAlign LineAlign(bool multiline) { return multiline ? Renderer::TextAlign::TopLeft : Renderer::TextAlign::MiddleLeft; }

        void FillRangeBands(const Frame& frame, const Rect32& content, u32 firstLine, u32 lastLine, u32 rangeStart, u32 rangeEnd,
            Color color, const PreparedLines* prepared)
        {
            const Layout* layout = frame.Layout;

            for (u32 i = firstLine; i < lastLine; i++)
            {
                const Line& line = layout->Lines[i];
                u32 lineEnd = line.Start + line.Length;
                u32 start = max(rangeStart, line.Start);
                u32 end = min(rangeEnd, lineEnd);
                if (end < start) continue;

                ShapedRange shaped = {};
                if (!GetShapedRange(layout, i, prepared, &shaped)) continue;
                const f32 startX = XFromIndex(shaped, start - line.Start);
                const f32 endX = XFromIndex(shaped, end - line.Start);

                Rect32 band = LineRect(content, i, frame.ScrollLine, layout->LineHeight, frame.Multiline);
                band.Left = content.Left + (i32)min(startX, endX);
                band.Right = content.Left + (i32)max(startX, endX);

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

        void ProcessMouseInput(State* edit, const ElementResult& result, Element* element, const Layout* layout,
            const Rect32& content, f32 scrollX, u32 scrollLine, f32 scrollOffsetY, bool selectLineOnTripleClick)
        {
            if (!layout) return;
            const auto hitTest = [&]() -> u32
            {
                const Point32 mouse = GetMousePositionInScrollSpace(element);
                const f32 relativeX = max((f32)(mouse.X - content.Left) + scrollX, 0.0f);
                const f32 relativeY = (f32)(mouse.Y - content.Top) + scrollOffsetY;
                if (layout->LineCount == 0 || layout->LineHeight <= 0.0f) return 0;
                i64 line = (i64)scrollLine + (i64)floorf(relativeY / layout->LineHeight);
                line = max((i64)0, min(line, (i64)layout->LineCount - 1));
                return IndexFromLineX(layout, (u32)line, relativeX);
            };
            if (result.MouseTripleClicked(::Input::PointerButton::Left))
            {
                if (selectLineOnTripleClick)
                {
                    const u32 line = LineIndexFromIndex(layout, hitTest());
                    SetSelection(edit, LineEnd(layout, line), LineStart(layout, line));
                }
                else SelectAll(edit);
            }
            else if (result.MouseDoubleClicked(::Input::PointerButton::Left))
                SelectWordAt(edit, hitTest());
            else if (result.Flags & LeftPressed)
                PlaceCursor(edit, hitTest(), (result.Modifiers & ::Input::Modifier::Shift) != 0);

            if ((result.Flags & LeftDragging) && !(result.Flags & LeftPressed))
                PlaceCursor(edit, hitTest(), true);
        }
    }

    u32 GetCursor(const State* state) { return state ? state->Cursor : 0; }
    u32 GetMark(const State* state) { return state ? state->Mark : 0; }

    void SetSelection(State* state, u32 cursor, u32 mark)
    {
        if (!state) return;
        EnsureContent(state);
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
        EnsureContent(state);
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
        EnsureContent(state);
        u32 length = state->Buffer.Data->Length;
        if (state->Cursor > length) state->Cursor = length;
        if (state->Mark > length) state->Mark = length;
    }

    bool ProcessKeyboard(State* state, const ElementResult& result, const LineContext& lines, SArena* scratch, bool insertLineBreak)
    {
        S_FAIL_IF(!state);
        S_FAIL_IF(!scratch);

        if (!state->Configuration.Editable) return false;
        EnsureContent(state);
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
                        state->Cursor = StepCharacter(state, lines.Layout, state->Cursor, dx > 0);
                    }
                    break;
                }
                case Input::Unit::Word:
                {
                    if (masked) state->Cursor = dx > 0 ? length : 0;
                    else state->Cursor = dx > 0 ? FindWordBoundaryRight(buffer.Data->Base, length, state->Cursor, multiline)
                                                : FindWordBoundaryLeft(buffer.Data->Base, length, state->Cursor, multiline);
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
                                      : StepCharacter(state, lines.Layout, state->Cursor, true);
                        changed = ReplaceRange(state, state->Cursor, end, nullptr, 0, false, scratch) || changed;
                    }
                    else if (dx < 0 && state->Cursor > 0)
                    {
                        u32 start = edit.DeltaUnit == Input::Unit::Word
                                        ? (masked ? 0 : FindWordBoundaryLeft(buffer.Data->Base, length, state->Cursor, multiline))
                                        : StepCharacter(state, lines.Layout, state->Cursor, false);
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
                    UI::Clipboard::SetText(buffer.Data->Base + start, end - start);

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
                SChar* clipboardText = UI::Clipboard::GetText(scratch, &clipboardLength);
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

    Rect32 LineRect(const Rect32& content, u32 lineIndex, u32 baseLine, f32 lineHeight, bool multiline)
    {
        if (!multiline) return content;
        Rect32 rect = content;
        rect.Top = content.Top + (i32)((f32)((i64)lineIndex - (i64)baseLine) * lineHeight);
        rect.Bottom = rect.Top + (i32)ceilf(lineHeight);
        return rect;
    }

    void VisibleLineRange(const Layout* layout, const Rect32& content, u32 scrollLine, f32 scrollOffsetY, bool multiline,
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
        const Layout* layout = frame.Layout;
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
        SArenaScope scratch = SArena_Scratch();
        PreparedLines prepared = {};
        PrepareLines(layout, firstLine, lastLine, &prepared, scratch);

        if (frame.Focused && hasText && hasSelection)
        {
            FillRangeBands(frame, content, firstLine, lastLine, min(frame.Cursor, frame.Mark), max(frame.Cursor, frame.Mark),
                palette.Selection, &prepared);
        }

        if (hasText)
        {
            for (u32 i = firstLine; i < lastLine; i++)
            {
                const Line& line = layout->Lines[i];
                if (line.Length == 0) continue;

                ShapedRange range = {};
                if (GetShapedRange(layout, i, &prepared, &range))
                {
                    Draw(range,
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
            Caret caret = CaretFromIndex(layout, frame.Cursor, &prepared);
            Rect32 caretLine = LineRect(content, caret.LineIndex, frame.ScrollLine, layout->LineHeight, frame.Multiline);
            i32 caretX = content.Left + (i32)caret.X;

            const u64 nowUs = UI::GetFrameTimeUs();
            const u64 sinceLastUs = nowUs - frame.LastActivityTimeUs;
            const bool caretVisible = ((sinceLastUs / c_caretBlinkUs) % 2) == 0;
            if (caretVisible)
            {
                Renderer::FillRect({ caretX, caretLine.Top, caretX + 1, caretLine.Bottom }, palette.Caret);
            }

            UI::RequestFrameAfter(c_caretBlinkUs - (sinceLastUs % c_caretBlinkUs));
        }
        ReleasePreparedLines(&prepared);
        if (translated) Renderer::PopMatrix();
        Renderer::PopClipRect();
    }

    bool SubmitSurfaces(const Config& config, u16 modifiers)
    {
        return !config.Multiline || !config.Editable || config.ReadOnly
            || (modifiers & (::Input::Modifier::Control | ::Input::Modifier::Super));
    }

    bool IsEditorActive(ElementID identity)
    {
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        return focus.TargetID == identity && focus.State == KeyboardFocusState::Active;
    }

    Palette PaletteFor(Color text)
    {
        return { text, Theme::GetColor(Theme::ColorToken::TextMuted),
            Theme::GetColor(Theme::ColorToken::Selection), Theme::GetColor(Theme::ColorToken::Text) };
    }

    void CaptureCaret(SArena* arena, Json::Value* value, const Frame& frame)
    {
        const bool selection = frame.Cursor != frame.Mark;
        Json::ObjectSet(arena, value, S("caret"), Json::MakeNumber(frame.Cursor));
        Json::ObjectSet(arena, value, S("selectionStart"), selection ? Json::MakeNumber(min(frame.Cursor, frame.Mark)) : Json::MakeNull());
        Json::ObjectSet(arena, value, S("selectionEnd"), selection ? Json::MakeNumber(max(frame.Cursor, frame.Mark)) : Json::MakeNull());
    }

    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth)
    {
        if (viewportWidth <= 0.0f || contentWidth <= viewportWidth) return 0.0f;
        const f32 margin = min(viewportWidth * 0.1f, 20.0f);
        if (caretX - scrollX < margin) scrollX = caretX - margin;
        if (caretX - scrollX > viewportWidth - margin) scrollX = caretX - viewportWidth + margin;
        return max(0.0f, min(scrollX, contentWidth - viewportWidth));
    }

    void BeginEditFrame(EditSession* session)
    {
        const u32 frame = GetCurrentFrame();
        if (session->LastFrameBuilt + 1 < frame)
        {
            session->AutoFocusApplied = false;
            session->WasKeyboardActive = false;
        }
        session->LastFrameBuilt = frame;
    }

    void RequestEditFocus(EditSession* session, bool selectAll)
    {
        session->FocusRequested = true;
        session->FocusSelectAll = selectAll;
    }

    bool ApplyFocusRequests(EditSession* session, State* edit, ElementID target, bool autoFocus)
    {
        const bool requested = session->FocusRequested;
        if (requested)
        {
            SetKeyboardFocus(target, KeyboardFocusState::Active);
            const u32 length = GetText(edit).Data->Length;
            SetSelection(edit, length, session->FocusSelectAll ? 0 : length);
            session->LastActivityTimeUs = UI::GetFrameTimeUs();
            session->FocusRequested = false;
            session->FocusSelectAll = false;
        }
        if (autoFocus && !session->AutoFocusApplied)
        {
            SetKeyboardFocus(target, KeyboardFocusState::Active);
            session->AutoFocusApplied = true;
        }
        return requested;
    }

    EditOutcome ProcessEditInput(EditSession* session, State* edit, const ElementResult& result, const EditView& view)
    {
        const u64 now = UI::GetFrameTimeUs();
        if (result.Flags & (LeftPressed | KeyboardPressed))
        {
            SetKeyboardFocus(view.FocusTarget, KeyboardFocusState::Active);
            session->LastActivityTimeUs = now;
        }

        const u32 previousCursor = GetCursor(edit);
        const u32 previousMark = GetMark(edit);
        EditOutcome outcome = {};

        if (result.Flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked))
        {
            ProcessMouseInput(edit, result, view.TextElement, view.Layout, view.TextRect, view.ScrollX, view.ScrollLine, view.ScrollOffsetY,
                view.SelectLineOnTripleClick);
        }

        if (result.IsKeyboardActive())
        {
            LineContext lines = {};
            lines.Layout = view.Layout;
            lines.ViewportHeight = view.ViewportHeight;
            const bool insertLineBreak = result.Submitted && !SubmitSurfaces(GetConfig(edit), result.SubmitModifiers);
            outcome.Changed = ProcessKeyboard(edit, result, lines, GetArena(), insertLineBreak);
        }

        outcome.CaretMoved = outcome.Changed || GetCursor(edit) != previousCursor || GetMark(edit) != previousMark;
        const bool active = IsEditorActive(view.FocusTarget);
        if (outcome.CaretMoved || !SString_IsEmpty(result.Text) || (active && !session->WasKeyboardActive))
        {
            session->LastActivityTimeUs = now;
        }
        session->WasKeyboardActive = active;
        return outcome;
    }
}
