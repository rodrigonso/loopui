#include "loopui/pch.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/internal/arena_cache.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/theme.h"
#include "loopui/core/emoji_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/renderer/renderer.h"
#include "loopui/platform/input/input.h"
#include "loopui/runtime/clipboard.h"

#include <float.h>

namespace UI::TextCore
{
    namespace
    {
        struct Boundary { u32 Position = 0; u32 LogicalCluster = 0; };
        struct Bounds { f32 Left = 0.0f; f32 Right = 0.0f; };
        struct RunStorage
        {
            SArena* Arena = nullptr;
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
        struct WrapMetrics
        {
            WrapUnit* WrapUnits = nullptr;
            u8* WrapFlags = nullptr;
            u32 WrapUnitCount = 0;
            f32 InitialCaret = 0.0f;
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
        PreparedRange* Whole = nullptr;
        WrapMetrics Wrap = {};
        size_t RetainedBytes = 0;
        u8 HasWholeMetrics : 1 = false;
        u8 HasWrapMetrics : 1 = false;
        u8 HasBreakOpportunity : 1 = false;
        u8 HasTrailingSpace : 1 = false;
        u32 TrailingStart = UINT32_MAX;
    };

    struct CachedLayout
    {
        Layout Value = {};
        f32 WrapWidth = 0.0f;
        CachedLayout* NextHashMatch = nullptr;
        u32 LastUsed = 0;
        size_t Bytes = 0;
    };

    struct Paragraph
    {
        u32 Start = 0;
        u32 Length = 0;
    };

    struct ParagraphShape
    {
        Run* Retained = nullptr;
        const WrapMetrics* Reflow = nullptr;
        f32 NaturalWidth = -1.0f;
    };

    struct ParagraphCache
    {
        StyleProvider Styles = {};
        SArray<ParagraphShape> Entries = {};
        SArray<ParagraphBox> Boxes = {};
        SArena* Storage = nullptr;
        size_t RetainedBytes = 0;
        u32* Indices = nullptr;
        u32 Count = 0;

        bool IsEditor() const { return Indices != nullptr; }
        ParagraphShape& operator[](u32 i) { return Entries.Data[i]; }
        const ParagraphShape& operator[](u32 i) const { return Entries.Data[i]; }
    };

    struct RunCache
    {
        Internal::ArenaCache<Run> Cache = {};
        RunStorage* RetainedStorage = nullptr;
        u32 RunGeneration = 0;
        u32 RunFontGeneration = 0;
    };

    struct DirtyRange
    {
        u32 First;
        u32 End;
        u32 PreviousCount;
    };

    struct FlowCache
    {
        SArray<Line> Lines = {};
        SArray<u32> RowTops = {};
        Layout* Current = nullptr;
        DirtyRange Dirty[8] = {};
        u32 DirtyCount = 0;
        f32 WrapWidth = 0.0f;
        f32 LineHeightOverride = 0.0f;
        u32 MetricsGeneration = 0;
        u32 FontGeneration = 0;
        u64 SpansHash = 0;
    };

    struct EditHistory
    {
        UndoRecord* Records = nullptr;
        SArena* Arena = nullptr;
        size_t UndoBudgetBytes = DocumentUndoBudget;
        u32 RecordCount = 0;
        u32 RecordPosition = 0;
    };

    struct EditLog
    {
        static constexpr u32 Capacity = 64;
        TextEditDelta Records[Capacity] = {};
        u32 Count = 0;

        void Record(const TextEditDelta& edit)
        {
            Records[edit.Revision % Capacity] = edit;
            if (Count < Capacity) ++Count;
        }
    };

    struct Document
    {
        u64 Revision = 0;
        SArena* ContentArena = nullptr;
        SString Buffer = {};
        SArray<Paragraph> Paragraphs = {};
        u32 IndexedRevision = 0;
        EditLog* Edits = nullptr;
        EditHistory History = {};
    };

    struct State
    {
        Config Configuration = {};
        Document Doc = {};
        StyleProvider Styles = {};
        FlowCache Flow = {};
        Selection Sel = {};
        u32 PaintedFrame = 0;
    };

    namespace
    {
        namespace Flow
        {
            void ReleaseLayoutStorage(FlowCache& flow);
            void ClearCachedLayouts();
            void TrimCachedLayouts();
        }

        namespace Shaping
        {
            void EndLabelFrame();
            void ShutdownLabels();

            struct LayoutCache
            {
                Internal::ArenaCache<CachedLayout> Cache = {};
                u32 Generation = 0;
                u32 FontGeneration = 0;
            };

            constexpr Bounds c_emptyBounds = { FLT_MAX, -FLT_MAX };
            constexpr u32 c_storagePoolCapacity = 32;
            constexpr size_t c_pooledStorageCommitBytes = 64u * 1024u;

            constexpr size_t c_pooledStorageReserve = 1u << 20;

            constexpr size_t c_storageBytesPerUnit = 256;
            constexpr size_t c_storageSlackBytes = 64u * 1024u;
            SArena* g_storagePool[c_storagePoolCapacity] = {};
            u32 g_storagePoolCount = 0;

            constexpr Internal::ArenaCacheConfig c_labelRunCacheConfig = {
                .Name = "label runs",
                .ReserveBytes = 4ULL << 30,
                .BudgetBytes = 4u * 1024u * 1024u,
                .GarbageFloor = 1024u * 1024u,
                .MaxAge = 120,
                .PressureMaxAge = 1,
                .InitialCapacity = 16,
            };

            constexpr Internal::ArenaCacheConfig c_layoutCacheConfig = {
                .Name = "cached text layouts",
                .ReserveBytes = 256ull * 1024ull * 1024ull,
                .BudgetBytes = 4u * 1024u * 1024u,
                .GarbageFloor = 512u * 1024u,
                .MaxAge = 120,
                .PressureMaxAge = 1,
                .InitialCapacity = 64,
            };

            constexpr size_t c_frameTextRetainBytes = 256u * 1024u;
            constexpr size_t c_frameTextTrimBytes = 1024u * 1024u;

            SArena* g_frameTextArena = nullptr;
            SArray<Run*> g_frameRuns = {};

            RunCache g_labelRuns = {};
            bool g_labelsInitialized = false;
            u32 g_labelCheckedMetricsGen = 0;
            u32 g_labelCheckedFontGen = 0;
            LayoutCache g_layoutCache = {};

            bool g_textCleanupRegistered = false;

            void EnsureTextCleanup()
            {
                if (g_textCleanupRegistered) return;
                UI::Internal::RegisterTextCleanup(EndLabelFrame, ShutdownLabels);
                g_textCleanupRegistered = true;
            }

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
                const size_t units = (size_t)request.Length + request.SpanCount;
                return c_storageSlackBytes + units * c_storageBytesPerUnit;
            }

            RunStorage* MakeStorage(size_t reserve, const char* name = "text run")
            {
                CheckThread();
                const bool standard = reserve <= c_pooledStorageReserve;
                SArena* arena = standard && g_storagePoolCount
                    ? g_storagePool[--g_storagePoolCount]
                    : SArena_Create({ .Name = name, .Reserve = standard ? c_pooledStorageReserve : reserve });
                RunStorage* storage = SArena_Push<RunStorage>(arena);
                storage->Arena = arena;
                return storage;
            }

            void ReleaseStorage(RunStorage* storage)
            {
                if (!storage) return;
                CheckThread();
                if (--storage->References) return;
                SArena* arena = storage->Arena;
                if (g_storagePoolCount < c_storagePoolCapacity && arena->Reserved == c_pooledStorageReserve)
                {
                    SArena_Reset(arena);
                    SArena_Trim(arena, c_pooledStorageCommitBytes);
                    g_storagePool[g_storagePoolCount++] = arena;
                    return;
                }
                SArena_Release(arena);
            }

            void ReleaseStoragePool()
            {
                while (g_storagePoolCount)
                {
                    SArena_Release(g_storagePool[--g_storagePoolCount]);
                    g_storagePool[g_storagePoolCount] = nullptr;
                }
            }

            bool IsSpaceOrTab(u32 ch) { return ch == u' ' || ch == u'\t'; }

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
                SChar* copy = SArena_PushArrayRaw<SChar>(arena, length + 1);
                if (length) memcpy(copy, text, length * sizeof(SChar));
                copy[length] = 0;
                return copy;
            }

            void BuildIndex(Run* run)
            {
                if (run->BoundaryCount) return;
                SArena* arena = run->Storage->Arena;
                const size_t before = arena->Used;
                auto& shaped = run->Shaped;
                if (shaped.ClusterCount && !shaped.LogicalClusters)
                {
                    shaped.LogicalClusters = SArena_PushArrayRaw<u32>(arena, shaped.ClusterCount);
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

                run->Boundaries = SArena_PushArrayRaw<Boundary>(arena, (size_t)run->Request.Length + 1);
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
                    run->RangeTree = SArena_PushArrayRaw<Bounds>(arena, (size_t)count * 2);
                    for (u32 i = 0; i < count; i++)
                    {
                        const auto& cluster = shaped.Clusters[shaped.LogicalClusters[i]];
                        run->RangeTree[count + i] = { cluster.X, cluster.X + cluster.Advance };
                    }
                    for (u32 i = count; --i > 0;)
                        run->RangeTree[i] = Unite(run->RangeTree[i * 2], run->RangeTree[i * 2 + 1]);
                }
                run->Bytes += arena->Used - before;
            }

            void EnsureIndex(const Run& run)
            {
                if (!run.BoundaryCount) BuildIndex(const_cast<Run*>(&run));
            }

            Run* MakeRun(const Renderer::Text::ShapeRequest& request, RunStorage* storage = nullptr,
                Renderer::Text::ShapeCacheMode mode = Renderer::Text::ShapeCacheMode::Shared)
            {
                if ((!request.Text && request.Length) || (!request.Spans && request.SpanCount))
                {
                    Log::Error("TextCore: invalid shape request");
                    return nullptr;
                }
                if (!storage) storage = MakeStorage(StorageBytesFor(request));
                storage->References++;
                SArena* arena = storage->Arena;
                const SArenaTemp start = SArena_BeginTemp(arena);
                Run* owner = SArena_Push<Run>(arena);
                Run& run = *owner;
                run.References = 1;
                run.Storage = storage;
                run.Request = request;
                run.Request.Text = CopyText(arena, request.Text, request.Length);
                run.Request.Font = request.Font.Sanitized();
                if (request.SpanCount)
                {
                    auto* spans = SArena_PushArrayRaw<Renderer::Text::StyleSpan>(arena, request.SpanCount);
                    for (u32 i = 0; i < request.SpanCount; i++)
                    {
                        spans[i] = request.Spans[i];
                        spans[i].Start = min(spans[i].Start, request.Length);
                        spans[i].Length = min(spans[i].Length, request.Length - spans[i].Start);
                        spans[i].Font = spans[i].Font.Sanitized();
                    }
                    run.Request.Spans = spans;
                }
                else run.Request.Spans = nullptr;
                if (!Renderer::Text::ShapeOwned(run.Request, arena, &run.Shaped, mode))
                {
                    Log::Error("TextCore: shaping failed (%u UTF16 units)", request.Length);
                    Renderer::Text::Release(&run.Shaped);
                    SArena_EndTemp(start);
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
                        run->VisualClusters = SArena_PushArrayRaw<u32>(run->Storage->Arena, run->Shaped.ClusterCount);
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

            void DrawNative(const ShapedRange& range, Rect32 rect, Color color, Renderer::TextAlign align, Renderer::TextOverflow overflow,
                u8 decorations, const Renderer::Text::PaintSpan* paints, u32 paintCount, Opt<Color> decorationColor = {},
                f32 decorationThickness = 0.0f)
            {
                Run* run = range.Text;
                Renderer::Text::DrawRange(&run->Shaped, run->Request.Text, range.Start, range.Length, rect, color, align, overflow,
                    range.VisualClusters, range.VisualClusterCount, decorations, paints, paintCount, decorationColor, decorationThickness);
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

            PreparedRange* CopyRange(Run* run, u32 start, u32 length, SArena* arena)
            {
                const ShapedRange view = PrepareGeometry(run, start, length);
                const size_t indexBytes = (size_t)view.VisualClusterCount * sizeof(u32);
                PreparedRange* prepared = (PreparedRange*)SArena_AllocRaw(arena, sizeof(PreparedRange) + indexBytes, alignof(PreparedRange));
                prepared->View = view;
                if (indexBytes)
                {
                    u32* indices = (u32*)(prepared + 1);
                    memcpy(indices, view.VisualClusters, indexBytes);
                    prepared->View.VisualClusters = indices;
                }
                return prepared;
            }

            u64 HashSpans(const Renderer::Text::StyleSpan* spans, u32 spanCount, u32 maxLength = UINT32_MAX)
            {
                u64 hash = 14695981039346656037ull;
                const auto add = [&hash](u32 value) { hash = (hash ^ value) * 1099511628211ull; };
                add(spanCount);
                for (u32 i = 0; spans && i < spanCount; i++)
                {
                    const auto& span = spans[i];
                    const u32 start = min(span.Start, maxLength);
                    add(start);
                    add(min(span.Length, maxLength - start));
                    hash = Renderer::Text::HashFontSpec(span.Font, hash);
                }
                return hash;
            }

            u64 HashTextSpec(const SChar* text, u32 length, const Renderer::FontSpec& font,
                const Renderer::Text::StyleSpan* spans, u32 spanCount)
            {
                u64 hash = 14695981039346656037ull;
                const auto add = [&hash](u32 value) { hash = (hash ^ value) * 1099511628211ull; };
                for (u32 i = 0; i < length; i++) add((u16)text[i]);
                add(length);
                hash = Renderer::Text::HashFontSpec(font, hash);
                if (spanCount)
                {
                    const u64 sh = HashSpans(spans, spanCount, length);
                    add((u32)sh);
                    add((u32)(sh >> 32));
                }
                return hash;
            }

            bool SameTextSpec(const SChar* textA, u32 lenA, const Renderer::FontSpec& fontA,
                const Renderer::Text::StyleSpan* spansA, u32 spanCountA, const SChar* textB, u32 lenB, const Renderer::FontSpec& fontB,
                const Renderer::Text::StyleSpan* spansB, u32 spanCountB)
            {
                if (lenA != lenB || fontA != fontB || spanCountA != spanCountB) return false;
                if (lenA && textA != textB && memcmp(textA, textB, (size_t)lenA * sizeof(SChar)) != 0) return false;
                for (u32 i = 0; i < spanCountA; i++)
                {
                    const auto& x = spansA[i];
                    const auto& y = spansB[i];
                    const u32 start = min(y.Start, lenB);
                    if (x.Start != start || x.Length != min(y.Length, lenB - start) || x.Font != y.Font) return false;
                }
                return true;
            }

            u64 RequestHash(const Renderer::Text::ShapeRequest& r)
            {
                return HashTextSpec(r.Text, r.Length, r.Font, r.Spans, r.SpanCount);
            }

            bool SameRequest(const Renderer::Text::ShapeRequest& a, const Renderer::Text::ShapeRequest& b)
            {
                return SameTextSpec(a.Text, a.Length, a.Font, a.Spans, a.SpanCount,
                    b.Text, b.Length, b.Font, b.Spans, b.SpanCount);
            }
        }
    }

    f32 Measure(const Run& run, u32 start, u32 length)
    {
        if (start == 0 && length >= run.Request.Length) return max(0.0f, run.Shaped.Width);
        Shaping::EnsureIndex(run);
        if (!run.BoundaryCount) return 0.0f;
        const Bounds bounds = Shaping::RangeBounds(run, Shaping::Normalize(run, start, length));
        return max(0.0f, bounds.Right - bounds.Left);
    }

    const SChar* RunText(const Run& run) { return run.Request.Text; }

    u32 RunLength(const Run& run) { return run.Request.Length; }

    namespace
    {
        namespace Shaping
        {
            struct EllipsisLayout
            {
                ShapedRange Prefix = {};
                ShapedRange Marker = {};
                Rect32 PrefixRect = {};
                Rect32 MarkerRect = {};
                Renderer::TextAlign LeftAlign = Renderer::TextAlign::MiddleLeft;
                bool Ellipsized = false;
            };

            bool ResolveEllipsisLayout(const ShapedRange& range, Rect32 rect, Renderer::TextAlign align, Renderer::TextOverflow overflow,
                bool forceEllipsis, EllipsisLayout* out)
            {
                *out = {};
                if (!range.Text || (!range.Length && !forceEllipsis)) return false;
                Run* run = range.Text;
                const f32 available = (f32)max(0, rect.Right - rect.Left);
                const bool needsEllipsis = overflow == Renderer::TextOverflow::Ellipsis && (forceEllipsis || range.Width > available + 0.01f);
                if (!needsEllipsis) return false;
                if (!run->Ellipsis)
                {
                    Log::Error("TextCore: ellipsis must be prepared before drawing");
                    return false;
                }

                Run* marker = run->Ellipsis;
                const ShapedRange markerRange = PrepareGeometry(marker, 0, marker->Request.Length);
                const i32 markerWidth = (i32)ceilf(markerRange.Width);
                u32 end = range.Length ? Fit(*run, range.Start, range.Length, max(0.0f, available - (f32)markerWidth)) : range.Start;
                if (forceEllipsis)
                {
                    while (end > range.Start && IsSpaceOrTab(run->Request.Text[end - 1]))
                        end--;
                }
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
                Renderer::TextAlign leftAlign = align;
                switch (align)
                {
                case Renderer::TextAlign::TopCenter:
                case Renderer::TextAlign::TopRight: leftAlign = Renderer::TextAlign::TopLeft; break;
                case Renderer::TextAlign::BottomCenter:
                case Renderer::TextAlign::BottomRight: leftAlign = Renderer::TextAlign::BottomLeft; break;
                case Renderer::TextAlign::Center:
                case Renderer::TextAlign::MiddleRight: leftAlign = Renderer::TextAlign::MiddleLeft; break;
                default: break;
                }
                bool rtl = false;
                if (range.Length > 0)
                {
                    const u32 logical = run->Boundaries[BoundaryIndex(*run, range.Start)].LogicalCluster;
                    rtl = logical < run->Shaped.ClusterCount
                        && (run->Shaped.Clusters[run->Shaped.LogicalClusters[logical]].BidiLevel & 1);
                }
                Rect32 prefixRect = rect;
                Rect32 markerRect = rect;
                prefixRect.Left = left + (rtl ? markerWidth : 0);
                prefixRect.Right = min(rect.Right, prefixRect.Left + prefixWidth);
                markerRect.Left = rtl ? left : prefixRect.Right;
                markerRect.Right = min(rect.Right, markerRect.Left + markerWidth);

                out->Prefix = prefix;
                out->Marker = markerRange;
                out->PrefixRect = prefixRect;
                out->MarkerRect = markerRect;
                out->LeftAlign = leftAlign;
                out->Ellipsized = true;
                return true;
            }

            void DrawShaped(const ShapedRange& range, Rect32 rect, Color color, Renderer::TextAlign align, Renderer::TextOverflow overflow,
                u8 decorations, const Renderer::Text::PaintSpan* paints = nullptr, u32 paintCount = 0, bool forceEllipsis = false,
                Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f)
            {
                if (!range.Text || (!range.Length && !forceEllipsis)
                    || !Renderer::Text::HasVisiblePaint(color, decorations, decorationColor, paintCount)) return;
                EllipsisLayout el = {};
                if (!ResolveEllipsisLayout(range, rect, align, overflow, forceEllipsis, &el))
                {
                    if (overflow == Renderer::TextOverflow::Ellipsis && (forceEllipsis || range.Width > (f32)max(0, rect.Right - rect.Left) + 0.01f))
                        return;
                    DrawNative(range, rect, color, align,
                        overflow == Renderer::TextOverflow::Ellipsis ? Renderer::TextOverflow::Hidden : overflow, decorations, paints, paintCount,
                        decorationColor, decorationThickness);
                    return;
                }

                Color markerColor = color;
                u8 markerDecorations = decorations;
                Opt<Color> markerDecoColor = decorationColor;
                f32 markerDecoThickness = decorationThickness;
                const u32 end = el.Prefix.Start + el.Prefix.Length;
                if (end > range.Start)
                {
                    const u32 last = end - 1;
                    for (u32 i = 0; i < paintCount; i++)
                    {
                        if (last < paints[i].Start || last - paints[i].Start >= paints[i].Length) continue;
                        markerColor = paints[i].TextColor.Or(color);
                        markerDecorations = paints[i].Decorations.Or(decorations);
                        if (paints[i].DecorationColor) markerDecoColor = paints[i].DecorationColor;
                        if (paints[i].DecorationThickness > 0.0f) markerDecoThickness = paints[i].DecorationThickness;
                    }
                }
                if (el.Prefix.Length)
                {
                    DrawNative(el.Prefix, el.PrefixRect, color, el.LeftAlign, Renderer::TextOverflow::Hidden, decorations, paints, paintCount,
                        decorationColor, decorationThickness);
                }
                DrawNative(el.Marker, el.MarkerRect, markerColor, el.LeftAlign, Renderer::TextOverflow::Hidden, markerDecorations, nullptr, 0,
                    markerDecoColor, markerDecoThickness);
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

            void ClearRuns(RunCache* cache)
            {
                if (!cache) return;
                Internal::ArenaCache_ClearEntries(&cache->Cache, [](Run* run) { ReleaseRun(run); });
                ReleaseStorage(cache->RetainedStorage);
                cache->RetainedStorage = nullptr;
            }

            Run* RetainRun(RunCache* cache, const Renderer::Text::ShapeRequest& request)
            {
                if (!cache || (!request.Text && request.Length) || (!request.Spans && request.SpanCount))
                {
                    Log::Error("TextCore: invalid retained text request");
                    return nullptr;
                }
                const u32 generation = Renderer::GetFontMetricsGeneration();
                const u32 fontGeneration = Renderer::GetDefaultFontGeneration();
                if (cache->RunGeneration != generation || cache->RunFontGeneration != fontGeneration) ClearRuns(cache);
                cache->RunGeneration = generation;
                cache->RunFontGeneration = fontGeneration;
                if (!cache->RetainedStorage)
                {
                    cache->RetainedStorage = MakeStorage(c_labelRunCacheConfig.ReserveBytes, c_labelRunCacheConfig.Name);
                    cache->RetainedStorage->References = 1;
                    cache->Cache.Table = SSparseSet_MakeInArena<Run*>(cache->RetainedStorage->Arena, c_labelRunCacheConfig.InitialCapacity);
                }
                const u64 hash = RequestHash(request);
                if (Run* existing = Internal::ArenaCache_Find(&cache->Cache, hash, [&](const Run& c) { return SameRequest(c.Request, request); }))
                {
                    Internal::ArenaCache_Touch(&cache->Cache, existing);
                    return existing;
                }
                Run* run = MakeRun(request, cache->RetainedStorage);
                if (!run) return nullptr;
                if (!Internal::ArenaCache_Insert(&cache->Cache, hash, run))
                {
                    ReleaseRun(run);
                    Log::Error("TextCore: could not index retained text");
                    return nullptr;
                }
                return run;
            }

            void TouchRun(RunCache* cache, Run* run)
            {
                if (cache) Internal::ArenaCache_Touch(&cache->Cache, run);
            }

            void TrimLabelRuns(RunCache* cache)
            {
                if (!cache) return;
                RunStorage* storage = cache->RetainedStorage;
                Internal::ArenaCache_Trim(&cache->Cache, storage ? storage->Arena : nullptr, sizeof(RunStorage), c_labelRunCacheConfig,
                    [](Run* run) { ReleaseRun(run); },
                    [](const Run* run) { return run->Bytes + (run->Ellipsis ? run->Ellipsis->Bytes : 0); },
                    [cache] { ClearRuns(cache); });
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
                g_frameRuns = SArray_Make<Run*>(g_frameTextArena);
            }

            RunCache* Labels()
            {
                CheckThread();
                EnsureTextCleanup();
                if (!g_labelsInitialized)
                {
                    g_labelRuns = {};
                    g_labelRuns.Cache.ClearEpoch = 1;
                    g_labelsInitialized = true;
                }
                const u32 metricsGen = Renderer::GetFontMetricsGeneration();
                const u32 fontGen = Renderer::GetDefaultFontGeneration();
                if (g_labelCheckedMetricsGen != metricsGen || g_labelCheckedFontGen != fontGen)
                {
                    g_labelCheckedMetricsGen = metricsGen;
                    g_labelCheckedFontGen = fontGen;
                    if (g_layoutCache.Cache.OwnedArena && (g_layoutCache.Generation != metricsGen || g_layoutCache.FontGeneration != fontGen))
                    {
                        Flow::ClearCachedLayouts();
                    }
                    if (g_labelRuns.RetainedStorage && (g_labelRuns.RunGeneration != metricsGen || g_labelRuns.RunFontGeneration != fontGen))
                    {
                        ClearRuns(&g_labelRuns);
                    }
                }
                return &g_labelRuns;
            }

            void EndLabelFrame()
            {
                if (!g_frameTextArena && !g_labelsInitialized && g_frameRuns.Count == 0 && !g_layoutCache.Cache.OwnedArena) return;
                CheckThread();
                for (u32 i = 0; i < g_frameRuns.Count; i++) ReleaseRun(g_frameRuns.Data[i]);
                g_frameRuns = {};
                Flow::TrimCachedLayouts();
                if (g_labelsInitialized) TrimLabelRuns(&g_labelRuns);
                SArena_Reset(g_frameTextArena);
            }

            void ShutdownLabels()
            {
                ForgetThread();
                EndLabelFrame();
                Flow::ClearCachedLayouts();
                if (g_labelsInitialized) ClearRuns(&g_labelRuns);
                g_labelRuns = {};
                g_labelsInitialized = false;
                g_labelCheckedMetricsGen = 0;
                g_labelCheckedFontGen = 0;
                SArena_Release(g_frameTextArena);
                g_frameTextArena = nullptr;
                g_textCleanupRegistered = false;
                ReleaseStoragePool();
                ForgetThread();
            }
        }
    }

    void Draw(const PreparedRange* range, Rect32 rect, Color color, Renderer::TextAlign align, Renderer::TextOverflow overflow,
        u8 decorations, Opt<Color> decorationColor, f32 decorationThickness)
    {
        if (range) Shaping::DrawShaped(range->View, rect, color, align, overflow, decorations, nullptr, 0, false, decorationColor, decorationThickness);
    }

    Run* AcquireLabelRun(const Renderer::Text::ShapeRequest& request, u32* outEpoch, LabelMetrics* outMetrics)
    {
        RunCache* labels = Shaping::Labels();
        Run* run = Shaping::RetainRun(labels, request);
        if (!run) return nullptr;
        if (!run->HasWholeMetrics)
        {
            run->WholeMetrics = Renderer::MeasureInlineFaceMetrics(request.Font);
            run->WholeMetrics.Natural.Width = run->WholeMetrics.LineBox.Width =
                (u16)min(ceilf(Measure(*run, 0, run->Request.Length)), (f32)UINT16_MAX);
            bool hasBreak = false;
            for (u32 i = 0; i < run->Request.Length; ++i)
            {
                const SChar ch = run->Request.Text[i];
                if (Shaping::IsSpaceOrTab(ch) || ch == u'-' || ch == u'/' || ch >= 0x2000)
                {
                    hasBreak = true;
                    break;
                }
            }
            run->HasBreakOpportunity = hasBreak;
            const SChar last = run->Request.Length ? run->Request.Text[run->Request.Length - 1] : 0;
            run->HasTrailingSpace = Shaping::IsSpaceOrTab(last);
            run->HasWholeMetrics = true;
        }
        if (outEpoch) *outEpoch = labels->Cache.ClearEpoch;
        if (outMetrics)
        {
            outMetrics->Face = run->WholeMetrics;
            outMetrics->HasBreakOpportunity = run->HasBreakOpportunity;
            outMetrics->HasTrailingSpace = run->HasTrailingSpace;
        }
        Shaping::AddRef(run);
        Shaping::EnsureFrameArrays();
        SArray_Push(&Shaping::g_frameRuns, run);
        return run;
    }

    bool TryReuseLabelRun(Run* run, u32 epoch, const SChar* text, u32 length, LabelMetrics* outMetrics)
    {
        if (!run) return false;
        RunCache* labels = Shaping::Labels();
        if (epoch != labels->Cache.ClearEpoch || !run->HasWholeMetrics || run->Request.Length != length
            || (length && memcmp(run->Request.Text, text, (size_t)length * sizeof(SChar)) != 0))
        {
            return false;
        }
        Shaping::TouchRun(labels, run);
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
        if (!run || !Shaping::EnsureOverflowMarker(run, overflow)) return nullptr;
        if (!run->Whole)
        {
            run->Whole = Shaping::CopyRange(run, 0, run->Request.Length, run->Storage->Arena);
            run->Bytes += sizeof(PreparedRange) + (size_t)run->Whole->View.VisualClusterCount * sizeof(u32);
        }
        return run->Whole;
    }

    namespace
    {
        namespace Content
        {
            UI::Internal::StatePool<EditLog> g_editLogs("UI::TextCore::EditLog");

            void DestroyState(State* state)
            {
                Flow::ReleaseLayoutStorage(state->Flow);
                Document& doc = state->Doc;
                SArray_ReleaseOwned(&doc.Paragraphs);
                SArena_Release(doc.ContentArena);
                SArena_Release(doc.History.Arena);
                if (doc.Edits) g_editLogs.Free(doc.Edits);
            }

            UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TextCore::State");

            struct RetiredLayout
            {
                SArray<Paragraph> Paragraphs;
                FlowCache Flow;
            };

            void ReleaseRetiredLayout(void* ctx)
            {
                RetiredLayout* retired = (RetiredLayout*)ctx;
                Flow::ReleaseLayoutStorage(retired->Flow);
                SArray_ReleaseOwned(&retired->Paragraphs);
            }

            RetiredLayout* RetireLiveLayoutAndContent(State* state)
            {
                Document& doc = state->Doc;
                RetiredLayout* retired = nullptr;
                if (doc.Paragraphs.Data || state->Flow.Current)
                {
                    retired = SArena_Push<RetiredLayout>(UI::GetArena());
                    retired->Paragraphs = doc.Paragraphs;
                    retired->Flow = state->Flow;
                    doc.Paragraphs = {};
                    state->Flow = {};
                    UI::Internal::DeferFrameCleanup(ReleaseRetiredLayout, retired);
                }
                if (doc.ContentArena) UI::Internal::DeferArenaRelease(doc.ContentArena);
                doc.ContentArena = nullptr;
                doc.Buffer = {};
                state->PaintedFrame = 0;
                return retired;
            }

            size_t ContentStorageBytes(u32 length)
            {
                return sizeof(SStringData) + ((size_t)length + 1) * sizeof(SChar);
            }

            void ClearHistory(EditHistory& history)
            {
                history.RecordCount = history.RecordPosition = 0;
                history.Records = nullptr;
                SArena_Reset(history.Arena);
            }

            bool ReserveForLoad(State* state, u32 length)
            {
                SString buffer = state->Doc.Buffer;
                SStringData* data = buffer.Data;
                if (length < data->Capacity) return true;
                const u32 headroom = min(length / 8, UINT32_MAX - length - 1);
                if (state->Configuration.DocumentEditor && SStringInternal::ResizeCapacity(data, length + 1 + headroom)) return true;
                return SString_Reserve(buffer, length + 1);
            }

            void TrimDocument(State* state)
            {
                SStringData* data = state->Doc.Buffer.Data;
                const u32 capacity = max(state->Configuration.InitialCapacity, data->Length + 1);
                if (capacity < data->Capacity / 4)
                    S_FAIL_IF(!SStringInternal::ResizeCapacity(data, capacity + capacity / 8));
            }

            void EnsureContent(State* state)
            {
                if (state->Doc.Buffer.Data) return;
                if (state->Configuration.Editable)
                {
                    state->Doc.ContentArena = SArena_Create({ .Name = "text content", .Reserve = state->Configuration.BufferReserve });
                    state->Doc.Buffer = SStringInternal::MakeGrowableIn(state->Doc.ContentArena, state->Configuration.InitialCapacity);
                }
                else
                {
                    state->Doc.ContentArena = SArena_Create({ .Name = "text content", .Reserve = ContentStorageBytes(0) });
                    state->Doc.Buffer = SString_MakeEmpty(state->Doc.ContentArena, 1);
                }
            }

            u32 CountLineBreaks(const SChar* text, u32 length)
            {
                u32 count = 0;
                for (u32 i = 0; i < length; i++)
                {
                    if (text[i] == u'\n') count++;
                }
                return count;
            }

            void InitializeParagraphs(const SChar* text, u32 length, Paragraph* paragraphs, u32 count)
            {
                u32 offset = 0;
                for (u32 i = 0; i < count; i++)
                {
                    u32 end = offset;
                    while (end < length && text[end] != u'\n') end++;

                    paragraphs[i] = { offset, end - offset };
                    offset = end + 1;
                }
            }

            template <typename T> void ReserveRows(SArray<T>* rows, u32 count, const char* name)
            {
                if (rows->Capacity >= count) return;
                const u32 capacity = max(count, max(16u, rows->Capacity * 2));
                const size_t bytes = (size_t)capacity * sizeof(T);
                if (!rows->Data || !SArena_Extend(rows->Arena, rows->Data, (size_t)rows->Capacity * sizeof(T), bytes))
                {
                    SArena* arena = SArena_Create({ .Name = name, .Reserve = bytes * 2 < 65536 ? 65536 : bytes * 2 });
                    SArray<T> next = SArray_Make<T>(arena, capacity);
                    next.OwnedArena = arena;
                    next.Count = rows->Count;
                    if (rows->Count) memcpy(next.Data, rows->Data, (size_t)rows->Count * sizeof(T));
                    SArray_ReleaseOwned(rows);
                    *rows = next;
                }
                rows->Capacity = capacity;
            }

            template <typename T> void SpliceRows(SArray<T>& rows, u32 oldEnd, u32 newEnd, const char* name)
            {
                const u32 trailing = rows.Count - oldEnd;
                ReserveRows(&rows, newEnd + trailing, name);
                if (oldEnd != newEnd && trailing)
                    memmove(rows.Data + newEnd, rows.Data + oldEnd, (size_t)trailing * sizeof(T));
                rows.Count = newEnd + trailing;
            }

            template <typename T> void TrimRows(SArray<T>& rows)
            {
                if (rows.Capacity > 1024 && rows.Count < rows.Capacity / 4)
                    SArray_ShrinkOwned(&rows, rows.Count * 2);
            }

            void EnsureParagraphs(State* state)
            {
                const SStringData& text = *state->Doc.Buffer.Data;
                auto& paragraphs = state->Doc.Paragraphs;
                if (paragraphs.Count)
                {
                    if (state->Doc.IndexedRevision == text.Revision) return;
                    Flow::ReleaseLayoutStorage(state->Flow);
                    SArray_ReleaseOwned(&paragraphs);
                }
                Perf::Count(Perf::Counter::TextIndexed, text.Length);
                const u32 count = CountLineBreaks(text.Base, text.Length) + 1;
                ReserveRows(&paragraphs, count, "text paragraphs");
                paragraphs.Count = count;
                InitializeParagraphs(text.Base, text.Length, paragraphs.Data, count);
                state->Doc.IndexedRevision = text.Revision;
            }

            template <typename T> u32 IndexAtOffset(const T* rows, u32 count, u32 offset)
            {
                u32 low = 0;
                u32 high = count;
                while (low + 1 < high)
                {
                    const u32 mid = low + (high - low) / 2;
                    if (rows[mid].Start > offset) high = mid;
                    else low = mid;
                }
                return low;
            }

            TextEditDelta UpdateParagraphs(Document& doc, u32 start, u32 end, const SChar* text, u32 length)
            {
                auto& paragraphs = doc.Paragraphs;
                const u32 first = IndexAtOffset(paragraphs.Data, paragraphs.Count, start);
                const u32 last = IndexAtOffset(paragraphs.Data, paragraphs.Count, end);
                const u32 added = CountLineBreaks(text, length);
                const u32 next = first + added + 1;
                const u32 tail = paragraphs.Data[last].Start + paragraphs.Data[last].Length - end;
                u32 offset = paragraphs.Data[first].Start;
                Perf::Count(Perf::Counter::TextIndexed, length);
                SpliceRows(paragraphs, last + 1, next, "text paragraphs");
                Paragraph* p = paragraphs.Data;
                u32 index = first;
                for (u32 i = 0; i < length && index < next - 1; ++i)
                {
                    if (text[i] != u'\n') continue;
                    p[index++] = { offset, start + i - offset };
                    offset = start + i + 1;
                }
                p[index] = { offset, start + length + tail - offset };
                if (length != end - start)
                    for (u32 i = next; i < paragraphs.Count; ++i) p[i].Start = p[i].Start - (end - start) + length;
                TrimRows(paragraphs);
                const TextEditDelta delta = { doc.Revision + 1, start, end - start, length, first, last - first, added };
                if (doc.Edits) doc.Edits->Record(delta);
                return delta;
            }
        }
    }

    State* MakeState(const Config& config)
    {
        State* state = Content::g_statePool.Alloc();
        if (config.DocumentEditor) state->Doc.Edits = Content::g_editLogs.Alloc();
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
        S_FAIL_IF(state->Doc.Buffer.Data && (bool)config.Editable != SString_IsGrowable(state->Doc.Buffer));
        S_FAIL_IF(config.DocumentEditor != (state->Doc.Edits != nullptr));
        state->Configuration = config;
        if (!state->Doc.History.Arena)
            state->Doc.History.UndoBudgetBytes = config.UndoBudgetBytes ? config.UndoBudgetBytes : 1;
    }

    Config GetConfig(const State* state) { return state ? state->Configuration : Config{}; }

    SString GetText(State* state)
    {
        if (!state) return {};
        Content::EnsureContent(state);
        return state->Doc.Buffer;
    }

    SString PeekText(const State* state) { return state ? state->Doc.Buffer : SString{}; }

    u64 GetRevision(const State* state) { return state ? state->Doc.Revision : 0; }

    void SetText(State* state, const SChar* text, u32 length)
    {
        if (!state) return;
        if ((!text && length) || length == UINT32_MAX)
        {
            Log::Error("TextCore: invalid content range");
            return;
        }
        u32 aliasOffset = UINT32_MAX;
        if (state->Doc.Buffer.Data && text)
        {
            const uintptr_t p = (uintptr_t)text;
            const uintptr_t first = (uintptr_t)state->Doc.Buffer.Data->Base;
            if (p >= first && p <= first + (size_t)state->Doc.Buffer.Data->Length * sizeof(SChar))
            {
                const size_t offset = (p - first) / sizeof(SChar);
                if (length > state->Doc.Buffer.Data->Length - offset)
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
        if (UI::Internal::IsFrameDataActive() && state->PaintedFrame == UI::GetCurrentFrame())
        {
            Content::RetireLiveLayoutAndContent(state);
            aliasOffset = UINT32_MAX;
        }
        if (aliasOffset != UINT32_MAX)
        {
            SString_RemoveRange(state->Doc.Buffer, aliasOffset + length, state->Doc.Buffer.Data->Length);
            SString_RemoveRange(state->Doc.Buffer, 0, aliasOffset);
        }
        else if (!state->Configuration.Editable)
        {
            const size_t bytes = Content::ContentStorageBytes(length);
            if (!state->Doc.ContentArena || state->Doc.ContentArena->Reserved < bytes)
            {
                SArena_Release(state->Doc.ContentArena);
                state->Doc.ContentArena = SArena_Create({ .Name = "text content", .Reserve = bytes });
            }
            SArena_Reset(state->Doc.ContentArena);
            state->Doc.Buffer = SString_Make(state->Doc.ContentArena, length + 1, text, length);
        }
        else
        {
            Content::EnsureContent(state);
            if (!Content::ReserveForLoad(state, length))
            {
                Log::Error("TextCore: content exceeds the editing buffer reservation");
                return;
            }
            SString_Clear(state->Doc.Buffer);
            if (length) SString_InsertRange(state->Doc.Buffer, 0, text, length);
        }
        state->Sel.Cursor = state->Sel.Mark = length;
        state->Sel.DesiredXValid = false;
        Flow::ReleaseLayoutStorage(state->Flow);
        SArray_ReleaseOwned(&state->Doc.Paragraphs);
        if (state->Configuration.DocumentEditor)
        {
            Content::TrimDocument(state);
            Content::EnsureParagraphs(state);
        }
        state->Doc.Revision++;
        ResetEdits(state);
        Content::ClearHistory(state->Doc.History);
    }

    void Clear(State* state) { SetText(state, nullptr, 0); }

    void MarkFrameUsed(State* state)
    {
        if (state && UI::Internal::IsFrameDataActive()) state->PaintedFrame = UI::GetCurrentFrame();
    }

    void ReleaseState(State* state) { Content::g_statePool.Free(state); }

    namespace
    {
        namespace Flow
        {
            void ReleaseShapes(Layout* layout)
            {
                if (!layout || !layout->Cache) return;
                ParagraphCache& cache = *layout->Cache;
                if (cache.IsEditor())
                {
                    for (u32 i = 0; i < cache.Count; ++i) Shaping::ReleaseRun(cache[cache.Indices[i]].Retained);
                }
                else
                    for (u32 i = 0; i < cache.Entries.Count; ++i) Shaping::ReleaseRun(cache[i].Retained);
                if (cache.Storage)
                {
                    SArray_ReleaseOwned(&cache.Entries);
                    SArray_ReleaseOwned(&cache.Boxes);
                    SArena_Release(cache.Storage);
                }
            }

            void ReleaseLayoutStorage(FlowCache& flow)
            {
                ReleaseShapes(flow.Current);
                SArray_ReleaseOwned(&flow.Lines);
                SArray_ReleaseOwned(&flow.RowTops);
                flow = {};
            }

            bool IsBreakingSpace(u32 codepoint)
            {
                return Shaping::IsSpaceOrTab(codepoint)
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
                    if (Shaping::IsSpaceOrTab(codepoint)) return WrapUnit_BreakingSpace;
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

            void EnsureWrapMetrics(Run* run)
            {
                if (!run || run->HasWrapMetrics) return;
                Shaping::EnsureIndex(*run);
                SArena* arena = run->Storage->Arena;
                const size_t before = arena->Used;
                const u32 count = run->BoundaryCount > 0 ? run->BoundaryCount - 1 : 0;
                WrapUnit* units = count ? SArena_PushArrayRaw<WrapUnit>(arena, count) : nullptr;
                for (u32 i = 0; i < count; i++)
                {
                    const u32 end = run->Boundaries[i + 1].Position;
                    units[i] = { end, CaretBoundaryX(run->Shaped, end) };
                }

                const size_t flagBytes = WrapUnitFlagBytes(count);
                u8* packedFlags = flagBytes ? SArena_PushArray<u8>(arena, flagBytes) : nullptr;
                ClassifyWrapUnits(run->Request.Text, run->Request.Length, units, packedFlags, count);

                run->Wrap = { units, packedFlags, count, CaretBoundaryX(run->Shaped, 0) };
                run->HasWrapMetrics = true;
                run->Bytes += arena->Used - before;
            }



            Renderer::Text::ShapeRequest ParagraphRequest(SArena* arena, const Layout& layout, u32 index)
            {
                const Paragraph& paragraph = layout.Paragraphs[index];
                const u32 paraStart = paragraph.Start;
                Renderer::Text::ShapeRequest request = { layout.Text + paraStart, paragraph.Length, layout.Font };
                if (const StyleProvider& styles = layout.Cache->Styles; styles.Resolve)
                {
                    ParagraphStyle style = {};
                    styles.Resolve(styles.Context, { index, paraStart, paragraph.Length, request.Text, layout.LineHeight }, arena, &style);
                    ParagraphBox& box = layout.Cache->Boxes.Data[index];
                    if (!box.LineHeight)
                    {
                        box = style.Box;
                        if (!box.LineHeight) box.LineHeight = (u16)max(1.0f, ceilf(layout.LineHeight));
                    }
                    if (style.Box.FixedHeight) return {};
                    if (style.ReplacementCount && request.Length)
                    {
                        SChar* shown = SArena_PushCopy(arena, request.Text, request.Length);
                        ApplyReplacements(shown, request.Length, style.Replacements, style.ReplacementCount);
                        request.Text = shown;
                    }
                    request.Spans = style.Spans;
                    request.SpanCount = style.SpanCount;
                    return request;
                }
                if (!layout.SpanCount || !paragraph.Length) return request;
                const u32 paraEnd = paraStart + paragraph.Length;
                const auto overlaps = [&](const Renderer::Text::StyleSpan& span)
                {
                    return span.Length && span.Start < paraEnd && span.Start + span.Length > paraStart;
                };
                u32 count = 0;
                for (u32 i = 0; i < layout.SpanCount; ++i)
                    if (overlaps(layout.Spans[i])) ++count;
                if (count == 0) return request;
                auto* sliced = SArena_PushArray<Renderer::Text::StyleSpan>(arena, count);
                for (u32 i = 0; i < layout.SpanCount; ++i)
                {
                    const auto& span = layout.Spans[i];
                    if (!overlaps(span)) continue;
                    const u32 start = max(span.Start, paraStart);
                    const u32 end = min(span.Start + span.Length, paraEnd);
                    sliced[request.SpanCount++] = { start - paraStart, end - start, span.Font };
                }
                request.Spans = sliced;
                return request;
            }

            void MarkDirty(FlowCache& flow, u32 first, u32 end, u32 next, u32 count)
            {
                const i64 shift = (i64)next - end;
                u32 begin = 0;
                while (begin < flow.DirtyCount && flow.Dirty[begin].End < first) ++begin;
                u32 after = begin;
                i64 previousDelta = 0;
                while (after < flow.DirtyCount && flow.Dirty[after].First <= end)
                {
                    const DirtyRange& range = flow.Dirty[after++];
                    first = min(first, range.First);
                    end = max(end, range.End);
                    previousDelta += (i64)range.PreviousCount - (range.End - range.First);
                }
                if (begin == after && flow.DirtyCount == LoopUI::ArrayCount(flow.Dirty))
                {
                    flow.Dirty[0] = { 0, count, flow.Current->ParagraphCount };
                    flow.DirtyCount = 1;
                    return;
                }
                const u32 trailing = flow.DirtyCount - after;
                if (trailing) memmove(flow.Dirty + begin + 1, flow.Dirty + after, trailing * sizeof(DirtyRange));
                flow.DirtyCount = begin + 1 + trailing;
                flow.Dirty[begin] = { first, (u32)(end + shift), (u32)(end - first + previousDelta) };
                for (u32 i = begin + 1; i < flow.DirtyCount; ++i)
                {
                    flow.Dirty[i].First = (u32)(flow.Dirty[i].First + shift);
                    flow.Dirty[i].End = (u32)(flow.Dirty[i].End + shift);
                }
            }

            void DropRun(ParagraphCache& cache, ParagraphShape& shape)
            {
                if (!shape.Retained) return;
                cache.RetainedBytes -= shape.Retained->RetainedBytes;
                Shaping::ReleaseRun(shape.Retained);
                shape.Retained = nullptr;
            }

            void ReplaceShapes(Layout* layout, const SArray<Paragraph>& paragraphs, u32 first, u32 end, u32 next)
            {
                ParagraphCache& cache = *layout->Cache;
                layout->NextWidth = min(layout->NextWidth, first);
                u32 kept = 0;
                for (u32 i = 0; i < cache.Count; ++i)
                {
                    const u32 index = cache.Indices[i];
                    if (index < first) cache.Indices[kept++] = index;
                    else if (index >= end) cache.Indices[kept++] = index - end + next;
                }
                cache.Count = kept;
                for (u32 i = first; i < end; ++i)
                {
                    if (layout->ImplicitLines)
                    {
                        const f32 width = cache[i].NaturalWidth;
                        if (width < 0) --layout->UnknownWidths;
                        else if (width > 0 && width == layout->ContentWidth) layout->WidthDirty = true;
                    }
                    DropRun(cache, cache[i]);
                }
                Content::SpliceRows(cache.Entries, end, next, "text shapes");
                for (u32 i = first; i < next; ++i)
                {
                    cache[i] = {};
                    if (!paragraphs.Data[i].Length) cache[i].NaturalWidth = 0;
                    else if (layout->ImplicitLines) ++layout->UnknownWidths;
                }
                Content::TrimRows(cache.Entries);
                if (!cache.Styles.Resolve) return;
                Content::SpliceRows(cache.Boxes, end, next, "text boxes");
                for (u32 i = first; i < next; ++i) cache.Boxes.Data[i] = {};
                Content::TrimRows(cache.Boxes);
            }

            struct LineBreak
            {
                u32 VisibleEnd;
                f32 VisibleX;
                u32 Next;
                u32 NextUnit;
            };

            LineBreak FindLineBreak(const WrapMetrics& shape, u32 firstUnit, f32 startX, f32 wrapWidth, bool breakWords)
            {
                const WrapUnit* units = shape.WrapUnits;
                const u32 count = shape.WrapUnitCount;
                LineBreak fitting = {};
                LineBreak previous = {};
                for (u32 i = firstUnit; i < count;)
                {
                    const WrapUnitFlags flags = WrapUnitFlagAt(shape.WrapFlags, i);
                    LineBreak end;
                    if (flags & WrapUnit_BreakingSpace)
                    {
                        const WrapUnit before = i ? units[i - 1] : WrapUnit{ 0, shape.InitialCaret };
                        do { i++; } while (i < count && (WrapUnitFlagAt(shape.WrapFlags, i) & WrapUnit_BreakingSpace));
                        const WrapUnit& last = units[i - 1];
                        if (i == count && fabsf(last.BoundaryX - startX) <= wrapWidth)
                            return { last.End, last.BoundaryX, last.End, i };
                        end = { before.End, before.BoundaryX, last.End, i };
                    }
                    else
                    {
                        const WrapUnit& unit = units[i++];
                        end = { unit.End, unit.BoundaryX, unit.End, i };
                    }

                    if (fabsf(end.VisibleX - startX) > wrapWidth)
                    {
                        if (fitting.NextUnit) return fitting;
                        if (flags != WrapUnit_None) return end;
                        if (breakWords) return previous.NextUnit ? previous : end;
                    }
                    else if (flags != WrapUnit_None) fitting = end;
                    previous = end;
                }
                return fitting.NextUnit ? fitting : previous;
            }

            void WrapParagraph(SArray<Line>* lines, u32 index, const Paragraph& paragraph, f32 wrapWidth,
                const WrapMetrics& shape, bool breakWords, f32 inset)
            {
                const u32 length = paragraph.Length;
                const f32 endX = shape.WrapUnitCount ? shape.WrapUnits[shape.WrapUnitCount - 1].BoundaryX : shape.InitialCaret;
                u32 start = 0;
                u32 firstUnit = 0;
                do
                {
                    const f32 startX = firstUnit ? shape.WrapUnits[firstUnit - 1].BoundaryX : shape.InitialCaret;
                    const LineBreak end = wrapWidth > 0.0f && shape.WrapUnitCount
                        ? FindLineBreak(shape, firstUnit, startX, wrapWidth, breakWords)
                        : LineBreak{ length, endX, length, shape.WrapUnitCount };
                    Line line = {};
                    line.Start = paragraph.Start + start;
                    line.ParagraphIndex = index;
                    line.Length = end.VisibleEnd - start;
                    line.Left = min(startX, end.VisibleX);
                    line.Width = fabsf(end.VisibleX - startX) + inset;
                    line.HardBreak = end.Next >= length;
                    SArray_Push(lines, line);
                    start = end.Next;
                    firstUnit = end.NextUnit;
                } while (start < length);
            }

            void KeepReflow(ParagraphCache& cache, ParagraphShape& shape, const Run& run)
            {
                if (shape.Reflow || !run.HasWrapMetrics) return;
                SArena* arena = cache.Storage;
                const WrapMetrics& source = run.Wrap;
                const u32 count = source.WrapUnitCount;
                const size_t flags = WrapUnitFlagBytes(count);
                if (!count || arena->Used + sizeof(WrapMetrics) + alignof(WrapMetrics) + sizeof(WrapUnit) * count + flags
                        > ReflowMetricMemoryBudget) return;
                WrapMetrics* metrics = SArena_Push<WrapMetrics>(arena);
                *metrics = source;
                metrics->WrapUnits = SArena_PushCopy(arena, source.WrapUnits, count);
                metrics->WrapFlags = SArena_PushCopy(arena, source.WrapFlags, flags);
                shape.Reflow = metrics;
            }

            bool EvictRun(ParagraphCache& cache, u32 first, u32 last)
            {
                const u32 frame = UI::GetCurrentFrame();
                u32 victim = cache.Count;
                u32 oldest = 0;
                u32 farthest = 0;
                for (u32 i = 0; i < cache.Count; ++i)
                {
                    const u32 index = cache.Indices[i];
                    if (index >= first && index <= last) continue;
                    const u32 distance = index < first ? first - index : index - last;
                    const u32 age = frame - cache[index].Retained->LastUsed;
                    if (age < oldest || (age == oldest && distance <= farthest)) continue;
                    oldest = age;
                    farthest = distance;
                    victim = i;
                }
                if (victim == cache.Count) return false;
                ParagraphShape& shape = cache[cache.Indices[victim]];
                cache.Indices[victim] = cache.Indices[--cache.Count];
                KeepReflow(cache, shape, *shape.Retained);
                DropRun(cache, shape);
                Perf::Count(Perf::Counter::TextRunEvictions);
                return true;
            }

            void KeepShape(const Layout* layout, u32 index, Run* run, u32 first = 0, u32 last = UINT32_MAX)
            {
                ParagraphCache& cache = *layout->Cache;
                const size_t budget = cache.IsEditor() ? EditorShapeMemoryBudget : FullShapeMemoryBudget;
                const size_t clusters = run->Shaped.ClusterCount;
                size_t bytes = run->Storage->Arena->Used + clusters * sizeof(u32);
                if (cache.IsEditor() && !run->BoundaryCount)
                    bytes += ((size_t)run->Request.Length + 1) * sizeof(Boundary) + clusters * (2 * sizeof(Bounds) + sizeof(u32));
                if (cache.IsEditor() && !layout->ImplicitLines && !run->HasWrapMetrics && !cache[index].Reflow)
                    bytes += (size_t)run->Request.Length * sizeof(WrapUnit) + WrapUnitFlagBytes(run->Request.Length) + alignof(WrapUnit);
                while (bytes > budget - cache.RetainedBytes || cache.Count == EditorRunLimit)
                {
                    if (bytes <= budget && last != UINT32_MAX && EvictRun(cache, first, last)) continue;
                    KeepReflow(cache, cache[index], *run);
                    return;
                }
                if (cache.IsEditor()) cache.Indices[cache.Count++] = index;
                cache.RetainedBytes += bytes;
                run->RetainedBytes = bytes;
                cache[index].Retained = run;
                Shaping::AddRef(run);
            }

            void CopyStyles(Layout* layout, SArena* arena, const Renderer::Text::StyleSpan* spans, u32 spanCount)
            {
                if (!spanCount) return;
                auto* copied = SArena_PushCopy(arena, spans, spanCount);
                for (u32 i = 0; i < spanCount; i++) copied[i].Font = copied[i].Font.Sanitized();
                layout->Spans = copied;
                layout->SpanCount = spanCount;
            }

            void AllocateLayout(FlowCache* flow, const Renderer::Text::StyleSpan* spans, u32 spanCount, bool editor)
            {
                SArena* storage = SArena_Create({ .Name = "text layout",
                    .Reserve = ReflowMetricMemoryBudget + sizeof(Layout) + (size_t)spanCount * sizeof(*spans) + 64 });
                flow->Current = SArena_Push<Layout>(storage);
                ParagraphCache* cache = SArena_Push<ParagraphCache>(storage);
                cache->Storage = storage;
                if (editor) cache->Indices = SArena_PushArrayRaw<u32>(storage, EditorRunLimit);
                flow->Current->Cache = cache;
                CopyStyles(flow->Current, storage, spans, spanCount);
            }

            Run* ShapeParagraph(const Layout* layout, u32 index,
                Renderer::Text::ShapeCacheMode mode = Renderer::Text::ShapeCacheMode::Shared)
            {
                const SArenaTemp scratch = SArena_BeginScratch();
                const Renderer::Text::ShapeRequest request = ParagraphRequest(scratch.Arena, *layout, index);
                Run* run = request.Length ? Shaping::MakeRun(request, nullptr, mode) : nullptr;
                SArena_EndScratch(scratch);
                return run;
            }

            struct ParagraphScan
            {
                u32 Slots[256] = {};

                ParagraphShape* FindDuplicate(const Layout& layout, u32 index)
                {
                    if (layout.SpanCount || layout.Cache->Styles.Resolve) return nullptr;
                    const Paragraph& p = layout.Paragraphs[index];
                    const SChar* text = layout.Text + p.Start;
                    u32& slot = Slots[Hash64Chars(text, p.Length) % LoopUI::ArrayCount(Slots)];
                    const u32 previous = slot;
                    slot = index + 1;
                    if (!previous) return nullptr;
                    const Paragraph& candidate = layout.Paragraphs[previous - 1];
                    if (candidate.Length != p.Length || memcmp(text, layout.Text + candidate.Start, (size_t)p.Length * sizeof(SChar)))
                        return nullptr;
                    return &(*layout.Cache)[previous - 1];
                }
            };

            void LayoutParagraph(Layout* layout, SArray<Line>* lines, u32 i, f32 width, bool breakWords,
                ParagraphScan* scan = nullptr)
            {
                const Paragraph& p = layout->Paragraphs[i];
                ParagraphCache& cache = *layout->Cache;
                ParagraphShape& shape = cache[i];
                using Renderer::Text::ShapeCacheMode;
                const auto mode = scan ? ShapeCacheMode::LookupOnly : ShapeCacheMode::Shared;
                Run* temporary = nullptr;
                f32 inset = 0.0f;
                bool hasText = p.Length > 0;
                if (cache.Boxes.Data)
                {
                    const ParagraphBox& box = cache.Boxes.Data[i];
                    if (!box.LineHeight) temporary = ShapeParagraph(layout, i, mode);
                    inset = (f32)(box.InsetLeft + box.InsetRight);
                    if (width > 0.0f) width = max(1.0f, width - inset);
                    if (box.FixedHeight)
                    {
                        hasText = false;
                        shape.NaturalWidth = box.FixedWidth ? inset + (f32)box.FixedWidth : 0.0f;
                    }
                }
                if (scan && !shape.Retained && !shape.Reflow && p.Length)
                {
                    if (ParagraphShape* previous = scan->FindDuplicate(*layout, i))
                    {
                        if (previous->Retained) KeepReflow(cache, *previous, *previous->Retained);
                        shape.Reflow = previous->Reflow;
                        shape.NaturalWidth = previous->NaturalWidth;
                    }
                }
                if ((width <= 0.0f && shape.NaturalWidth >= 0.0f) || !hasText)
                {
                    const f32 natural = max(0.0f, shape.NaturalWidth);
                    SArray_Push(lines, Line{ p.Start, p.Length, 0, width > 0.0f ? min(natural, width + inset) : natural, i, true });
                    return;
                }
                if (shape.Reflow)
                {
                    WrapParagraph(lines, i, p, width, *shape.Reflow, breakWords, inset);
                    return;
                }
                if (cache.Storage && !shape.Retained && !temporary) temporary = ShapeParagraph(layout, i, mode);
                Run* run = temporary ? temporary : shape.Retained;
                if (!run)
                {
                    SArray_Push(lines, Line{ p.Start, p.Length, 0, 0, i, true });
                    return;
                }
                shape.NaturalWidth = run->Shaped.Width + inset;
                if (cache.Boxes.Data)
                {
                    u16& lineHeight = cache.Boxes.Data[i].LineHeight;
                    lineHeight = max(lineHeight, (u16)ceilf(run->Shaped.PrimaryMetrics.LineHeight));
                }
                if (layout->SpanCount) layout->LineHeight = max(layout->LineHeight, run->Shaped.PrimaryMetrics.LineHeight);
                if (width > 0.0f)
                {
                    EnsureWrapMetrics(run);
                    WrapParagraph(lines, i, p, width, run->Wrap, breakWords, inset);
                }
                else SArray_Push(lines, Line{ p.Start, p.Length, 0, shape.NaturalWidth, i, true });
                if (temporary)
                {
                    KeepShape(layout, i, run);
                    Shaping::ReleaseRun(temporary);
                }
            }

            void ReplaceStoredLines(State* state, SArena* scratch, f32 width, DirtyRange range, bool& lostWidest)
            {
                FlowCache& flow = state->Flow;
                Layout* layout = flow.Current;
                const u32 begin = FirstLineOfParagraph(layout, range.First);
                const u32 end = FirstLineOfParagraph(layout, range.First + range.PreviousCount);

                const SArenaTemp temp = SArena_BeginTemp(scratch);
                Line local[8];
                const u32 affected = range.End - range.First;
                SArray<Line> changed = { local, 0, LoopUI::ArrayCount(local), scratch, nullptr };
                if (affected > changed.Capacity) changed = SArray_Make<Line>(scratch, affected);
                ParagraphScan scan;
                const bool scanning = layout->Cache->IsEditor() && affected > 1;
                for (u32 i = range.First; i < range.End; ++i)
                    LayoutParagraph(layout, &changed, i, width, state->Configuration.Editable, scanning ? &scan : nullptr);

                auto& lines = flow.Lines;
                const u32 next = begin + changed.Count;
                for (u32 i = begin; !lostWidest && i < end; ++i)
                    lostWidest = layout->ContentWidth > 0 && lines.Data[i].Width == layout->ContentWidth;
                Content::SpliceRows(lines, end, next, "text rows");
                if (next < lines.Count)
                {
                    const u32 offset = layout->Paragraphs[range.End].Start - lines.Data[next].Start;
                    const u32 shift = range.End - lines.Data[next].ParagraphIndex;
                    if (offset || shift)
                    {
                        for (u32 i = next; i < lines.Count; ++i)
                        {
                            lines.Data[i].Start += offset;
                            lines.Data[i].ParagraphIndex += shift;
                        }
                    }
                }
                memcpy(lines.Data + begin, changed.Data, (size_t)changed.Count * sizeof(Line));
                layout->StoredLines = lines.Data;
                layout->LineCount = lines.Count;
                for (u32 i = begin; !lostWidest && i < next; ++i)
                    layout->ContentWidth = max(layout->ContentWidth, lines.Data[i].Width);
                SArena_EndTemp(temp);
            }

            u32 RowHeight(const Layout& layout, u32 row)
            {
                const Line& line = layout.StoredLines[row];
                const ParagraphBox& box = layout.Boxes[line.ParagraphIndex];
                u32 height = box.FixedHeight.Or(box.LineHeight);
                if (line.Start == layout.Paragraphs[line.ParagraphIndex].Start) height += box.SpaceBefore;
                if (line.HardBreak) height += box.SpaceAfter;
                return height;
            }

            void UpdateRowTops(FlowCache& flow, u32 first)
            {
                Layout& layout = *flow.Current;
                SArray<u32>& tops = flow.RowTops;
                Content::SpliceRows(tops, tops.Count, layout.LineCount + 1, "text row tops");
                Content::TrimRows(tops);
                layout.Boxes = layout.Cache->Boxes.Data;
                layout.RowTops = tops.Data;
                if (!first) tops.Data[0] = 0;
                for (u32 row = first; row < layout.LineCount; ++row) tops.Data[row + 1] = tops.Data[row] + RowHeight(layout, row);
            }

            void UpdateLines(State* state, SArena* scratch, f32 width, bool incremental)
            {
                FlowCache& flow = state->Flow;
                Layout* layout = flow.Current;
                layout->Paragraphs = state->Doc.Paragraphs.Data;
                layout->ParagraphCount = state->Doc.Paragraphs.Count;
                layout->Text = state->Doc.Buffer.Data->Base;
                layout->TextLength = state->Doc.Buffer.Data->Length;
                bool lostWidest = !incremental;
                if (!incremental)
                {
                    flow.Lines.Count = layout->LineCount = 0;
                    flow.Dirty[0] = { 0, layout->ParagraphCount, 0 };
                    flow.DirtyCount = 1;
                }
                const u32 firstChangedRow = flow.DirtyCount ? FirstLineOfParagraph(layout, flow.Dirty[0].First) : 0;
                for (u32 i = 0; i < flow.DirtyCount; ++i)
                {
                    const DirtyRange& range = flow.Dirty[i];
                    Perf::Count(Perf::Counter::TextParagraphs, range.End - range.First);
                    if (!layout->ImplicitLines) ReplaceStoredLines(state, scratch, width, range, lostWidest);
                }
                flow.DirtyCount = 0;
                if (layout->ImplicitLines)
                {
                    layout->LineCount = layout->ParagraphCount;
                    if (layout->WidthDirty)
                    {
                        layout->ContentWidth = UnwrappedContentWidth(layout);
                        layout->WidthDirty = false;
                    }
                    return;
                }
                auto& lines = flow.Lines;
                Content::TrimRows(lines);
                if (layout->Cache->Boxes.Data) UpdateRowTops(flow, firstChangedRow);
                if (lostWidest)
                {
                    layout->ContentWidth = 0;
                    for (u32 i = 0; i < lines.Count; ++i)
                        layout->ContentWidth = max(layout->ContentWidth, lines.Data[i].Width);
                }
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

            bool LayoutMatchesText(const State* state)
            {
                const FlowCache& flow = state->Flow;
                const SString buffer = state->Doc.Buffer;
                return flow.Current && !flow.DirtyCount
                    && buffer.Data && state->Doc.IndexedRevision == SString_Revision(buffer);
            }
        }
    }

    const Layout* ResolveLayout(State* state, SArena* scratch, f32 wrapWidth, Renderer::FontSpec font,
        const Renderer::Text::StyleSpan* spans, u32 spanCount, f32 lineHeightOverride, bool deferUnwrapped)
    {
        if (!state || !scratch) return nullptr;
        font = font.Sanitized();
        const f32 resolvedLineHeightOverride = lineHeightOverride > 0.0f ? lineHeightOverride : 0.0f;
        Content::EnsureContent(state);
        Content::EnsureParagraphs(state);
        if (state->Styles.Update) state->Styles.Update(state->Styles.Context, wrapWidth);
        FlowCache& flow = state->Flow;
        const bool implicitLines = deferUnwrapped && wrapWidth <= 0 && !spanCount && !state->Styles.Resolve;
        const u32 metricsGeneration = Renderer::GetFontMetricsGeneration();
        const u32 fontGeneration = Renderer::GetDefaultFontGeneration();
        const u64 spansHash = spanCount ? Shaping::HashSpans(spans, spanCount, state->Doc.Buffer.Data->Length) : 0;
        const bool sameText = Flow::LayoutMatchesText(state);
        const bool sameWrap = flow.WrapWidth == wrapWidth;
        const bool sameLineHeight = flow.LineHeightOverride == resolvedLineHeightOverride;
        const bool sameShape = flow.Current && flow.Current->Font == font && flow.MetricsGeneration == metricsGeneration
            && flow.FontGeneration == fontGeneration && flow.SpansHash == spansHash && flow.Current->ImplicitLines == implicitLines
            && (!spanCount || sameText) && (sameLineHeight || (!spanCount && !state->Styles.Resolve));
        if (sameText && sameShape && sameWrap && sameLineHeight) return flow.Current;

        if (!sameShape)
        {
            Flow::ReleaseShapes(flow.Current);
            if (implicitLines) SArray_ReleaseOwned(&flow.Lines);
            Flow::AllocateLayout(&flow, spans, spanCount, state->Configuration.DocumentEditor);
            flow.Current->Font = font;
            flow.Current->ImplicitLines = implicitLines;
            flow.Current->Cache->Styles = state->Styles;
            Flow::ReplaceShapes(flow.Current, state->Doc.Paragraphs, 0, 0, state->Doc.Paragraphs.Count);
        }
        if (!sameShape || !sameLineHeight)
        {
            flow.Current->LineHeight = resolvedLineHeightOverride > 0 ? resolvedLineHeightOverride
                                                                      : Renderer::MeasureFontMetrics(font).LineHeight;
        }
        if (!sameText || !sameShape || !sameWrap)
            Flow::UpdateLines(state, scratch, wrapWidth, sameShape && sameWrap);
        if (resolvedLineHeightOverride > 0) flow.Current->LineHeight = resolvedLineHeightOverride;

        flow.WrapWidth = wrapWidth;
        flow.LineHeightOverride = resolvedLineHeightOverride;
        flow.MetricsGeneration = metricsGeneration;
        flow.FontGeneration = fontGeneration;
        flow.SpansHash = spansHash;
        return flow.Current;
    }

    void ApplyReplacements(SChar* text, u32 length, const TextReplacement* replacements, u32 count)
    {
        for (u32 i = 0; i < count; ++i)
        {
            const u32 end = min(length, replacements[i].Start + replacements[i].Length);
            for (u32 at = replacements[i].Start; at < end; ++at) text[at] = replacements[i].Char;
        }
    }

    void SetStyleProvider(State* state, const StyleProvider& provider)
    {
        if (!state) return;
        state->Styles = provider;
        Flow::ReleaseLayoutStorage(state->Flow);
    }

    u32 ParagraphAt(State* state, u32 offset)
    {
        if (!state) return 0;
        Content::EnsureContent(state);
        Content::EnsureParagraphs(state);
        return Content::IndexAtOffset(state->Doc.Paragraphs.Data, state->Doc.Paragraphs.Count, offset);
    }

    void MarkStylesDirty(State* state, u32 firstParagraph, u32 endParagraph)
    {
        if (!state || !state->Flow.Current) return;
        const SArray<Paragraph>& paragraphs = state->Doc.Paragraphs;
        endParagraph = min(endParagraph, paragraphs.Count);
        if (firstParagraph >= endParagraph) return;
        Flow::MarkDirty(state->Flow, firstParagraph, endParagraph, endParagraph, paragraphs.Count);
        Flow::ReplaceShapes(state->Flow.Current, paragraphs, firstParagraph, endParagraph, endParagraph);
    }

    namespace
    {
        namespace Flow
        {
            f32 NormalizeWrapWidth(f32 width) { return width <= 0.0f ? 0.0f : width; }

            void ReleaseCachedLayoutRuns(CachedLayout* entry)
            {
                ReleaseShapes(&entry->Value);
            }

            void ClearCachedLayouts()
            {
                Internal::ArenaCache_Clear(&Shaping::g_layoutCache.Cache, ReleaseCachedLayoutRuns);
            }

            SArena* EnsureLayoutCache()
            {
                const bool fresh = !Shaping::g_layoutCache.Cache.OwnedArena;
                SArena* arena = Internal::ArenaCache_Ensure(&Shaping::g_layoutCache.Cache, Shaping::c_layoutCacheConfig);
                if (fresh)
                {
                    Shaping::g_layoutCache.Generation = Renderer::GetFontMetricsGeneration();
                    Shaping::g_layoutCache.FontGeneration = Renderer::GetDefaultFontGeneration();
                }
                return arena;
            }

            void TouchCachedLayout(RunCache* labels, CachedLayout* entry)
            {
                if (!Internal::ArenaCache_Touch(&Shaping::g_layoutCache.Cache, entry)) return;
                for (u32 i = 0; i < entry->Value.ParagraphCount; i++)
                {
                    if (Run* run = (*entry->Value.Cache)[i].Retained) Shaping::TouchRun(labels, run);
                }
            }

            void TrimCachedLayouts()
            {
                Internal::ArenaCache_Trim(&Shaping::g_layoutCache.Cache, Shaping::c_layoutCacheConfig, ReleaseCachedLayoutRuns);
            }

            u64 LayoutRequestHash(const LayoutRequest& r)
            {
                u64 hash = Shaping::HashTextSpec(r.Text, r.Length, r.Font, r.Spans, r.SpanCount);
                const f32 wrapWidth = NormalizeWrapWidth(r.WrapWidth);
                u32 widthBits = 0;
                memcpy(&widthBits, &wrapWidth, sizeof(widthBits));
                return (hash ^ widthBits) * 1099511628211ull;
            }

            bool SameLayoutContent(const CachedLayout& entry, const LayoutRequest& r)
            {
                const Layout& l = entry.Value;
                return Shaping::SameTextSpec(l.Text, l.TextLength, l.Font, l.Spans, l.SpanCount,
                    r.Text, r.Length, r.Font, r.Spans, r.SpanCount);
            }

            bool SameLayoutRequest(const CachedLayout& entry, const LayoutRequest& request)
            {
                return entry.WrapWidth == NormalizeWrapWidth(request.WrapWidth) && SameLayoutContent(entry, request);
            }
        }
    }

    CachedLayout* AcquireLayout(const LayoutRequest& request, SArena* scratch, u32* outEpoch)
    {
        if (!scratch) return nullptr;
        RunCache* labels = Shaping::Labels();
        SArena* arena = Flow::EnsureLayoutCache();
        if (outEpoch) *outEpoch = Shaping::g_layoutCache.Cache.ClearEpoch;

        const u64 hash = Flow::LayoutRequestHash(request);
        if (CachedLayout* existing = Internal::ArenaCache_Find(&Shaping::g_layoutCache.Cache, hash,
                [&](const CachedLayout& e) { return Flow::SameLayoutRequest(e, request); }))
        {
            Flow::TouchCachedLayout(labels, existing);
            return existing;
        }

        const size_t before = arena->Used;
        const Renderer::FontSpec font = request.Font.Sanitized();
        const f32 wrapWidth = Flow::NormalizeWrapWidth(request.WrapWidth);
        const SChar* ownedText = Shaping::CopyText(arena, request.Text ? request.Text : S(""), request.Length);

        const SArenaTemp scratchTemp = SArena_BeginTemp(scratch);
        const u32 paragraphCount = Content::CountLineBreaks(ownedText, request.Length) + 1;
        Paragraph* paragraphs = SArena_PushArray<Paragraph>(arena, paragraphCount);
        Content::InitializeParagraphs(ownedText, request.Length, paragraphs, paragraphCount);
        CachedLayout* entry = SArena_Push<CachedLayout>(arena);
        entry->WrapWidth = wrapWidth;
        Layout& layout = entry->Value;
        layout.Font = font;
        layout.Paragraphs = paragraphs;
        layout.Cache = SArena_Push<ParagraphCache>(arena);
        layout.Cache->Entries = SArray_Make<ParagraphShape>(arena, paragraphCount);
        layout.ParagraphCount = paragraphCount;
        layout.Text = ownedText;
        layout.TextLength = request.Length;
        layout.LineHeight = Renderer::MeasureFontMetrics(font).LineHeight;
        Flow::CopyStyles(&layout, arena, request.Spans, request.SpanCount);
        SArray<Line> lines = SArray_Make<Line>(scratch, paragraphCount);
        for (u32 i = 0; i < paragraphCount; i++)
        {
            const SArenaTemp temp = SArena_BeginTemp(scratch);
            Run* run = Shaping::RetainRun(labels, Flow::ParagraphRequest(scratch, layout, i));
            Shaping::AddRef(run);
            SArray_Push(&layout.Cache->Entries, ParagraphShape{ run });
            SArena_EndTemp(temp);
            Flow::LayoutParagraph(&layout, &lines, i, wrapWidth, false);
        }
        layout.StoredLines = SArena_PushCopy(arena, lines.Data, lines.Count);
        layout.LineCount = lines.Count;
        for (u32 i = 0; i < lines.Count; ++i) layout.ContentWidth = max(layout.ContentWidth, lines.Data[i].Width);
        SArena_EndTemp(scratchTemp);

        entry->Bytes = arena->Used - before;
        Internal::ArenaCache_Insert(&Shaping::g_layoutCache.Cache, hash, entry);
        return entry;
    }

    bool TryReuseLayoutContent(CachedLayout* layout, u32 epoch, const LayoutRequest& request)
    {
        RunCache* labels = Shaping::Labels();
        if (!layout || !Shaping::g_layoutCache.Cache.OwnedArena || epoch != Shaping::g_layoutCache.Cache.ClearEpoch) return false;
        if (!Flow::SameLayoutContent(*layout, request)) return false;
        Flow::TouchCachedLayout(labels, layout);
        return true;
    }

    bool TryReuseLayoutWidth(CachedLayout* layout, u32 epoch, f32 wrapWidth)
    {
        RunCache* labels = Shaping::Labels();
        if (!layout || !Shaping::g_layoutCache.Cache.OwnedArena || epoch != Shaping::g_layoutCache.Cache.ClearEpoch) return false;
        if (layout->WrapWidth != Flow::NormalizeWrapWidth(wrapWidth)) return false;
        Flow::TouchCachedLayout(labels, layout);
        return true;
    }

    const Layout* LayoutOf(const CachedLayout* layout) { return layout ? &layout->Value : nullptr; }

    f32 UnwrappedContentWidth(const Layout* layout, u32 maxParagraphs)
    {
        f32 width = 0.0f;
        if (layout)
        {
            const u32 count = maxParagraphs > 0 ? min(layout->ParagraphCount, maxParagraphs) : layout->ParagraphCount;
            for (u32 i = 0; i < count; i++)
            {
                width = max(width, (*layout->Cache)[i].NaturalWidth);
            }
        }
        return width;
    }

    f32 VisibleContentWidth(const Layout* layout, u32 maxLines)
    {
        if (!layout || layout->LineCount == 0) return 0.0f;
        if (maxLines == 0 || maxLines >= layout->LineCount) return layout->ContentWidth;
        f32 width = 0.0f;
        for (u32 i = 0; i < maxLines; i++) width = max(width, layout->LineAt(i).Width);
        return width;
    }

    namespace
    {
        namespace Geometry
        {
            u32 LineIndexFromIndex(const Layout* layout, u32 index)
            {
                if (!layout) return 0;
                return layout->ImplicitLines ? Content::IndexAtOffset(layout->Paragraphs, layout->ParagraphCount, index)
                                             : Content::IndexAtOffset(layout->StoredLines, layout->LineCount, index);
            }

            u32 LineStart(const Layout* layout, u32 lineIndex)
            {
                return layout && lineIndex < layout->LineCount ? layout->LineAt(lineIndex).Start : 0;
            }

            u32 LineEnd(const Layout* layout, u32 lineIndex)
            {
                if (!layout || lineIndex >= layout->LineCount) return 0;
                return layout->LineAt(lineIndex).VisibleEnd();
            }
        }
    }

    Line Layout::LineAt(u32 index) const
    {
        if (!ImplicitLines) return StoredLines[index];
        const Paragraph& p = Paragraphs[index];
        return { p.Start, p.Length, 0, max(0.0f, (*Cache)[index].NaturalWidth), index, true };
    }

    u32 Layout::ConsumedEnd(u32 lineIndex) const
    {
        if (!ImplicitLines && !StoredLines[lineIndex].HardBreak) return StoredLines[lineIndex + 1].Start;
        const Paragraph& paragraph = Paragraphs[ParagraphAtLine(lineIndex)];
        return paragraph.Start + paragraph.Length;
    }

    u32 Layout::RowAtPixel(u32 pixel) const
    {
        u32 low = 0;
        u32 high = LineCount;
        while (low + 1 < high)
        {
            const u32 mid = low + (high - low) / 2;
            if (RowTops[mid] > pixel) high = mid;
            else low = mid;
        }
        return low;
    }

    namespace
    {
        namespace Geometry
        {
            void RecordWidth(const Layout* layout, u32 index, f32 width)
            {
                ParagraphShape& shape = (*layout->Cache)[index];
                if (shape.NaturalWidth < 0) --layout->UnknownWidths;
                shape.NaturalWidth = width;
                layout->ContentWidth = max(layout->ContentWidth, width);
            }
        }
    }

    bool AdvanceContentWidth(const Layout* layout, f32 target)
    {
        Flow::ParagraphScan scan;
        u32 probes = 0;
        u32 units = 0;
        while (layout->ContentWidth < target && layout->HasUnmeasuredWidth() && probes < WidthProbeLimit)
        {
            const u32 index = layout->NextWidth;
            const Paragraph& p = layout->Paragraphs[index];
            const bool needsWidth = (*layout->Cache)[index].NaturalWidth < 0;
            if (needsWidth && units && p.Length > WidthUnitLimit - units) break;
            ++layout->NextWidth;
            ++probes;
            if (!needsWidth) continue;
            f32 width = 0;
            if (const ParagraphShape* duplicate = scan.FindDuplicate(*layout, index)) width = duplicate->NaturalWidth;
            else if (!Renderer::Text::MeasureTransientWidth({ layout->Text + p.Start, p.Length, layout->Font }, width))
                Log::Error("TextCore: width measurement failed (%u UTF16 units)", p.Length);
            Geometry::RecordWidth(layout, index, width);
            units += p.Length;
            if (units >= WidthUnitLimit) break;
        }
        Perf::Count(Perf::Counter::TextWidthProbes, probes);
        Perf::Count(Perf::Counter::TextWidthUnits, units);
        return layout->ContentWidth < target && layout->HasUnmeasuredWidth();
    }

    void PrepareLines(const Layout* layout, u32 firstLine, u32 lastLine, PreparedLines* outPrepared, SArena* arena,
        Renderer::TextOverflow overflow, u32 ellipsizedLine)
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
        outPrepared->EllipsizedLine = ellipsizedLine;
        Run* temporary = nullptr;
        u32 temporaryParagraph = UINT32_MAX;
        for (u32 i = firstLine; i < lastLine; i++)
        {
            const Line line = layout->LineAt(i);
            if (line.ParagraphIndex >= layout->ParagraphCount) continue;
            const Paragraph& paragraph = layout->Paragraphs[line.ParagraphIndex];
            Run* run = (*layout->Cache)[line.ParagraphIndex].Retained;
            if (layout->Cache->IsEditor() && (i == firstLine || line.ParagraphIndex != layout->ParagraphAtLine(i - 1)))
                Perf::Count(run ? Perf::Counter::TextRunHits : Perf::Counter::TextRunMisses);
            if (!run)
            {
                if (temporaryParagraph != line.ParagraphIndex)
                {
                    Shaping::ReleaseRun(temporary);
                    temporary = Flow::ShapeParagraph(layout, line.ParagraphIndex);
                    if (temporary && layout->ImplicitLines) Geometry::RecordWidth(layout, line.ParagraphIndex, temporary->Shaped.Width);
                    if (temporary && layout->Cache->IsEditor())
                        Flow::KeepShape(layout, line.ParagraphIndex, temporary,
                            layout->ParagraphAtLine(firstLine), layout->ParagraphAtLine(lastLine - 1));
                    temporaryParagraph = line.ParagraphIndex;
                }
                run = temporary;
            }
            if (run && layout->Cache->IsEditor()) run->LastUsed = UI::GetCurrentFrame();
            const bool clampLine = (i == ellipsizedLine);
            const u32 paraOffset = line.Start - paragraph.Start;
            const u32 rangeLength = clampLine ? (paragraph.Length - paraOffset) : line.Length;
            const Renderer::TextOverflow lineOverflow = clampLine ? Renderer::TextOverflow::Ellipsis : overflow;
            PreparedRange* range = Shaping::PrepareRange(run, paraOffset, rangeLength, arena, lineOverflow);
            if (!range) continue;
            if (!outPrepared->Leases) outPrepared->Leases = SArena_PushArray<PreparedRange*>(arena, lineCount);
            outPrepared->Leases[i - firstLine] = range;
        }
        Shaping::ReleaseRun(temporary);
    }

    void ReleasePreparedLines(PreparedLines* prepared)
    {
        if (!prepared) return;
        if (prepared->Leases)
        {
            for (u32 i = 0; i < prepared->LineCount; ++i)
                Shaping::ReleasePreparedRange(prepared->Leases[i]);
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
        const Line line = layout->LineAt(lineIndex);
        if (line.ParagraphIndex >= layout->ParagraphCount) return false;
        const Paragraph& paragraph = layout->Paragraphs[line.ParagraphIndex];
        Run* run = (*layout->Cache)[line.ParagraphIndex].Retained;
        if (!run) return false;
        const u32 start = line.Start - paragraph.Start;
        *outRange = Shaping::PrepareGeometry(run, start, line.Length);
        return true;
    }

    f32 XFromIndex(const ShapedRange& range, u32 lineOffset)
    {
        if (!range.Text || !range.Text->Shaped.CaretOffsets) return 0.0f;
        const u32 position = min(range.Text->Shaped.TextLength, range.Start + min(lineOffset, range.Length));
        return max(0.0f, min(range.Width, range.Text->Shaped.CaretOffsets[position] - range.Left));
    }

    namespace
    {
        namespace Geometry
        {
            u32 SkipHidden(const Layout* layout, u32 index, bool forward)
            {
                if (!layout || !layout->Cache->Styles.Resolve || !layout->LineCount) return index;
                const u32 lineIndex = LineIndexFromIndex(layout, index);
                const Paragraph& paragraph = layout->Paragraphs[layout->ParagraphAtLine(lineIndex)];
                const SArenaTemp scratch = SArena_BeginScratch();
                Flow::ShapedRangeLease lease = {};
                if (Flow::AcquireShapedRange(layout, lineIndex, nullptr, scratch.Arena, &lease))
                {
                    const SChar* text = lease.Range.Text->Request.Text;
                    const auto hidden = [&](u32 at) { return at < paragraph.Length && text[at] == HiddenChar; };
                    u32 first = min(index - paragraph.Start, paragraph.Length);
                    u32 last = first;
                    if (hidden(first) && (!first || hidden(first - 1)))
                    {
                        while (first && hidden(first - 1)) --first;
                        while (hidden(last)) ++last;
                        const bool before = !forward && (first || paragraph.Start);
                        index = before ? paragraph.Start + first - (first ? 0 : 1) : paragraph.Start + last;
                    }
                }
                Flow::ReleaseShapedRange(&lease);
                SArena_EndScratch(scratch);
                return index;
            }

            u32 IndexFromLineX(const Layout* layout, u32 lineIndex, f32 x, const PreparedLines* prepared = nullptr)
            {
                if (!layout || layout->LineCount == 0) return 0;
                const u32 clamped = min(lineIndex, layout->LineCount - 1);
                const Line line = layout->LineAt(clamped);
                if (line.Length == 0) return line.Start;
                x -= (f32)layout->BoxAt(clamped).InsetLeft;

                u32 result = line.Start;
                const SArenaTemp scratch = SArena_BeginScratch();
                Flow::ShapedRangeLease lease = {};
                if (Flow::AcquireShapedRange(layout, clamped, prepared, scratch.Arena, &lease))
                {
                    const u32 offset = Shaping::HitTest(*lease.Range.Text, lease.Range.Start, lease.Range.Length, max(x, 0.0f));
                    result = layout->Paragraphs[line.ParagraphIndex].Start + offset;
                }
                Flow::ReleaseShapedRange(&lease);
                SArena_EndScratch(scratch);
                return SkipHidden(layout, result, true);
            }
        }
    }

    Caret CaretFromIndex(const Layout* layout, u32 index, const PreparedLines* prepared)
    {
        Caret caret = {};
        if (!layout || layout->LineCount == 0) return caret;
        caret.LineIndex = Geometry::LineIndexFromIndex(layout, index);
        const Line line = layout->LineAt(caret.LineIndex);
        caret.X = (f32)layout->BoxAt(caret.LineIndex).InsetLeft;
        if (line.Length == 0) return caret;

        const SArenaTemp scratch = SArena_BeginScratch();
        Flow::ShapedRangeLease lease = {};
        if (Flow::AcquireShapedRange(layout, caret.LineIndex, prepared, scratch.Arena, &lease))
        {
            const u32 offset = min(index, line.VisibleEnd()) - line.Start;
            caret.X += XFromIndex(lease.Range, offset);
        }
        Flow::ReleaseShapedRange(&lease);
        SArena_EndScratch(scratch);
        return caret;
    }

    const Layout* GetLayout(const State* state)
    {
        if (!state || !Flow::LayoutMatchesText(state)
            || state->Flow.MetricsGeneration != Renderer::GetFontMetricsGeneration()
            || state->Flow.FontGeneration != Renderer::GetDefaultFontGeneration()) return nullptr;
        return state->Flow.Current;
    }

    namespace
    {
        namespace Geometry
        {
            u8 HorizontalOf(Renderer::TextAlign align)
            {
                switch (align)
                {
                case Renderer::TextAlign::TopCenter:
                case Renderer::TextAlign::Center:
                case Renderer::TextAlign::BottomCenter: return 1;
                case Renderer::TextAlign::TopRight:
                case Renderer::TextAlign::MiddleRight:
                case Renderer::TextAlign::BottomRight: return 2;
                default: return 0;
                }
            }
        }
    }

    Block PlaceBlock(const Layout* layout, const Rect32& content, f32 lineHeight, Renderer::TextAlign align, const Rect32* viewport,
        u32 maxLines)
    {
        constexpr Renderer::TextAlign c_lineAligns[] = {
            Renderer::TextAlign::MiddleLeft, Renderer::TextAlign::Center, Renderer::TextAlign::MiddleRight };
        Block block = {};
        block.Layout = layout;
        block.Content = content;
        block.Viewport = viewport ? *viewport : content;
        block.Top = content.Top;
        block.LineCount = layout ? (maxLines > 0 ? min(layout->LineCount, maxLines) : layout->LineCount) : 0;
        block.LineHeight = lineHeight;
        block.Align = c_lineAligns[Geometry::HorizontalOf(align)];
        if (!layout) return block;

        const i32 slack = (content.Bottom - content.Top) - (i32)layout->HeightOf(block.LineCount, lineHeight);
        switch (BaselineAnchorOf(align))
        {
        case BaselineAnchor::Center: block.Top += slack / 2; break;
        case BaselineAnchor::Bottom: block.Top += slack; break;
        case BaselineAnchor::Top: break;
        }
        return block;
    }

    namespace
    {
        namespace Geometry
        {
            u32 GapRowsBeforeParagraph(const LineMap& map, u32 paragraphIndex)
            {
                if (map.GapCount == 0) return 0;
                u32 lo = 0;
                u32 hi = map.GapCount;
                while (lo < hi)
                {
                    const u32 mid = lo + (hi - lo) / 2;
                    if (map.Gaps[mid].BeforeLine <= paragraphIndex) lo = mid + 1;
                    else hi = mid;
                }
                return map.GapPrefix[lo];
            }
        }
    }

    u32 FirstLineOfParagraph(const Layout* layout, u32 paragraphIndex)
    {
        if (!layout || layout->LineCount == 0) return 0;
        if (layout->ImplicitLines) return min(paragraphIndex, layout->LineCount);
        if (paragraphIndex < layout->LineCount && layout->StoredLines[paragraphIndex].ParagraphIndex == paragraphIndex
            && (paragraphIndex == 0 || layout->StoredLines[paragraphIndex - 1].ParagraphIndex < paragraphIndex))
            return paragraphIndex;
        u32 lo = 0;
        u32 hi = layout->LineCount;
        while (lo < hi)
        {
            const u32 mid = lo + (hi - lo) / 2;
            if (layout->StoredLines[mid].ParagraphIndex < paragraphIndex) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }

    LineMap BuildLineMap(SArena* arena, const Layout* layout, const TextLineGap* gaps, u32 gapCount)
    {
        LineMap map = {};
        map.Layout = layout;
        if (!arena || !layout || !gaps || gapCount == 0) return map;

        u32 valid = 0;
        for (u32 i = 0; i < gapCount; i++)
            if (gaps[i].Rows > 0) valid++;
        if (valid == 0) return map;

        TextLineGap* items = SArena_PushArray<TextLineGap>(arena, valid);
        u32 outIdx = 0;
        bool sorted = true;
        for (u32 i = 0; i < gapCount; i++)
        {
            if (gaps[i].Rows == 0) continue;
            if (outIdx > 0 && gaps[i].BeforeLine < items[outIdx - 1].BeforeLine) sorted = false;
            items[outIdx++] = gaps[i];
        }
        if (!sorted)
        {
            SArray_Sort(items, valid, [](const TextLineGap& a, const TextLineGap& b) {
                return a.BeforeLine < b.BeforeLine;
            });
        }

        u32* prefix = SArena_PushArray<u32>(arena, valid + 1);
        u32* startVRow = SArena_PushArray<u32>(arena, valid);
        prefix[0] = 0;
        for (u32 i = 0; i < valid; i++)
        {
            const u32 firstLine = (items[i].BeforeLine < layout->ParagraphCount)
                ? FirstLineOfParagraph(layout, items[i].BeforeLine)
                : layout->LineCount;
            startVRow[i] = firstLine + prefix[i];
            prefix[i + 1] = prefix[i] + items[i].Rows;
        }

        map.Gaps = items;
        map.GapPrefix = prefix;
        map.GapStartVRow = startVRow;
        map.GapCount = valid;
        map.TotalGapRows = prefix[valid];
        return map;
    }

    u32 VisualRowOfLine(const LineMap& map, u32 wrappedLine)
    {
        if (map.IsIdentity() || !map.Layout || wrappedLine >= map.Layout->LineCount) return wrappedLine;
        return wrappedLine + Geometry::GapRowsBeforeParagraph(map, map.Layout->ParagraphAtLine(wrappedLine));
    }

    void VisibleLineRange(const LineMap& map, i64 firstVRow, i64 lastVRow, u32 maxLines, u32* outFirst, u32* outLast)
    {
        if (map.IsIdentity())
        {
            *outFirst = (u32)max(0LL, min(firstVRow, (i64)maxLines));
            *outLast = (u32)max((i64)*outFirst, min(lastVRow, (i64)maxLines));
            return;
        }

        u32 lo = 0, hi = maxLines;
        while (lo < hi)
        {
            const u32 mid = lo + (hi - lo) / 2;
            if ((i64)VisualRowOfLine(map, mid) < firstVRow) lo = mid + 1;
            else hi = mid;
        }
        *outFirst = lo;

        lo = *outFirst;
        hi = maxLines;
        while (lo < hi)
        {
            const u32 mid = lo + (hi - lo) / 2;
            if ((i64)VisualRowOfLine(map, mid) < lastVRow) lo = mid + 1;
            else hi = mid;
        }
        *outLast = lo;
    }

    LineHit LineAtVisualRow(const LineMap& map, i64 vrow, u32 maxLines)
    {
        LineHit hit = {};
        if (maxLines == 0) return hit;
        if (map.IsIdentity())
        {
            hit.WrappedLine = (u32)max(0LL, min(vrow, (i64)maxLines - 1));
            return hit;
        }
        if (vrow < (i64)VisualRowOfLine(map, 0))
        {
            hit.WrappedLine = 0;
            hit.BeforeFirst = true;
            hit.InGap = (vrow >= 0);
            return hit;
        }
        u32 lo = 0, hi = maxLines;
        while (lo < hi)
        {
            const u32 mid = lo + (hi - lo) / 2;
            if ((i64)VisualRowOfLine(map, mid) <= vrow) lo = mid + 1;
            else hi = mid;
        }
        const u32 line = lo > 0 ? lo - 1 : 0;
        hit.WrappedLine = line;
        hit.InGap = ((i64)VisualRowOfLine(map, line) < vrow && vrow < (i64)map.TotalRows());
        return hit;
    }

    i32 RowTop(const Block& block, i64 visualRow)
    {
        if (const Layout* layout = block.Layout; layout && layout->RowTops)
        {
            const u32* tops = layout->RowTops;
            return block.Top + (i32)(tops[max(0LL, min(visualRow, (i64)layout->LineCount))] - tops[min(block.FirstLine, layout->LineCount)]);
        }
        return block.Top + (i32)floorf((f32)(visualRow - (i64)block.FirstLine) * block.LineHeight);
    }

    Rect32 LineRect(const Block& block, u32 lineIndex)
    {
        Rect32 rect = block.Content;
        const i64 row = (i64)VisualRowOfLine(block.Map, lineIndex);
        rect.Top = RowTop(block, row);
        rect.Bottom = RowTop(block, row + 1);
        if (const Layout* layout = block.Layout; layout && layout->Boxes && lineIndex < layout->LineCount)
        {
            const ParagraphBox box = layout->BoxAt(lineIndex);
            const Line line = layout->LineAt(lineIndex);
            rect.Left += box.InsetLeft;
            rect.Right -= box.InsetRight;
            if (line.Start == layout->Paragraphs[line.ParagraphIndex].Start) rect.Top += box.SpaceBefore;
            if (line.HardBreak) rect.Bottom -= box.SpaceAfter;
        }
        return rect;
    }

    namespace
    {
        namespace Geometry
        {
            i64 RowAt(const Block& block, f32 y)
            {
                if (const Layout* layout = block.Layout; layout->RowTops)
                {
                    const f32 pixel = (f32)layout->RowTops[min(block.FirstLine, layout->LineCount)] + y;
                    if (pixel < 0.0f) return -1;
                    return pixel >= (f32)layout->RowTops[layout->LineCount] ? (i64)layout->LineCount : (i64)layout->RowAtPixel((u32)pixel);
                }
                return (i64)block.FirstLine + (i64)floorf(y / block.LineHeight);
            }

            void VisibleRows(const Block& block, i64* outFirst, i64* outLast)
            {
                const f32 origin = block.ScrollY - (f32)block.Top;
                const f32 bottom = (f32)block.Viewport.Bottom + origin;
                *outFirst = RowAt(block, (f32)block.Viewport.Top + origin);
                *outLast = block.Layout->RowTops ? RowAt(block, ceilf(bottom) - 1.0f) + 1
                                                 : (i64)block.FirstLine + (i64)ceilf(bottom / block.LineHeight);
            }
        }
    }

    Rect32 CaretRect(const Block& block, u32 index, const PreparedLines* prepared)
    {
        const Caret caret = CaretFromIndex(block.Layout, index, prepared);
        const Rect32 row = LineRect(block, caret.LineIndex);
        const i32 x = block.Content.Left + (i32)caret.X;
        return { x, row.Top, x + 1, row.Bottom };
    }

    VisibleLine ResolveVisibleLine(const Block& block, u32 lineIndex, const ShapedRange& range)
    {
        const bool forceEllipsis = (lineIndex == block.EllipsizedLine);
        const Renderer::TextOverflow overflow = forceEllipsis ? Renderer::TextOverflow::Ellipsis : block.Overflow;
        const Rect32 rect = LineRect(block, lineIndex);
        Shaping::EllipsisLayout el = {};
        if (Shaping::ResolveEllipsisLayout(range, rect, block.Align, overflow, forceEllipsis, &el))
            return { el.Prefix, (f32)el.PrefixRect.Left, true };
        const f32 slack = (f32)(rect.Right - rect.Left) - range.Width;
        const u8 horizontal = Geometry::HorizontalOf(block.Align);
        return { range, (f32)rect.Left + (horizontal == 1 ? slack / 2.0f : horizontal == 2 ? slack : 0.0f), false };
    }

    void VisibleLines(const Block& block, u32* outFirst, u32* outLast)
    {
        const Layout* layout = block.Layout;
        const u32 count = layout ? (block.LineCount > 0 ? min(layout->LineCount, block.LineCount) : layout->LineCount) : 0;
        *outFirst = 0;
        *outLast = count;
        if (!layout || block.LineHeight <= 0.0f) return;

        const Rect32 view = block.Viewport;
        if (view.Right <= view.Left || view.Bottom <= view.Top)
        {
            *outFirst = 0;
            *outLast = 0;
            return;
        }

        i64 firstVRow = 0;
        i64 lastVRow = 0;
        Geometry::VisibleRows(block, &firstVRow, &lastVRow);
        VisibleLineRange(block.Map, firstVRow, lastVRow, count, outFirst, outLast);
    }

    Opt<u32> OffsetAtPoint(const Block& block, Point32 point, bool clamp)
    {
        const Layout* layout = block.Layout;
        const u32 count = layout ? (block.LineCount > 0 ? min(layout->LineCount, block.LineCount) : layout->LineCount) : 0;
        if (!layout || count == 0 || block.LineHeight <= 0.0f) return {};
        if (!clamp && !PointInRect(point, block.Viewport)) return {};
        const i64 vrow = Geometry::RowAt(block, (f32)point.Y + block.ScrollY - (f32)block.Top);
        const LineHit hit = LineAtVisualRow(block.Map, vrow, count);
        if (!clamp && (vrow < 0 || vrow >= block.Map.TotalRows() || hit.InGap)) return {};
        if (hit.BeforeFirst) return layout->LineAt(0).Start;
        if (hit.InGap) return layout->LineAt(hit.WrappedLine).VisibleEnd();
        const u32 line = hit.WrappedLine;

        const Line lineInfo = layout->LineAt(line);
        if (lineInfo.Length == 0) return lineInfo.Start;
        if (layout->BoxAt(line).FixedHeight)
        {
            const StyleProvider& styles = layout->Cache->Styles;
            if (!styles.OffsetInRow) return lineInfo.Start;
            return styles.OffsetInRow(styles.Context, block, line, { point.X + (i32)roundf(block.ScrollX), point.Y + (i32)roundf(block.ScrollY) });
        }

        const SArenaTemp scratch = SArena_BeginScratch();
        PreparedLines prepared = {};
        PrepareLines(layout, line, line + 1, &prepared, scratch.Arena, block.Overflow, block.EllipsizedLine);
        ShapedRange range = {};
        Opt<u32> index = {};
        if (GetShapedRange(layout, line, &prepared, &range))
        {
            const VisibleLine visible = ResolveVisibleLine(block, line, range);
            const u32 offset = visible.Range.Length > 0
                ? Shaping::HitTest(*visible.Range.Text, visible.Range.Start, visible.Range.Length, max((f32)point.X + block.ScrollX - visible.Left, 0.0f))
                : visible.Range.Start;
            index = Geometry::SkipHidden(layout, layout->Paragraphs[lineInfo.ParagraphIndex].Start + offset, true);
        }
        ReleasePreparedLines(&prepared);
        SArena_EndScratch(scratch);
        if (clamp && !index) return lineInfo.Start;
        return index;
    }

    u32 IndexAt(const Block& block, Point32 point)
    {
        return OffsetAtPoint(block, point, true).Or(0);
    }

    Opt<u32> LinkAtPoint(const Block& block, const LinkMark* links, u32 linkCount, Point32 point)
    {
        if (!linkCount || !block.Layout || block.LineHeight <= 0.0f) return {};
        const i64 row = Geometry::RowAt(block, (f32)point.Y + block.ScrollY - (f32)block.Top);
        if (row < 0 || row >= (i64)block.LineCount) return {};

        const u32 lineIndex = (u32)row;
        const Line line = block.Layout->LineAt(lineIndex);
        const f32 x = (f32)point.X + block.ScrollX;
        const SArenaTemp scratch = SArena_BeginScratch();
        PreparedLines prepared = {};
        PrepareLines(block.Layout, lineIndex, lineIndex + 1, &prepared, scratch.Arena, block.Overflow, block.EllipsizedLine);
        ShapedRange range = {};
        Opt<u32> hit = {};
        if (GetShapedRange(block.Layout, lineIndex, &prepared, &range))
        {
            const VisibleLine visible = ResolveVisibleLine(block, lineIndex, range);
            for (u32 i = 0; i < linkCount && !hit; i++)
            {
                const u32 start = max(links[i].Start, line.Start);
                const u32 end = min(links[i].Start + links[i].Length, line.Start + visible.Range.Length);
                if (end <= start) continue;
                const f32 x0 = visible.Left + XFromIndex(visible.Range, start - line.Start);
                const f32 x1 = visible.Left + XFromIndex(visible.Range, end - line.Start);
                const f32 padding = (f32)links[i].HorizontalPadding;
                if (x >= min(x0, x1) - padding && x <= max(x0, x1) + padding) hit = links[i].LinkId;
            }
        }
        ReleasePreparedLines(&prepared);
        SArena_EndScratch(scratch);
        return hit;
    }

    Size32 MeasureBlock(LayoutNode* node, const Layout* layout, u32 lineHeight, u32 baseline, Renderer::TextAlign align,
        Constraints constraints, u32 maxLines)
    {
        if (!layout) return {};
        const u32 lineCount = maxLines > 0 ? min(layout->LineCount, maxLines) : layout->LineCount;
        const u32 maxParagraphLines = maxLines > 0 ? min(layout->ParagraphCount, maxLines) : layout->ParagraphCount;
        const u32 height = (u32)layout->HeightOf(lineCount, (f32)lineHeight);
        SetContentMaxSize(node, { (u32)ceilf(UnwrappedContentWidth(layout, maxLines)),
            layout->RowTops ? height : maxParagraphLines * lineHeight });
        SetContentBaseline(node, baseline, height, BaselineAnchorOf(align));
        const u32 width = (u32)ceilf(VisibleContentWidth(layout, maxLines));
        return { constraints.MinContent ? width : min(width, constraints.MaxWidth),
            constraints.MinContent ? height : min(height, constraints.MaxHeight) };
    }

    Block FrameBlock(const Frame& frame, const Rect32& content)
    {
        Block block = {};
        block.Layout = frame.Layout;
        block.Content = content;
        block.Viewport = content;
        block.Top = content.Top;
        block.FirstLine = frame.Multiline ? frame.ScrollLine : 0;
        block.LineCount = frame.Layout ? frame.Layout->LineCount : 0;
        block.LineHeight = frame.Multiline ? (frame.Layout ? frame.Layout->LineHeight : 0.0f) : (f32)(content.Bottom - content.Top);
        block.ScrollX = frame.ScrollX;
        block.ScrollY = frame.ScrollOffsetY;
        block.Align = Renderer::TextAlign::MiddleLeft;
        block.Map = frame.Map.Layout ? frame.Map : BuildLineMap(nullptr, frame.Layout);
        return block;
    }

    namespace
    {
        namespace Painting
        {
            void DrawLineRange(const Layout* layout, u32 lineIndex, const ShapedRange& range, Rect32 rect, Color color,
                Renderer::TextAlign align, Renderer::TextOverflow overflow, const Renderer::Text::PaintSpan* paints, u32 paintCount,
                u8 decorations, bool forceEllipsis = false, Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f)
            {
                const u8 deco = Renderer::Text::SanitizeDecorations(decorations);
                if (!paints || paintCount == 0)
                {
                    return Shaping::DrawShaped(range, rect, color, align, overflow, deco, nullptr, 0, forceEllipsis, decorationColor,
                        decorationThickness);
                }

                const Line line = layout->LineAt(lineIndex);
                const u32 paragraphStart = layout->Paragraphs[line.ParagraphIndex].Start;
                const u32 rangeEnd = paragraphStart + range.Start + range.Length;
                u32 lo = 0;
                u32 hi = paintCount;
                while (lo < hi)
                {
                    const u32 mid = lo + (hi - lo) / 2;
                    if (paints[mid].Start + paints[mid].Length <= line.Start) lo = mid + 1;
                    else hi = mid;
                }
                if (lo >= paintCount || paints[lo].Start >= rangeEnd)
                {
                    return Shaping::DrawShaped(range, rect, color, align, overflow, deco, nullptr, 0, forceEllipsis, decorationColor,
                        decorationThickness);
                }

                const SArenaTemp scratch = SArena_BeginScratch();
                auto* local = SArena_PushArray<Renderer::Text::PaintSpan>(scratch.Arena, paintCount - lo);
                u32 localCount = 0;
                for (u32 i = lo; i < paintCount; i++)
                {
                    if (paints[i].Start >= rangeEnd) break;
                    const u32 start = max(paints[i].Start, line.Start);
                    const u32 end = min(paints[i].Start + paints[i].Length, rangeEnd);
                    if (end > start)
                    {
                        local[localCount++] = { start - paragraphStart, end - start, paints[i].TextColor, paints[i].Decorations,
                            paints[i].DecorationColor, paints[i].DecorationThickness };
                    }
                }
                Shaping::DrawShaped(range, rect, color, align, overflow, deco, local, localCount, forceEllipsis, decorationColor, decorationThickness);
                SArena_EndScratch(scratch);
            }

            void FillLineRange(const Block& block, u32 lineIndex, const VisibleLine& visible, u32 start, u32 end, Color color,
                u16 cornerRadius = 0, u16 padding = 0, bool markNewline = false)
            {
                if (!block.Layout || lineIndex >= block.Layout->LineCount) return;
                const Line line = block.Layout->LineAt(lineIndex);
                const u32 visibleEnd = line.Start + visible.Range.Length;
                const u32 from = max(start, line.Start);
                const u32 to = min(end, visibleEnd);
                const bool pastEnd = markNewline && !visible.Ellipsized && end > visibleEnd;
                if (to < from || (to == from && !pastEnd)) return;

                const f32 x0 = visible.Left + XFromIndex(visible.Range, from - line.Start);
                const f32 x1 = visible.Left + XFromIndex(visible.Range, to - line.Start);
                Rect32 rect = LineRect(block, lineIndex);
                rect.Left = (i32)floorf(min(x0, x1) - (f32)padding);
                rect.Right = (i32)ceilf(max(x0, x1) + (f32)padding);
                if (pastEnd) rect.Right = max(rect.Right, rect.Left + (i32)(block.LineHeight * 0.35f));
                if (rect.Right > rect.Left) Renderer::FillRect(rect, color, cornerRadius, cornerRadius, cornerRadius, cornerRadius);
            }

            void DrawTabArrow(f32 left, f32 right, f32 y, f32 size, Color color)
            {
                const f32 width = right - left;
                const f32 inset = min(size * 0.15f, width * 0.2f);
                const f32 tip = right - inset;
                const f32 head = min(size * 0.18f, width * 0.3f);
                using Kind = Renderer::PathCommandKind;
                const Renderer::PathCommand arrow[] = {
                    { Kind::MoveTo, left + inset, y }, { Kind::LineTo, tip, y },
                    { Kind::MoveTo, tip - head, y - head }, { Kind::LineTo, tip, y }, { Kind::LineTo, tip - head, y + head },
                };
                Renderer::DrawPath({ arrow, LoopUI::ArrayCount(arrow) }, Renderer::PathStyle{}.Stroke(color, max(1.0f, size / 14.0f)));
            }

            Shaping::Range WhitespaceRange(const Layout& layout, u32 lineIndex, Run& run, const PaintLayers& layers)
            {
                const Line line = layout.LineAt(lineIndex);
                const u32 origin = layout.Paragraphs[line.ParagraphIndex].Start;
                u32 start = line.Start;
                u32 end = layout.ConsumedEnd(lineIndex);
                if (layers.Whitespace == TextWhitespaceMode::Selection)
                {
                    start = max(start, layers.SelectionStart);
                    end = min(end, layers.SelectionEnd);
                    if (start >= end) return {};
                }
                else if (layers.Whitespace == TextWhitespaceMode::Trailing)
                {
                    if (!line.HardBreak) return {};
                    if (run.TrailingStart == UINT32_MAX)
                    {
                        run.TrailingStart = run.Request.Length;
                        while (run.TrailingStart && Shaping::IsSpaceOrTab(run.Request.Text[run.TrailingStart - 1])) run.TrailingStart--;
                    }
                    start = max(start, origin + run.TrailingStart);
                }
                return { start - origin, end - origin };
            }

            void DrawWhitespaceMarkers(const Block& block, u32 lineIndex, const VisibleLine& visible, const PaintLayers& layers)
            {
                Run& run = *visible.Range.Text;
                const Shaping::Range range = WhitespaceRange(*block.Layout, lineIndex, run, layers);
                if (range.First >= range.Last) return;

                const f32* carets = run.Shaped.CaretOffsets;
                if (!carets) return;
                const SChar* text = run.Request.Text;
                const f32 origin = visible.Left - visible.Range.Left;
                const f32 left = (f32)block.Viewport.Left + block.ScrollX - origin;
                const f32 right = (f32)block.Viewport.Right + block.ScrollX - origin;
                u32 start = range.First;
                if (!run.Shaped.HasRtl && carets[start] < left)
                {
                    u32 hi = range.Last;
                    while (start < hi)
                    {
                        const u32 mid = start + (hi - start) / 2;
                        if (carets[mid + 1] <= left) start = mid + 1;
                        else hi = mid;
                    }
                }

                const Rect32 row = LineRect(block, lineIndex);
                const f32 y = ((f32)row.Top + (f32)row.Bottom) * 0.5f;
                const f32 size = min((f32)block.Layout->Font.Size, block.LineHeight);
                for (u32 pos = start; pos < range.Last; pos++)
                {
                    if (!run.Shaped.HasRtl && carets[pos] >= right) break;
                    if (!Shaping::IsSpaceOrTab(text[pos])) continue;
                    if (layers.Whitespace == TextWhitespaceMode::Boundary && pos > 0 && pos + 1 < run.Request.Length
                        && !Shaping::IsSpaceOrTab(text[pos - 1]) && !Shaping::IsSpaceOrTab(text[pos + 1])) continue;

                    const f32 x0 = min(carets[pos], carets[pos + 1]);
                    const f32 x1 = max(carets[pos], carets[pos + 1]);
                    if (x1 <= left || x0 >= right || x1 <= x0) continue;
                    if (text[pos] == u'\t') DrawTabArrow(origin + x0, origin + x1, y, size, layers.WhitespaceColor);
                    else
                    {
                        const f32 radius = min((x1 - x0) * 0.3f, max(0.8f, size * 0.065f));
                        Renderer::FillEllipse(origin + (x0 + x1) * 0.5f, y, radius, radius, layers.WhitespaceColor);
                    }
                }
            }

            void FillLineBands(const Block& block, u32 firstLine, u32 lastLine, i32 left, i32 right, const LineBand* bands, u32 bandCount)
            {
                const Layout* layout = block.Layout;
                if (!layout || !bands || bandCount == 0) return;
                for (u32 i = firstLine; i < lastLine; i++)
                {
                    const u32 paragraph = layout->ParagraphAtLine(i);
                    const Rect32 row = LineRect(block, i);
                    for (u32 b = 0; b < bandCount; b++)
                    {
                        if (bands[b].ParagraphIndex == paragraph)
                            Renderer::FillRect({ left, row.Top, right, row.Bottom }, bands[b].Fill);
                    }
                }
            }

            void FillGapBands(const Block& block, i32 left, i32 right)
            {
                const LineMap& map = block.Map;
                if (map.IsIdentity() || block.LineHeight <= 0.0f) return;

                const Rect32 view = block.Viewport;
                if (view.Right <= view.Left || view.Bottom <= view.Top) return;

                i64 firstVRow = 0;
                i64 lastVRow = 0;
                Geometry::VisibleRows(block, &firstVRow, &lastVRow);

                u32 lo = 0, hi = map.GapCount;
                while (lo < hi)
                {
                    const u32 mid = lo + (hi - lo) / 2;
                    const i64 endVRow = (i64)map.GapStartVRow[mid] + (i64)map.Gaps[mid].Rows;
                    if (endVRow <= firstVRow) lo = mid + 1;
                    else hi = mid;
                }

                for (u32 j = lo; j < map.GapCount; j++)
                {
                    const TextLineGap& gap = map.Gaps[j];
                    const i64 startVRow = (i64)map.GapStartVRow[j];
                    if (startVRow >= lastVRow) break;
                    if (!gap.Fill || gap.Fill.Value.A == 0) continue;

                    const i32 topY = RowTop(block, startVRow);
                    const i32 botY = RowTop(block, startVRow + (i64)gap.Rows);
                    if (botY > topY) Renderer::FillRect({ left, topY, right, botY }, gap.Fill.Value);
                }
            }
        }
    }

    void DrawLines(const Block& block, const PreparedLines& prepared, Color color, Renderer::TextOverflow overflow,
        const PaintLayers& layers, u8 decorations)
    {
        const Layout* layout = block.Layout;
        if (!layout || prepared.Layout != layout) return;
        const u32 endLine = prepared.FirstLine + prepared.LineCount;

        if (layers.LineBands && layers.LineBandCount > 0)
        {
            const i32 sx = (i32)floorf(block.ScrollX);
            Painting::FillLineBands(block, prepared.FirstLine, endLine, block.Content.Left + sx, block.Content.Right + sx + 1,
                layers.LineBands, layers.LineBandCount);
        }

        const bool hasSelection = layers.SelectionEnd > layers.SelectionStart;
        const bool drawWhitespace = layers.Whitespace != TextWhitespaceMode::None && layers.WhitespaceColor.A != 0
            && (layers.Whitespace != TextWhitespaceMode::Selection || hasSelection);
        u32 bgCursor = 0;
        for (u32 i = prepared.FirstLine; i < endLine; i++)
        {
            const Line line = layout->LineAt(i);
            const bool forceEllipsis = (i == prepared.EllipsizedLine);
            const bool drawText = line.Length > 0 || forceEllipsis;
            const bool maybeSelection = hasSelection && layers.SelectionEnd > line.Start
                && (line.Length > 0 || forceEllipsis || (layers.MarkSelectionNewline && layers.SelectionStart <= line.Start));
            if (!drawText && !maybeSelection && !drawWhitespace) continue;

            ShapedRange range = {};
            if (!GetShapedRange(layout, i, &prepared, &range)) continue;

            const VisibleLine visible = ResolveVisibleLine(block, i, range);
            const u32 visibleEnd = line.Start + visible.Range.Length;

            if (visible.Range.Length > 0 && layers.Backgrounds && layers.BackgroundCount > 0)
            {
                while (bgCursor < layers.BackgroundCount
                    && layers.Backgrounds[bgCursor].Start + layers.Backgrounds[bgCursor].Length <= line.Start)
                {
                    bgCursor++;
                }
                for (u32 b = bgCursor; b < layers.BackgroundCount; b++)
                {
                    const BackgroundBand& band = layers.Backgrounds[b];
                    if (band.Start >= visibleEnd) break;
                    Painting::FillLineRange(block, i, visible, band.Start, band.Start + band.Length, band.Fill,
                        band.CornerRadius, band.HorizontalPadding);
                }
            }

            if (hasSelection && layers.SelectionStart <= visibleEnd
                && (visible.Range.Length > 0 ? layers.SelectionEnd > line.Start
                                             : (layers.MarkSelectionNewline && !visible.Ellipsized && layers.SelectionEnd > visibleEnd)))
            {
                Painting::FillLineRange(block, i, visible, layers.SelectionStart, layers.SelectionEnd, layers.SelectionColor, 0, 0,
                    layers.MarkSelectionNewline);
            }

            if (drawText)
            {
                Painting::DrawLineRange(layout, i, range, LineRect(block, i), color, block.Align,
                    forceEllipsis ? Renderer::TextOverflow::Ellipsis : overflow, layers.Paints, layers.PaintCount,
                    decorations, forceEllipsis, layers.DecorationColor, layers.DecorationThickness);
            }
            if (drawWhitespace && visible.Range.Text) Painting::DrawWhitespaceMarkers(block, i, visible, layers);
        }
    }

    namespace
    {
        namespace Painting
        {
            constexpr u64 c_caretBlinkUs = 530000;
        }
    }

    void PaintGapBands(const EditRenderData& data, const Rect32& bandBounds, const Rect32& lineOrigin)
    {
        if (!data.Frame.Layout || data.Frame.Map.IsIdentity()) return;

        Renderer::PushClipRect(bandBounds);
        const bool translated = data.Frame.ScrollOffsetY != 0.0f;
        if (translated)
        {
            Renderer::PushMatrix({ 1, 0, 0, 1, 0, -data.Frame.ScrollOffsetY });
        }

        const Block block = FrameBlock(data.Frame, lineOrigin);
        Painting::FillGapBands(block, bandBounds.Left, bandBounds.Right);

        if (translated) Renderer::PopMatrix();
        Renderer::PopClipRect();
    }

    void PaintLineBands(const EditRenderData& data, const Rect32& bandBounds, const Rect32& lineOrigin)
    {
        const Layout* layout = data.Frame.Layout;
        const PaintLayers& layers = data.Highlights;
        if (!layout || !layers.LineBands || layers.LineBandCount == 0) return;

        Renderer::PushClipRect(bandBounds);
        const bool translated = data.Frame.ScrollOffsetY != 0.0f;
        if (translated)
        {
            Renderer::PushMatrix({ 1, 0, 0, 1, 0, -data.Frame.ScrollOffsetY });
        }

        const Block block = FrameBlock(data.Frame, lineOrigin);
        u32 firstLine = 0;
        u32 lastLine = 0;
        VisibleLines(block, &firstLine, &lastLine);
        Painting::FillLineBands(block, firstLine, lastLine, bandBounds.Left, bandBounds.Right, layers.LineBands, layers.LineBandCount);

        if (translated) Renderer::PopMatrix();
        Renderer::PopClipRect();
    }

    void PaintEditContent(const EditRenderData& data, const Rect32& content)
    {
        const Frame& frame = data.Frame;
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

        const Block block = FrameBlock(frame, content);
        u32 firstLine = 0;
        u32 lastLine = 0;
        VisibleLines(block, &firstLine, &lastLine);
        const SArenaTemp scratch = SArena_BeginScratch();
        PreparedLines prepared = {};
        PrepareLines(layout, firstLine, lastLine, &prepared, scratch.Arena);

        PaintLayers layers = data.Highlights;
        layers.LineBands = nullptr;
        layers.LineBandCount = 0;
        if (!layers.DecorationColor) layers.DecorationColor = data.DecorationColor;
        if (layers.DecorationThickness <= 0.0f) layers.DecorationThickness = data.DecorationThickness;
        if (data.Hooks && data.Hooks->Paint) data.Hooks->Paint(data.Hooks->Context, block, firstLine, lastLine, &layers);
        if (hasText && hasSelection && GetLogicalFocus().IsActive(data.EditorIdentity))
        {
            layers.SelectionStart = min(frame.Cursor, frame.Mark);
            layers.SelectionEnd = max(frame.Cursor, frame.Mark);
            layers.SelectionColor = data.Palette.Selection;
            layers.MarkSelectionNewline = frame.Multiline;
        }

        if (hasText)
        {
            DrawLines(block, prepared, data.Palette.Text, Renderer::TextOverflow::Visible, layers, data.Decorations);
        }
        if (!hasText && frame.Placeholder)
        {
            u32 placeholderLength = (u32)SStr_Length(frame.Placeholder);
            Renderer::DrawString(SString_Make(GetArena(), placeholderLength + 1, frame.Placeholder, placeholderLength),
                LineRect(block, 0), data.Palette.Placeholder, layout->Font, block.Align,
                Renderer::TextOverflow::Visible, data.Decorations, data.DecorationColor, data.DecorationThickness);
        }

        if (GetKeyboardFocus().IsActive(data.EditorIdentity))
        {
            const u64 nowUs = UI::GetFrameTimeUs();
            const u64 sinceLastUs = nowUs - frame.LastActivityTimeUs;
            const bool drawnAsText = !layout->BoxAt(CaretFromIndex(layout, frame.Cursor, &prepared).LineIndex).FixedHeight;
            const bool caretVisible = drawnAsText && ((sinceLastUs / Painting::c_caretBlinkUs) % 2) == 0;
            if (caretVisible)
            {
                Renderer::FillRect(CaretRect(block, frame.Cursor, &prepared), data.Palette.Caret);
            }

            UI::RequestFrameAfter(Painting::c_caretBlinkUs - (sinceLastUs % Painting::c_caretBlinkUs));
        }
        ReleasePreparedLines(&prepared);
        SArena_EndScratch(scratch);
        if (translated) Renderer::PopMatrix();
        Renderer::PopClipRect();
    }

    void PaintEdit(const EditRenderData& data, const Rect32& content)
    {
        PaintGapBands(data, content, content);
        PaintLineBands(data, content, content);
        PaintEditContent(data, content);
    }

    Palette PaletteFor(Color text)
    {
        return { text, Theme::GetColor(Theme::ColorToken::TextMuted),
            Theme::GetColor(Theme::ColorToken::Selection), Theme::GetColor(Theme::ColorToken::Text) };
    }

    namespace
    {
        namespace Navigation
        {
            u32 CaretStop(const Layout* layout, u32 index, bool forward, u32 fallback)
            {
                if (!layout || layout->LineCount == 0) return fallback;
                u32 lineIndex = Geometry::LineIndexFromIndex(layout, index);
                if (!forward && lineIndex > 0 && layout->LineAt(lineIndex).Start == index) lineIndex--;
                const Line line = layout->LineAt(lineIndex);
                const u32 lineEnd = line.VisibleEnd();
                if (forward ? (index < line.Start || index >= lineEnd) : (index <= line.Start || index > lineEnd)) return fallback;

                const u32 paragraphStart = layout->Paragraphs[line.ParagraphIndex].Start;
                const u32 position = index - paragraphStart;
                const u32 low = line.Start - paragraphStart;
                const u32 high = lineEnd - paragraphStart;
                u32 result = fallback;
                const SArenaTemp scratch = SArena_BeginScratch();
                Flow::ShapedRangeLease lease = {};
                if (Flow::AcquireShapedRange(layout, lineIndex, nullptr, scratch.Arena, &lease) && lease.Range.Text)
                {
                    const u32 stop = forward
                        ? min(Shaping::NextBoundary(*lease.Range.Text, position), high)
                        : max(Shaping::BoundaryBefore(*lease.Range.Text, position - 1), low);
                    if (forward ? stop > position : stop < position) result = paragraphStart + stop;
                }
                Flow::ReleaseShapedRange(&lease);
                SArena_EndScratch(scratch);
                return result;
            }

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

            u32 StepCharacter(const SelectionText& text, u32 index, bool forward)
            {
                const u32 length = text.Length;
                if (forward ? index >= length : index == 0) return index;
                u32 next = forward ? index + 1 : index - 1;
                if (next > 0 && next < length && SChar_IsHighSurrogate(text.Text[next - 1]) && SChar_IsLowSurrogate(text.Text[next]))
                {
                    next = forward ? next + 1 : next - 1;
                }
                const Layout* layout = text.Layout;
                if (!layout || layout->Text != text.Text || layout->TextLength != length) return next;
                return CaretStop(layout, index, forward, next);
            }

            u32 VerticalTarget(const Layout& layout, u32 line, bool down, f32 page)
            {
                const u32 last = layout.LineCount - 1;
                if (!layout.RowTops)
                {
                    const u32 step = (u32)max(1.0f, floorf(page / max(layout.LineHeight, 1.0f)));
                    return down ? min(line + step, last) : line - min(line, step);
                }
                const u32* tops = layout.RowTops;
                const u32 distance = (u32)max(0.0f, page);
                u32 target = down ? layout.RowAtPixel(tops[line] + distance) : layout.RowAtPixel(tops[line] - min(tops[line], distance));
                if (down) target = max(target, min(line + 1, last));
                else target = min(target, line ? line - 1 : 0);
                const auto collapsed = [&](u32 row) { return tops[row] == tops[row + 1]; };
                while (collapsed(target) && target != (down ? last : 0)) down ? ++target : --target;
                return collapsed(target) ? line : target;
            }

            void MoveVertical(Selection* selection, const SelectionText& text, i8 deltaY, Input::Unit unit, bool keepMark)
            {
                const Layout* layout = text.Layout;
                if (!layout || layout->LineCount == 0) return;

                const u32 line = Geometry::LineIndexFromIndex(layout, selection->Cursor);
                if (!selection->DesiredXValid)
                {
                    selection->DesiredX = CaretFromIndex(layout, selection->Cursor).X;
                    selection->DesiredXValid = true;
                }

                const u32 target = VerticalTarget(*layout, line, deltaY > 0, unit == Input::Unit::Page ? text.ViewportHeight : 0.0f);

                if (deltaY < 0 && line == 0)
                {
                    selection->Cursor = 0;
                    selection->DesiredXValid = false;
                }
                else if (deltaY > 0 && line + 1 == layout->LineCount)
                {
                    selection->Cursor = text.Length;
                    selection->DesiredXValid = false;
                }
                else
                {
                    selection->Cursor = Geometry::IndexFromLineX(layout, target, selection->DesiredX);
                }

                if (!keepMark) selection->Mark = selection->Cursor;
            }

            void MoveToLineEdge(Selection* selection, const SelectionText& text, i8 direction)
            {
                if (!text.Multiline || !text.Layout)
                {
                    selection->Cursor = direction > 0 ? text.Length : 0;
                    return;
                }
                const u32 line = Geometry::LineIndexFromIndex(text.Layout, selection->Cursor);
                selection->Cursor = direction > 0 ? Geometry::LineEnd(text.Layout, line) : Geometry::LineStart(text.Layout, line);
            }

            void SelectWordAt(Selection* selection, const SelectionText& text, u32 index)
            {
                if (!selection || !text.Text || text.Length == 0) return;
                if (text.Masked) return Select(selection, text.Length, 0, text.Length);
                u32 start = 0;
                u32 end = 0;
                FindWordAtPosition(text.Text, text.Length, min(index, text.Length - 1), text.Multiline, &start, &end);
                Select(selection, end, start, text.Length);
            }

            void SelectLineAt(Selection* selection, const SelectionText& text, u32 index)
            {
                if (!text.Layout) return Select(selection, text.Length, 0, text.Length);
                const u32 line = Geometry::LineIndexFromIndex(text.Layout, index);
                Select(selection, Geometry::LineEnd(text.Layout, line), Geometry::LineStart(text.Layout, line), text.Length);
            }

            void Navigate(Selection* selection, const Input::NavigateInfo& navigate, const SelectionText& text)
            {
                if (!selection) return;
                const bool keepMark = navigate.KeepMark;
                const i8 dx = navigate.DeltaX;
                const i8 dy = navigate.DeltaY;
                const u32 length = text.Length;

                if (dx != 0)
                {
                    switch (navigate.DeltaUnit)
                    {
                    case Input::Unit::Char:
                        if (!keepMark && !selection->IsEmpty()) selection->Cursor = dx > 0 ? selection->High() : selection->Low();
                        else selection->Cursor = StepCharacter(text, selection->Cursor, dx > 0);
                        break;
                    case Input::Unit::Word:
                        if (text.Masked) selection->Cursor = dx > 0 ? length : 0;
                        else selection->Cursor = dx > 0 ? FindWordBoundaryRight(text.Text, length, selection->Cursor, text.Multiline)
                                                        : FindWordBoundaryLeft(text.Text, length, selection->Cursor, text.Multiline);
                        break;
                    case Input::Unit::Line:
                        MoveToLineEdge(selection, text, dx);
                        break;
                    case Input::Unit::Document:
                        selection->Cursor = dx > 0 ? length : 0;
                        break;
                    default:
                        break;
                    }

                    selection->Cursor = Geometry::SkipHidden(text.Layout, selection->Cursor, dx > 0 || navigate.DeltaUnit == Input::Unit::Line);
                    selection->DesiredXValid = false;
                    if (!keepMark) selection->Mark = selection->Cursor;
                }

                if (dy != 0 && text.Multiline) MoveVertical(selection, text, dy, navigate.DeltaUnit, keepMark);
                else if (dx == 0 && !keepMark) selection->Mark = selection->Cursor;
            }
        }
    }

    void Select(Selection* selection, u32 cursor, u32 mark, u32 length)
    {
        if (!selection) return;
        selection->Cursor = min(cursor, length);
        selection->Mark = min(mark, length);
        selection->DesiredXValid = false;
    }

    void ApplyPointer(Selection* selection, const ElementResult& result, const SelectionText& text, u32 hit, bool selectLineOnTripleClick)
    {
        if (!selection) return;
        if (result.MouseTripleClicked(::Input::PointerButton::Left))
        {
            if (selectLineOnTripleClick) Navigation::SelectLineAt(selection, text, hit);
            else Select(selection, text.Length, 0, text.Length);
        }
        else if (result.MouseDoubleClicked(::Input::PointerButton::Left))
            Navigation::SelectWordAt(selection, text, hit);
        else if (result.Flags & LeftPressed)
            Select(selection, hit, (result.Modifiers & ::Input::Modifier::Shift) != 0 ? selection->Mark : hit, text.Length);

        if ((result.Flags & LeftDragging) && !(result.Flags & LeftPressed)) Select(selection, hit, selection->Mark, text.Length);
    }

    void CopySelection(const Selection& selection, const SelectionText& text)
    {
        if (selection.IsEmpty() || text.Masked || !text.Text) return;
        const u32 start = min(selection.Low(), text.Length);
        const u32 end = min(selection.High(), text.Length);
        if (end > start) Clipboard::SetText(text.Text + start, end - start);
    }

    namespace
    {
        namespace Spans
        {
            template <typename T>
            bool OptEqual(Opt<T> a, Opt<T> b)
            {
                return (bool)a == (bool)b && (!a || a.Value == b.Value);
            }

            struct SweepEvent
            {
                u32 Pos = 0;
                u32 SpanIndex = 0;
                u8 IsStart = 0;
            };

            void InsertActiveSorted(u32* active, u32* activeCount, u32 spanIndex)
            {
                u32 count = *activeCount;
                u32 pos = count;
                while (pos > 0 && active[pos - 1] > spanIndex)
                {
                    active[pos] = active[pos - 1];
                    pos--;
                }
                active[pos] = spanIndex;
                *activeCount = count + 1;
            }

            void RemoveActiveSorted(u32* active, u32* activeCount, u32 spanIndex)
            {
                u32 count = *activeCount;
                for (u32 i = 0; i < count; i++)
                {
                    if (active[i] != spanIndex) continue;
                    for (u32 j = i + 1; j < count; j++) active[j - 1] = active[j];
                    *activeCount = count - 1;
                    return;
                }
            }
        }
    }

    SpanInput SpanFrom(const TextHighlight& highlight)
    {
        return {
            .Start = highlight.Start,
            .Length = highlight.Length,
            .TextColor = highlight.TextColor,
            .BackgroundColor = highlight.BackgroundColor,
            .DecorationColor = highlight.DecorationColor,
            .DecorationThickness = highlight.DecorationThickness,
            .Decorations = highlight.Decorations,
            .CornerRadius = highlight.CornerRadius,
            .HorizontalPadding = highlight.HorizontalPadding,
        };
    }

    void FlattenSpans(SArena* arena, u32 rangeStart, u32 rangeEnd, const Renderer::FontSpec& baseFont,
        Opt<Color> defaultLinkColor, const SpanInput* spans, u32 spanCount, bool collectStyles, FlattenedSpans* out)
    {
        if (!out) return;
        *out = {};
        if (!arena || !spans || spanCount == 0 || rangeEnd <= rangeStart) return;
        const u8 baseItalic = baseFont.IsItalic() ? Renderer::FontStyle_Italic : Renderer::FontStyle_None;
        const Renderer::FontWeight baseWeight = (Renderer::FontWeight)baseFont.ResolvedWeight();
        const u8 baseFeatures = baseFont.ResolvedFeatures();
        const f32 baseSpacing = baseFont.ResolvedLetterSpacing();

        const SArenaTemp scratch = SArena_BeginScratch(arena);
        Spans::SweepEvent* events = SArena_PushArray<Spans::SweepEvent>(scratch.Arena, spanCount * 2);
        u32 eventCount = 0;
        for (u32 i = 0; i < spanCount; i++)
        {
            const SpanInput& span = spans[i];
            if (span.Length == 0 || span.Start >= rangeEnd) continue;
            const u64 rawEnd = (u64)span.Start + span.Length;
            if (rawEnd <= rangeStart) continue;
            const u32 start = max(span.Start, rangeStart);
            const u32 end = rawEnd > rangeEnd ? rangeEnd : (u32)rawEnd;
            events[eventCount++] = { start, i, 1 };
            events[eventCount++] = { end, i, 0 };
        }
        if (eventCount == 0)
        {
            SArena_EndScratch(scratch);
            return;
        }

        SArray_Sort(events, eventCount, [](const Spans::SweepEvent& a, const Spans::SweepEvent& b) {
            if (a.Pos != b.Pos) return a.Pos < b.Pos;
            if (a.IsStart != b.IsStart) return a.IsStart < b.IsStart;
            return a.SpanIndex < b.SpanIndex;
        });

        u32 uniquePositions = 1;
        for (u32 i = 1; i < eventCount; i++)
            if (events[i].Pos != events[i - 1].Pos) uniquePositions++;
        const u32 maxPieces = uniquePositions - 1;

        auto* styles = collectStyles ? SArena_PushArray<Renderer::Text::StyleSpan>(arena, maxPieces) : nullptr;
        auto* paints = SArena_PushArray<Renderer::Text::PaintSpan>(arena, maxPieces);
        auto* backgrounds = SArena_PushArray<BackgroundBand>(arena, maxPieces);
        auto* links = collectStyles ? SArena_PushArray<LinkMark>(arena, maxPieces) : nullptr;
        u32 styleCount = 0;
        u32 paintCount = 0;
        u32 backgroundCount = 0;
        u32 linkCount = 0;
        bool lastPaintHadLink = false;

        u32* active = SArena_PushArray<u32>(scratch.Arena, spanCount);
        u32 activeCount = 0;

        u32 e = 0;
        while (e < eventCount)
        {
            const u32 pos = events[e].Pos;
            while (e < eventCount && events[e].Pos == pos)
            {
                if (events[e].IsStart) Spans::InsertActiveSorted(active, &activeCount, events[e].SpanIndex);
                else Spans::RemoveActiveSorted(active, &activeCount, events[e].SpanIndex);
                e++;
            }
            if (e >= eventCount || activeCount == 0) continue;

            const u32 start = pos;
            const u32 end = events[e].Pos;

            Opt<Color> textColor = {};
            Opt<Color> backgroundColor = {};
            Opt<Color> decorationColor = {};
            f32 decorationThickness = 0.0f;
            Opt<u8> fontStyle = {};
            Opt<Renderer::FontWeight> fontWeight = {};
            Opt<u8> fontFeatures = {};
            Opt<f32> letterSpacing = {};
            Opt<u8> decorations = {};
            Font::Family fontFamily = {};
            u16 fontSize = 0;
            u16 cornerRadius = 0;
            u16 horizontalPadding = 0;
            Opt<u32> linkId = {};

            for (u32 k = 0; k < activeCount; k++)
            {
                const SpanInput& span = spans[active[k]];
                if (span.TextColor) textColor = span.TextColor;
                if (span.BackgroundColor) backgroundColor = span.BackgroundColor;
                if (span.DecorationColor) decorationColor = span.DecorationColor;
                if (span.DecorationThickness > 0.0f) decorationThickness = Renderer::SanitizeDecorationThickness(span.DecorationThickness);
                if (span.FontStyle)
                {
                    if (span.FontStyle.Value == Renderer::FontStyle_None)
                    {
                        fontStyle = Renderer::FontStyle_None;
                        fontWeight = Renderer::FontWeight::Regular;
                    }
                    else
                    {
                        if (span.FontStyle.Value & Renderer::FontStyle_Italic) fontStyle = Renderer::FontStyle_Italic;
                        if (span.FontStyle.Value & Renderer::FontStyle_Bold) fontWeight = Renderer::FontWeight::Bold;
                    }
                }
                if (span.FontWeight && span.FontWeight.Value != Renderer::FontWeight::Default)
                {
                    fontWeight = Renderer::SanitizeFontWeight(span.FontWeight.Value);
                }
                if (collectStyles && span.FontFeatures) fontFeatures = Renderer::SanitizeFontFeatures(span.FontFeatures.Value);
                if (collectStyles && span.LetterSpacing) letterSpacing = Renderer::SanitizeLetterSpacing(span.LetterSpacing.Value);
                if (span.Decorations) decorations = (u8)(decorations.Or(Renderer::TextDecoration_None) | span.Decorations.Value);
                if (collectStyles && span.FontFamily) fontFamily = span.FontFamily;
                if (collectStyles && span.FontSize > 0) fontSize = span.FontSize;
                if (span.CornerRadius > 0) cornerRadius = span.CornerRadius;
                if (span.HorizontalPadding > 0) horizontalPadding = span.HorizontalPadding;
                if (collectStyles && span.LinkId) linkId = span.LinkId;
            }

            const u8 resolvedFontStyle =
                ((fontStyle.Or(baseItalic) & Renderer::FontStyle_Italic) != 0) ? Renderer::FontStyle_Italic : Renderer::FontStyle_None;
            const Renderer::FontWeight resolvedFontWeight = fontWeight.Or(baseWeight);
            const u8 resolvedFeatures = fontFeatures.Or(baseFeatures);
            const f32 resolvedSpacing = letterSpacing.Or(baseSpacing);
            if (linkId && !textColor && defaultLinkColor) textColor = defaultLinkColor;

            if (collectStyles && (resolvedFontStyle != baseItalic || resolvedFontWeight != baseWeight || fontFamily || fontSize
                || resolvedFeatures != baseFeatures || resolvedSpacing != baseSpacing))
            {
                styles[styleCount++] = { start, end - start,
                    { fontFamily, fontSize, resolvedFontStyle, resolvedFontWeight, resolvedFeatures,
                        baseFont.ResolvedTabSpaces(), resolvedSpacing } };
            }

            u32 paintIndex = UINT32_MAX;
            if (textColor || decorations || decorationColor || decorationThickness > 0.0f || linkId)
            {
                const Opt<u8> paintDecorations =
                    decorations ? Opt<u8>(Renderer::Text::SanitizeDecorations(decorations.Value)) : Opt<u8>{};
                Renderer::Text::PaintSpan* previous = (!linkId && !lastPaintHadLink && paintCount > 0) ? &paints[paintCount - 1] : nullptr;
                if (previous && previous->Start + previous->Length == start && Spans::OptEqual(previous->TextColor, textColor)
                    && Spans::OptEqual(previous->Decorations, paintDecorations) && Spans::OptEqual(previous->DecorationColor, decorationColor)
                    && previous->DecorationThickness == decorationThickness)
                {
                    previous->Length += end - start;
                    paintIndex = paintCount - 1;
                }
                else
                {
                    paintIndex = paintCount;
                    paints[paintCount++] = { start, end - start, textColor, paintDecorations, decorationColor, decorationThickness };
                    lastPaintHadLink = (bool)linkId;
                }
            }

            if (linkId)
            {
                links[linkCount++] = { start, end - start, linkId.Value, paintIndex, horizontalPadding };
            }

            if (backgroundColor)
            {
                BackgroundBand* previous = backgroundCount ? &backgrounds[backgroundCount - 1] : nullptr;
                if (previous && previous->Start + previous->Length == start && previous->Fill == backgroundColor.Value
                    && previous->CornerRadius == cornerRadius && previous->HorizontalPadding == horizontalPadding)
                {
                    previous->Length += end - start;
                }
                else
                {
                    backgrounds[backgroundCount++] = { start, end - start, backgroundColor.Value, cornerRadius, horizontalPadding };
                }
            }
        }

        out->Styles = styles;
        out->StyleCount = styleCount;
        out->Paints = paints;
        out->PaintCount = paintCount;
        out->Backgrounds = backgrounds;
        out->BackgroundCount = backgroundCount;
        out->Links = links;
        out->LinkCount = linkCount;
        SArena_EndScratch(scratch);
    }

    namespace
    {
        namespace Spans
        {
            template <typename T, u32 Cap>
            struct ScratchList
            {
                struct Chunk
                {
                    Chunk* Next = nullptr;
                    u32 Count = 0;
                    T Items[Cap];
                };
                Chunk* Head = nullptr;
                Chunk* Tail = nullptr;
                u32 Count = 0;

                void Push(SArena* arena, const T& item)
                {
                    if (!Tail || Tail->Count == Cap)
                    {
                        Chunk* chunk = SArena_PushArray<Chunk>(arena, 1);
                        chunk->Next = nullptr;
                        chunk->Count = 0;
                        if (Tail) Tail->Next = chunk;
                        else Head = chunk;
                        Tail = chunk;
                    }
                    Tail->Items[Tail->Count++] = item;
                    Count++;
                }

                T* CopyTo(SArena* arena) const
                {
                    T* out = SArena_PushArray<T>(arena, Count);
                    u32 offset = 0;
                    for (const Chunk* chunk = Head; chunk; chunk = chunk->Next)
                    {
                        memcpy(out + offset, chunk->Items, (size_t)chunk->Count * sizeof(T));
                        offset += chunk->Count;
                    }
                    return out;
                }
            };

            struct HighlightCollector
            {
                SArena* Scratch = nullptr;
                u32 RangeStart = 0;
                u32 RangeEnd = 0;
                u32 FirstLine = 0;
                u32 LastLine = 0;
                ScratchList<SpanInput, 64> Spans = {};
                ScratchList<LineBand, 32> Lines = {};

                static void AddSpan(void* context, const TextHighlight& h)
                {
                    auto* self = (HighlightCollector*)context;
                    if (h.Length == 0 || self->RangeEnd <= self->RangeStart || h.Start >= self->RangeEnd) return;
                    const u64 rawEnd = (u64)h.Start + h.Length;
                    if (rawEnd > self->RangeStart) self->Spans.Push(self->Scratch, SpanFrom(h));
                }

                static void AddLine(void* context, u32 lineIndex, Color color)
                {
                    auto* self = (HighlightCollector*)context;
                    if (color.A == 0 || lineIndex < self->FirstLine || lineIndex >= self->LastLine) return;
                    self->Lines.Push(self->Scratch, { lineIndex, color });
                }
            };
        }
    }

    void CollectEditHighlights(EditRenderData* data, const State* edit, f32 viewportHeight,
        TextHighlightCallback callback, void* userData)
    {
        if (!data) return;
        data->Highlights = {};
        const Layout* layout = data->Frame.Layout;
        if (!edit || !layout || !callback) return;

        const f32 visHeight = viewportHeight > 0.0f
            ? viewportHeight + layout->LineHeight * 2.0f
            : max(layout->LineHeight, 1.0f) * 64.0f;
        Block visBlock = FrameBlock(data->Frame, { 0, 0, 1, max(1, (i32)ceilf(visHeight)) });
        visBlock.LineHeight = layout->LineHeight;
        visBlock.ScrollY = max(0.0f, visBlock.ScrollY);

        u32 firstVis = 0;
        u32 lastVis = 0;
        VisibleLines(visBlock, &firstVis, &lastVis);

        u32 rangeStart = 0;
        u32 rangeEnd = 0;
        u32 firstLogical = 0;
        u32 lastLogical = 0;
        if (firstVis < lastVis)
        {
            const Line first = layout->LineAt(firstVis);
            const Line last = layout->LineAt(lastVis - 1);
            rangeStart = first.Start;
            rangeEnd = last.VisibleEnd();
            firstLogical = first.ParagraphIndex;
            lastLogical = last.ParagraphIndex + 1;
        }

        const SArenaTemp scratch = SArena_BeginScratch();
        Spans::HighlightCollector collector = {};
        collector.Scratch = scratch.Arena;
        collector.RangeStart = rangeStart;
        collector.RangeEnd = rangeEnd;
        collector.FirstLine = firstLogical;
        collector.LastLine = lastLogical;

        TextHighlightSink sink = {};
        sink._Context = &collector;
        sink._Add = Spans::HighlightCollector::AddSpan;
        sink._AddLineBackground = Spans::HighlightCollector::AddLine;

        const TextVisibleRange visible = {
            .Text = layout->Text,
            .TextLength = layout->TextLength,
            .Start = rangeStart,
            .Length = rangeEnd - rangeStart,
            .FirstLine = firstLogical,
            .LastLine = lastLogical,
            .Revision = GetRevision(edit),
        };
        callback(userData, visible, &sink);

        if (collector.Spans.Count > 0)
        {
            FlattenedSpans flattened = {};
            FlattenSpans(GetArena(), rangeStart, rangeEnd, layout->Font, {},
                collector.Spans.CopyTo(scratch.Arena), collector.Spans.Count, false, &flattened);
            data->Highlights.Paints = flattened.Paints;
            data->Highlights.PaintCount = flattened.PaintCount;
            data->Highlights.Backgrounds = flattened.Backgrounds;
            data->Highlights.BackgroundCount = flattened.BackgroundCount;
        }
        if (collector.Lines.Count > 0)
        {
            data->Highlights.LineBands = collector.Lines.CopyTo(GetArena());
            data->Highlights.LineBandCount = collector.Lines.Count;
        }
        SArena_EndScratch(scratch);
    }

    void ResetEdits(State* state)
    {
        if (state->Doc.Edits) state->Doc.Edits->Count = 0;
    }

    Opt<u32> EditsSince(const State* state, u64 sinceRevision, TextEditDelta* out, u32 capacity)
    {
        if (!state || !state->Doc.Edits) return {};
        const EditLog& log = *state->Doc.Edits;
        const u64 current = state->Doc.Revision;
        if (sinceRevision > current) return {};
        const u64 count = current - sinceRevision;
        if (count > log.Count || count > capacity || (count && !out)) return {};
        for (u32 i = 0; i < count; i++) out[i] = log.Records[(sinceRevision + i + 1) % EditLog::Capacity];
        return (u32)count;
    }

    namespace
    {
        namespace Editing
        {
            SelectionText TextOf(State* state, const Layout* layout, f32 viewportHeight = 0.0f)
            {
                Content::EnsureContent(state);
                SelectionText text = {};
                text.Text = state->Doc.Buffer.Data->Base;
                text.Length = state->Doc.Buffer.Data->Length;
                text.Layout = layout;
                text.ViewportHeight = viewportHeight;
                text.Multiline = state->Configuration.Multiline;
                text.Masked = state->Configuration.Masked;
                return text;
            }

            constexpr u32 c_undoMax = 128;
            constexpr size_t c_undoRecordsBytes = (size_t)c_undoMax * sizeof(UndoRecord);
            constexpr u32 c_undoInsertSlack = 64;
            constexpr u64 c_undoCoalesceWindowUs = 2000000;
            constexpr size_t c_undoMaxRecordBytes = 1u * 1024u * 1024u;

            SChar* CopyUndoText(SArena* arena, const SChar* text, u32 length, u32 capacity)
            {
                if (capacity == 0) return nullptr;
                SChar* copy = SArena_PushArrayRaw<SChar>(arena, capacity);
                SStr_CopyRaw(copy, text, length);
                return copy;
            }

            SArena* EnsureUndoArena(EditHistory& history, size_t recordBytes)
            {
                const size_t budget = c_undoRecordsBytes + history.UndoBudgetBytes;
                if (history.Arena && !history.Records)
                    history.Records = SArena_PushArray<UndoRecord>(history.Arena, c_undoMax);
                if (history.Arena && history.Arena->Used + recordBytes <= budget) return history.Arena;

                SArena* next = SArena_Create({ .Name = "text undo", .Reserve = budget, .Trim = SArenaTrim::Decommit });
                UndoRecord* nextRecords = SArena_PushArray<UndoRecord>(next, c_undoMax);
                for (u32 i = 0; i < history.RecordCount; i++)
                {
                    nextRecords[i] = history.Records[i];
                    UndoRecord& record = nextRecords[i];
                    record.Removed = CopyUndoText(next, record.Removed, record.RemovedLength, record.RemovedLength);
                    record.InsertedCapacity = record.InsertedLength;
                    record.Inserted = CopyUndoText(next, record.Inserted, record.InsertedLength, record.InsertedLength);
                    record.Coalescable = false;
                }

                if (history.Arena) SArena_Trim(next, next->Used);
                SArena_Release(history.Arena);
                history.Arena = next;
                history.Records = nextRecords;
                return next;
            }

            size_t RecordBytes(const UndoRecord& record)
            {
                return ((size_t)record.RemovedLength + record.InsertedCapacity) * sizeof(SChar);
            }

            void PushRecord(EditHistory& history, u32 start, const SChar* removed, u32 removedLength, const SChar* inserted, u32 insertedLength,
                const Selection& before, const Selection& after, bool coalescable)
            {
                const u64 nowUs = UI::GetFrameTimeUs();

                if (coalescable && removedLength == 0 && insertedLength > 0 && history.RecordPosition > 0
                    && history.RecordPosition == history.RecordCount)
                {
                    UndoRecord& previous = history.Records[history.RecordCount - 1];
                    if (previous.Coalescable && previous.Start + previous.InsertedLength == start
                        && previous.InsertedLength + insertedLength <= previous.InsertedCapacity
                        && nowUs - previous.TimeUs <= c_undoCoalesceWindowUs)
                    {
                        SStr_CopyRaw(previous.Inserted + previous.InsertedLength, inserted, insertedLength);
                        previous.InsertedLength += insertedLength;
                        previous.CursorAfter = after.Cursor;
                        previous.MarkAfter = after.Mark;
                        previous.TimeUs = nowUs;
                        return;
                    }
                }

                history.RecordCount = history.RecordPosition;

                u32 insertedCapacity = insertedLength;
                if (coalescable && removedLength == 0) insertedCapacity += c_undoInsertSlack;

                const size_t recordBytes = ((size_t)removedLength + insertedCapacity) * sizeof(SChar);
                if (recordBytes > c_undoMaxRecordBytes || recordBytes > history.UndoBudgetBytes)
                {
                    Content::ClearHistory(history);
                    return;
                }

                u32 drop = history.RecordCount == c_undoMax ? 1 : 0;
                size_t liveBytes = 0;
                for (u32 i = drop; i < history.RecordCount; i++) liveBytes += RecordBytes(history.Records[i]);
                while (drop < history.RecordCount && liveBytes + recordBytes > history.UndoBudgetBytes)
                {
                    liveBytes -= RecordBytes(history.Records[drop++]);
                }
                history.RecordCount -= drop;
                if (drop && history.RecordCount)
                    memmove(history.Records, history.Records + drop, (size_t)history.RecordCount * sizeof(UndoRecord));

                SArena* arena = EnsureUndoArena(history, recordBytes);
                UndoRecord& record = history.Records[history.RecordCount++];
                record = {};
                record.Start = start;
                record.Removed = CopyUndoText(arena, removed, removedLength, removedLength);
                record.RemovedLength = removedLength;
                record.Inserted = CopyUndoText(arena, inserted, insertedLength, insertedCapacity);
                record.InsertedLength = insertedLength;
                record.InsertedCapacity = insertedCapacity;
                record.CursorBefore = before.Cursor;
                record.MarkBefore = before.Mark;
                record.CursorAfter = after.Cursor;
                record.MarkAfter = after.Mark;
                record.TimeUs = nowUs;
                record.Coalescable = coalescable;
                history.RecordPosition = history.RecordCount;
            }

            u32 ResolveInsertLength(State* state, u32 postDeleteLength, const SChar* text, u32 length)
            {
                SString buffer = state->Doc.Buffer;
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

            void DetachPaintedText(State* state)
            {
                const SString buffer = state->Doc.Buffer;
                const Layout* layout = state->Flow.Current;
                const bool reuse = state->Configuration.DocumentEditor && Flow::LayoutMatchesText(state) && !layout->SpanCount
                    && !state->Styles.Resolve;
                const Content::RetiredLayout* retired = Content::RetireLiveLayoutAndContent(state);
                Content::EnsureContent(state);
                S_FAIL_IF(!Content::ReserveForLoad(state, buffer.Data->Length));
                SString_InsertRange(state->Doc.Buffer, 0, buffer.Data->Base, buffer.Data->Length);
                if (!reuse) return;

                FlowCache& flow = state->Flow;
                flow = retired->Flow;
                flow.Lines = {};
                Flow::AllocateLayout(&flow, nullptr, 0, true);
                if (layout->StoredLines)
                {
                    Content::ReserveRows(&flow.Lines, layout->LineCount, "text rows");
                    memcpy(flow.Lines.Data, layout->StoredLines, (size_t)layout->LineCount * sizeof(Line));
                    flow.Lines.Count = layout->LineCount;
                }
                Content::ReserveRows(&state->Doc.Paragraphs, layout->ParagraphCount, "text paragraphs");
                state->Doc.Paragraphs.Count = layout->ParagraphCount;
                memcpy(state->Doc.Paragraphs.Data, layout->Paragraphs, (size_t)layout->ParagraphCount * sizeof(Paragraph));
                ParagraphCache& cache = *flow.Current->Cache;
                const ParagraphCache& source = *layout->Cache;
                Content::ReserveRows(&cache.Entries, layout->ParagraphCount, "text shapes");
                cache.Entries.Count = layout->ParagraphCount;
                for (u32 i = 0; i < layout->ParagraphCount; ++i)
                {
                    cache[i] = source[i];
                    cache[i].Reflow = nullptr;
                    Shaping::AddRef(cache[i].Retained);
                }
                cache.Count = source.Count;
                cache.RetainedBytes = source.RetainedBytes;
                memcpy(cache.Indices, source.Indices, (size_t)source.Count * sizeof(u32));
                *flow.Current = *layout;
                flow.Current->Cache = &cache;
                flow.Current->Text = state->Doc.Buffer.Data->Base;
                flow.Current->Paragraphs = state->Doc.Paragraphs.Data;
                flow.Current->StoredLines = flow.Lines.Data;
                state->Doc.IndexedRevision = SString_Revision(state->Doc.Buffer);
            }

            void ApplyReplacement(State* state, u32 start, u32 end, const SChar* text, u32 length)
            {
                if (UI::Internal::IsFrameDataActive() && state->PaintedFrame == UI::GetCurrentFrame())
                    DetachPaintedText(state);
                Document& doc = state->Doc;
                if (state->Configuration.DocumentEditor || doc.Paragraphs.Count)
                {
                    Content::EnsureParagraphs(state);
                    const TextEditDelta delta = Content::UpdateParagraphs(doc, start, end, text, length);
                    if (Layout* layout = state->Flow.Current)
                    {
                        const u32 first = delta.StartLine;
                        const u32 oldEnd = first + delta.OldLineCount + 1;
                        const u32 newEnd = first + delta.NewLineCount + 1;
                        Flow::MarkDirty(state->Flow, first, oldEnd, newEnd, doc.Paragraphs.Count);
                        Flow::ReplaceShapes(layout, doc.Paragraphs, first, oldEnd, newEnd);
                    }
                }
                SStringInternal::ReplaceRange(doc.Buffer, start, end, text, length);
                if (state->Configuration.DocumentEditor && length < end - start) Content::TrimDocument(state);
                doc.IndexedRevision = SString_Revision(doc.Buffer);
                doc.Revision++;
                state->Sel.DesiredXValid = false;
            }

            bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length, bool coalescable, SArena* scratch)
            {
                if (!state->Configuration.Editable || state->Configuration.ReadOnly) return false;

                SString buffer = state->Doc.Buffer;
                u32 bufferLength = buffer.Data->Length;
                start = min(start, bufferLength);
                end = min(max(end, start), bufferLength);

                u32 removedLength = end - start;
                u32 insertLength = text && length > 0 ? ResolveInsertLength(state, bufferLength - removedLength, text, length) : 0;
                if (insertLength == 0 && removedLength == 0) return false;

                const Selection before = state->Sel;
                const SChar* removed = removedLength ? SArena_PushCopy<SChar>(scratch, buffer.Data->Base + start, removedLength) : nullptr;
                ApplyReplacement(state, start, end, text, insertLength);
                state->Sel.Cursor = state->Sel.Mark = start + insertLength;
                PushRecord(state->Doc.History, start, removed, removedLength, text, insertLength, before, state->Sel, coalescable);
                return true;
            }

            bool ApplyHistory(State* state, bool redo)
            {
                if (!state->Configuration.Editable || state->Configuration.ReadOnly) return false;
                EditHistory& history = state->Doc.History;
                if (redo ? history.RecordPosition >= history.RecordCount : history.RecordPosition == 0) return false;
                UndoRecord& record = history.Records[redo ? history.RecordPosition : history.RecordPosition - 1];
                const u32 length = state->Doc.Buffer.Data->Length;
                const u32 start = min(record.Start, length);
                const u32 end = min(start + (redo ? record.RemovedLength : record.InsertedLength), length);
                ApplyReplacement(state, start, end, redo ? record.Inserted : record.Removed,
                    redo ? record.InsertedLength : record.RemovedLength);
                state->Sel.Cursor = min(redo ? record.CursorAfter : record.CursorBefore, state->Doc.Buffer.Data->Length);
                state->Sel.Mark = min(redo ? record.MarkAfter : record.MarkBefore, state->Doc.Buffer.Data->Length);
                record.Coalescable = false;
                if (redo) ++history.RecordPosition;
                else --history.RecordPosition;
                return true;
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
                SChar* clean = SArena_PushArrayRaw<SChar>(scratch, (size_t)length + 1);
                const u32 cleanLength = NormalizeNewlines(text, length, state->Configuration.Multiline, clean, &coalescable);
                coalescable = coalescable && cleanLength > 0;
                return ReplaceRange(state, state->Sel.Low(), state->Sel.High(), clean, cleanLength, coalescable, scratch);
            }
        }
    }

    u32 GetCursor(const State* state) { return state ? state->Sel.Cursor : 0; }
    u32 GetMark(const State* state) { return state ? state->Sel.Mark : 0; }

    void SetSelection(State* state, u32 cursor, u32 mark)
    {
        if (!state) return;
        Content::EnsureContent(state);
        Select(&state->Sel, cursor, mark, state->Doc.Buffer.Data->Length);
    }

    void ClampSelection(State* state)
    {
        if (!state) return;
        Content::EnsureContent(state);
        u32 length = state->Doc.Buffer.Data->Length;
        if (state->Sel.Cursor > length) state->Sel.Cursor = length;
        if (state->Sel.Mark > length) state->Sel.Mark = length;
    }

    namespace
    {
        namespace Editing
        {
            struct LineContext { const Layout* Layout = nullptr; f32 ViewportHeight = 0.0f; };

            void ProcessKeyboard(State* state, const KeyboardOp& op, const LineContext& lines, SArena* scratch, bool insertLineBreak)
            {
                S_FAIL_IF(!state);
                S_FAIL_IF(!scratch);

                if (!state->Configuration.Editable) return;
                Content::EnsureContent(state);
                bool multiline = state->Configuration.Multiline;
                bool masked = state->Configuration.Masked;
                SString buffer = state->Doc.Buffer;

                switch (op.Kind)
                {
                case KeyboardOpKind::Navigate:
                    Navigation::Navigate(&state->Sel, op.Navigate, TextOf(state, lines.Layout, lines.ViewportHeight));
                    break;
                case KeyboardOpKind::Edit:
                {
                    const Input::EditInfo& edit = op.Edit;

                    switch (edit.Op)
                    {
                    case Input::EditOp::Delete:
                    {
                        if (state->Sel.Cursor != state->Sel.Mark)
                        {
                            ReplaceRange(state, state->Sel.Low(), state->Sel.High(), nullptr, 0, false, scratch);
                        }
                        else
                        {
                            i8 dx = edit.DeltaX;
                            u32 length = buffer.Data->Length;
                            if (dx > 0 && state->Sel.Cursor < length)
                            {
                                u32 end = edit.DeltaUnit == Input::Unit::Word
                                              ? (masked ? length : Navigation::FindWordBoundaryRight(buffer.Data->Base, length, state->Sel.Cursor, multiline))
                                              : Navigation::StepCharacter(TextOf(state, lines.Layout), state->Sel.Cursor, true);
                                ReplaceRange(state, state->Sel.Cursor, end, nullptr, 0, false, scratch);
                            }
                            else if (dx < 0 && state->Sel.Cursor > 0)
                            {
                                u32 start = edit.DeltaUnit == Input::Unit::Word
                                                ? (masked ? 0 : Navigation::FindWordBoundaryLeft(buffer.Data->Base, length, state->Sel.Cursor, multiline))
                                                : Navigation::StepCharacter(TextOf(state, lines.Layout), state->Sel.Cursor, false);
                                ReplaceRange(state, start, state->Sel.Cursor, nullptr, 0, false, scratch);
                            }
                        }
                        break;
                    }
                    case Input::EditOp::Copy:
                    case Input::EditOp::Cut:
                    {
                        if (state->Sel.Cursor != state->Sel.Mark && !masked)
                        {
                            u32 start = state->Sel.Low();
                            u32 end = state->Sel.High();
                            Clipboard::SetText(buffer.Data->Base + start, end - start);

                            if (edit.Op == Input::EditOp::Cut)
                            {
                                ReplaceRange(state, start, end, nullptr, 0, false, scratch);
                            }
                        }
                        break;
                    }
                    case Input::EditOp::Paste:
                    {
                        u32 clipboardLength = 0;
                        SChar* clipboardText = Clipboard::GetText(scratch, &clipboardLength);
                        if (clipboardText && clipboardLength > 0)
                        {
                            ApplyInput(state, clipboardText, clipboardLength, false, scratch);
                        }
                        break;
                    }
                    case Input::EditOp::SelectAll:
                        SetSelection(state, buffer.Data->Length, 0);
                        break;
                    case Input::EditOp::Undo:
                        ApplyHistory(state, false);
                        break;
                    case Input::EditOp::Redo:
                        ApplyHistory(state, true);
                        break;
                    case Input::EditOp::None:
                        break;
                    }
                    break;
                }
                case KeyboardOpKind::Submit:
                    if (insertLineBreak && multiline)
                    {
                        const SChar newline[1] = { u'\n' };
                        ReplaceRange(state, state->Sel.Low(), state->Sel.High(), newline, 1, false, scratch);
                    }
                    break;
                case KeyboardOpKind::Text:
                    if (!SString_IsEmpty(op.Text))
                    {
                        ApplyInput(state, op.Text.Data->Base, op.Text.Data->Length, true, scratch);
                    }
                    break;
                case KeyboardOpKind::Cancel:
                case KeyboardOpKind::Space:
                case KeyboardOpKind::Tab:
                    break;
                }

                ClampSelection(state);
            }
        }
    }

    bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length)
    {
        if (!state) return false;
        if (!text && length)
        {
            Log::Error("TextCore: invalid replacement range");
            return false;
        }
        if (!state->Configuration.Editable || state->Configuration.ReadOnly) return false;
        Content::EnsureContent(state);

        const u32 bufferLength = state->Doc.Buffer.Data->Length;
        const u32 clampedStart = min(start, bufferLength);
        const u32 clampedEnd = min(max(end, clampedStart), bufferLength);
        if (clampedStart == clampedEnd && length == 0) return false;

        const SArenaTemp scratch = SArena_BeginScratch();
        const SChar* insertText = text;
        if (text && length > 0)
        {
            const uintptr_t p = (uintptr_t)text;
            const uintptr_t first = (uintptr_t)state->Doc.Buffer.Data->Base;
            const uintptr_t last = first + (size_t)bufferLength * sizeof(SChar);
            if (p >= first && p <= last)
            {
                const size_t offset = (p - first) / sizeof(SChar);
                if (length > bufferLength - offset)
                {
                    Log::Error("TextCore: aliased content exceeds the current buffer");
                    SArena_EndScratch(scratch);
                    return false;
                }
                insertText = SArena_PushCopy<SChar>(scratch.Arena, text, length);
            }
        }

        const bool changed = Editing::ReplaceRange(state, clampedStart, clampedEnd, insertText, length, false, scratch.Arena);
        SArena_EndScratch(scratch);
        return changed;
    }

    void CaptureEditData(SArena* arena, Json::Value* value, const EditRenderData& data, bool masked)
    {
        SString text = data.Text;
        if (masked && text.Data && text.Data->Length > 0)
        {
            const u32 len = text.Data->Length;
            SChar* bullets = SArena_PushArray<SChar>(arena, len + 1);
            for (u32 i = 0; i < len; i++) bullets[i] = 0x2022;
            bullets[len] = 0;
            Json::ObjectSet(arena, value, S("value"), Json::MakeString(arena, bullets));
        }
        else
        {
            Json::ObjectSet(arena, value, S("value"), CaptureString(arena, text));
        }
        const bool selection = data.Frame.Cursor != data.Frame.Mark;
        Json::ObjectSet(arena, value, S("caret"), Json::MakeNumber(data.Frame.Cursor));
        Json::ObjectSet(arena, value, S("selectionStart"),
            selection ? Json::MakeNumber(min(data.Frame.Cursor, data.Frame.Mark)) : Json::MakeNull());
        Json::ObjectSet(arena, value, S("selectionEnd"),
            selection ? Json::MakeNumber(max(data.Frame.Cursor, data.Frame.Mark)) : Json::MakeNull());
        Json::ObjectSet(arena, value, S("readOnly"), Json::MakeBool(data.ReadOnly));
    }

    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth)
    {
        if (viewportWidth <= 0.0f || contentWidth <= viewportWidth) return 0.0f;
        const f32 margin = min(viewportWidth * 0.1f, 20.0f);
        if (caretX - scrollX < margin) scrollX = caretX - margin;
        if (caretX - scrollX > viewportWidth - margin) scrollX = caretX - viewportWidth + margin;
        return max(0.0f, min(scrollX, contentWidth - viewportWidth));
    }

    bool SubmitSurfaces(const Config& config, u16 modifiers)
    {
        return !config.Multiline || !config.Editable || config.ReadOnly
            || (modifiers & (::Input::Modifier::Control | ::Input::Modifier::Super));
    }

    void BeginEditFrame(EditSession* session, State* edit, bool multiline, bool readOnly, bool masked, u32 maxLength)
    {
        const u32 frame = GetCurrentFrame();
        if (session->LastFrameBuilt + 1 < frame)
        {
            session->AutoFocusApplied = false;
            session->WasKeyboardActive = false;
        }
        session->LastFrameBuilt = frame;
        Config config = GetConfig(edit);
        config.Multiline = multiline;
        config.ReadOnly = readOnly;
        config.Masked = masked;
        config.MaxLength = maxLength;
        SetConfig(edit, config);
        ClampSelection(edit);
    }

    void RequestEditFocus(EditSession* session, bool selectAll)
    {
        session->FocusRequested = true;
        session->FocusSelectAll = selectAll;
    }

    bool ApplyFocusRequests(EditSession* session, State* edit, ElementID target, bool autoFocus)
    {
        if (!session->FocusRequested && (!autoFocus || session->AutoFocusApplied)) return false;
        const bool requested = session->FocusRequested;
        const bool selectAll = session->FocusSelectAll;
        session->FocusRequested = session->FocusSelectAll = false;
        if (autoFocus) session->AutoFocusApplied = true;
        if (!SetKeyboardFocus(target) || !requested) return false;

        const u32 length = GetText(edit).Data->Length;
        SetSelection(edit, length, selectAll ? 0 : length);
        session->LastActivityTimeUs = UI::GetFrameTimeUs();
        return true;
    }

    void CommitEditFrame(EditRenderData* data, State* edit, const Frame& frame, const SChar* placeholder, const EditSession& session)
    {
        data->Text = PeekText(edit);
        data->Frame = frame;
        MarkFrameUsed(edit);
        data->Frame.Cursor = GetCursor(edit);
        data->Frame.Mark = GetMark(edit);
        data->Frame.Placeholder = placeholder;
        data->Frame.LastActivityTimeUs = session.LastActivityTimeUs;
        data->Highlights = {};
    }

    EditOutcome ProcessEditInput(EditSession* session, State* edit, const ElementResult& result, const EditView& view, const EditHooks* hooks)
    {
        const u64 now = UI::GetFrameTimeUs();
        if (result.Flags & (LeftPressed | KeyboardPressed))
        {
            SetKeyboardFocus(view.FocusTarget);
            session->LastActivityTimeUs = now;
        }

        const u32 previousCursor = GetCursor(edit);
        const u32 previousMark = GetMark(edit);
        EditOutcome outcome = {};

        const Frame& frame = view.Frame;
        const bool taken = hooks && hooks->Pointer && hooks->Pointer(hooks->Context, result, view);
        if (!taken && frame.Layout && (result.Flags & (LeftPressed | LeftDragging | LeftDoubleClicked | LeftTripleClicked)))
        {
            const u32 hit = IndexAt(FrameBlock(frame, view.TextRect), GetMousePositionInScrollSpace(view.TextElement));
            ApplyPointer(&edit->Sel, result, Editing::TextOf(edit, frame.Layout), hit, frame.Multiline);
        }

        bool hadText = false;
        if (result.IsKeyboardActive())
        {
            Editing::LineContext lines = { frame.Layout, view.ViewportHeight };
            for (const KeyboardOp& op : result.Keyboard)
            {
                if (op.Kind == KeyboardOpKind::Text && !SString_IsEmpty(op.Text)) hadText = true;
                if (op.DeletePressed() && op.Edit.DeltaX < 0 && edit->Sel.Cursor == 0 && edit->Sel.Mark == 0)
                    outcome.BackspaceAtStart = true;
                if (outcome.Changed && (op.Kind == KeyboardOpKind::Navigate || op.DeletePressed()))
                {
                    const auto& flow = edit->Flow;
                    lines.Layout = edit->Configuration.Masked || !flow.Current ? nullptr
                        : ResolveLayout(edit, GetArena(), flow.WrapWidth, flow.Current->Font, nullptr, 0,
                            flow.LineHeightOverride, flow.Current->ImplicitLines);
                }
                const bool insertLineBreak = op.Kind == KeyboardOpKind::Submit && !SubmitSurfaces(GetConfig(edit), op.Modifiers);
                const u64 revision = edit->Doc.Revision;
                if (!hooks || !hooks->Key || !hooks->Key(hooks->Context, op))
                    Editing::ProcessKeyboard(edit, op, lines, GetArena(), insertLineBreak);
                outcome.Changed |= edit->Doc.Revision != revision;
            }
        }

        outcome.CaretMoved = outcome.Changed || GetCursor(edit) != previousCursor || GetMark(edit) != previousMark;
        const bool active = GetKeyboardFocus().IsActive(view.FocusTarget);
        if (outcome.CaretMoved || hadText || (active && !session->WasKeyboardActive))
        {
            session->LastActivityTimeUs = now;
        }
        session->WasKeyboardActive = active;
        return outcome;
    }
}
