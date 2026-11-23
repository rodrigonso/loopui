#include "loopui/pch.h"
#include "loopui/ui/components/text/text_core_internal.h"
#include "loopui/core/emoji.h"

#include <float.h>

namespace UI::TextCore
{
    struct LeaseBlock
    {
        LeasePage* Page;
        LeaseBlock* Next;
    };
    struct LeasePage
    {
        SArena Arena;
        RunStorage* Owner;
        LeasePage* Next;
        LeaseBlock* Free;
        size_t BlockSize;
        u32 Live;
    };

    namespace
    {
        constexpr Bounds c_emptyBounds = { FLT_MAX, -FLT_MAX };
        constexpr size_t c_leasePageBytes = 64u * 1024u;
        constexpr size_t c_inlineLeaseBytes = 4u * 1024u;
        constexpr size_t c_inlineLeaseBlockBytes = 512;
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

        size_t StorageBytesFor(const Renderer::Text::ShapeRequest& request)
        {
            const size_t units = (size_t)request.Length + request.SpanCount + (request.FontFamily ? SStr_Length(request.FontFamily) : 0);
            return c_storageSlackBytes + units * c_storageBytesPerUnit;
        }

        RunStorage* MakeStorage(size_t reserve)
        {
            Internal::CheckThread();
            const bool standard = reserve <= c_pooledStorageReserve;
            SArena arena = standard && g_storagePoolCount ? g_storagePool[--g_storagePoolCount]
                                                          : SArena_MakeWithReserve(standard ? c_pooledStorageReserve : reserve, "text run");
            RunStorage* storage = SArena_PushAndZeroStruct(&arena, RunStorage);
            storage->Arena = arena;
            return storage;
        }

        void ReleasePage(LeasePage* page)
        {
            LeasePage** link = &page->Owner->LeasePages;
            while (*link != page) link = &(*link)->Next;
            *link = page->Next;
            if (page == page->Owner->InlineLeasePage)
            {
                page->Owner->InlineLeasePage = nullptr;
                return;
            }
            SArena arena = page->Arena;
            SArena_Release(&arena);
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
            if (!count) return;
            run->RangeTree = (Bounds*)SArena_Alloc(&run->Storage->Arena, (size_t)count * 2 * sizeof(Bounds), alignof(Bounds));
            for (u32 i = 0; i < count; i++)
            {
                const auto& cluster = shaped.Clusters[shaped.LogicalClusters[i]];
                run->RangeTree[count + i] = { cluster.X, cluster.X + cluster.Advance };
            }
            for (u32 i = count; --i > 0;)
                run->RangeTree[i] = Unite(run->RangeTree[i * 2], run->RangeTree[i * 2 + 1]);
        }
    }

    void* Internal::AllocateLease(RunStorage* storage, size_t bytes)
    {
        S_FAIL_IF(bytes > SIZE_MAX - sizeof(LeaseBlock));
        size_t blockSize = 128;
        while (blockSize < sizeof(LeaseBlock) + bytes)
        {
            S_FAIL_IF(blockSize > SIZE_MAX / 2);
            blockSize *= 2;
        }
        LeasePage* page = storage->LeasePages;
        while (page && (!page->Live
            || (page->BlockSize != blockSize && !(page == storage->InlineLeasePage && blockSize <= page->BlockSize))
            || (!page->Free && page->BlockSize > page->Arena.Reserved - page->Arena.Used)))
            page = page->Next;
        if (!page && storage->InlineLeasePage && !storage->InlineLeasePage->Live
            && blockSize <= c_inlineLeaseBlockBytes)
        {
            page = storage->InlineLeasePage;
        }
        if (!page && storage->SpareLeasePage
            && blockSize <= storage->SpareLeasePage->Arena.Reserved - sizeof(LeasePage))
        {
            page = storage->SpareLeasePage;
            storage->SpareLeasePage = nullptr;
            page->BlockSize = blockSize;
        }
        if (!page)
        {
            S_FAIL_IF(blockSize > SIZE_MAX - sizeof(LeasePage));
            SArena arena = {};
            const bool inlinePage = !storage->InlineLeasePage && blockSize <= c_inlineLeaseBlockBytes;
            if (inlinePage)
            {
                arena.Base = SArena_Alloc(&storage->Arena, c_inlineLeaseBytes, alignof(LeasePage));
                arena.Reserved = arena.Committed = c_inlineLeaseBytes;
            }
            else
            {
                const size_t bytes = sizeof(LeasePage) + blockSize;
                arena = SArena_MakeWithReserve(bytes > c_leasePageBytes ? bytes : c_leasePageBytes, "text lease");
            }
            page = SArena_PushAndZeroStruct(&arena, LeasePage);
            page->Arena = arena;
            page->Owner = storage;
            page->BlockSize = inlinePage ? c_inlineLeaseBlockBytes : blockSize;
            page->Next = storage->LeasePages;
            storage->LeasePages = page;
            if (inlinePage) storage->InlineLeasePage = page;
        }
        LeaseBlock* block = page->Free;
        if (block) page->Free = block->Next;
        else block = (LeaseBlock*)SArena_Alloc(&page->Arena, page->BlockSize, alignof(LeaseBlock));
        block->Page = page;
        page->Live++;
        storage->References++;
        return block + 1;
    }

    void Internal::ReleaseLease(void* allocation)
    {
        if (!allocation) return;
        LeaseBlock* block = (LeaseBlock*)allocation - 1;
        LeasePage* page = block->Page;
        RunStorage* storage = page->Owner;
        block->Next = page->Free;
        page->Free = block;
        if (--page->Live == 0)
        {
            if (page == storage->InlineLeasePage
                || (!storage->SpareLeasePage && page->Arena.Reserved <= c_leasePageBytes))
            {
                if (page != storage->InlineLeasePage) storage->SpareLeasePage = page;
                page->Free = nullptr;
                SArena_Restore(&page->Arena, sizeof(LeasePage));
            }
            else ReleasePage(page);
        }
        ReleaseStorage(storage);
    }

    Run* Internal::MakeRun(const Renderer::Text::ShapeRequest& request, RunStorage* storage)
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
            Internal::ReleaseStorage(storage);
            return nullptr;
        }
        BuildIndex(&run);
        run.Bytes = arena->Used - start.Used;
        return owner;
    }

    void Internal::AddRef(Run* run) { if (run) run->References++; }

    void Internal::ReleaseStorage(RunStorage* storage)
    {
        if (!storage) return;
        Internal::CheckThread();
        if (--storage->References) return;
        while (storage->LeasePages) ReleasePage(storage->LeasePages);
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

    void Internal::ReleaseStoragePool()
    {
        while (g_storagePoolCount) SArena_Release(&g_storagePool[--g_storagePoolCount]);
    }

#if defined(_DEBUG)
    namespace
    {
        u64 g_textThread = 0;
    }

    void Internal::CheckThread()
    {
        const u64 self = SCurrentThreadId();
        if (!g_textThread) g_textThread = self;
        S_FAIL_IF(g_textThread != self, S("Text was used from a second thread. Run storage and the label cache belong to the process and "
                                         "take no lock, so the thread that first used text keeps it until process shutdown: lay out, "
                                         "shape and draw text on the UI thread."));
    }

    void Internal::ForgetThread() { g_textThread = 0; }
#endif

    void Internal::ReleaseRun(Run* run)
    {
        if (!run || --run->References) return;
        Internal::ReleaseLease(run->Whole);
        Internal::ReleaseRun(run->Ellipsis);
        Renderer::Text::Release(&run->Shaped);
        Internal::ReleaseStorage(run->Storage);
    }

    Renderer::FontMetrics GetRunMetrics(const Run& run) { return run.Shaped.PrimaryMetrics; }

    u32 BoundaryBefore(const Run& run, u32 position)
    {
        if (!run.BoundaryCount) return 0;
        const u32 index = BoundaryIndex(run, position);
        return run.Boundaries[index].Position > position ? run.Boundaries[index - 1].Position : run.Boundaries[index].Position;
    }

    u32 BoundaryAfter(const Run& run, u32 position)
    {
        return run.BoundaryCount ? run.Boundaries[BoundaryIndex(run, position)].Position : 0;
    }

    u32 NextBoundary(const Run& run, u32 position)
    {
        if (!run.BoundaryCount) return 0;
        u32 index = BoundaryIndex(run, position);
        if (run.Boundaries[index].Position <= position && index + 1 < run.BoundaryCount) index++;
        return run.Boundaries[index].Position;
    }

    f32 Measure(const Run& run, u32 start, u32 length)
    {
        if (!run.BoundaryCount) return 0.0f;
        const Bounds bounds = RangeBounds(run, Normalize(run, start, length));
        return max(0.0f, bounds.Right - bounds.Left);
    }

    u32 Fit(const Run& run, u32 start, u32 length, f32 width)
    {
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

    ShapedRange Internal::PrepareGeometry(Run* run, u32 start, u32 length)
    {
        if (!run || !run->BoundaryCount) return {};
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

    namespace
    {
        void DrawNative(const ShapedRange& range, Rect32 rect, Color color,
            Renderer::TextAlign align, Renderer::TextOverflow overflow)
        {
            Run* run = range.Text;
            Renderer::DrawShapedRange(&run->Shaped, run->Request.Text, range.Start, range.Length, rect, color, align, overflow,
                range.VisualClusters, range.VisualClusterCount);
        }

    }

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
        const ShapedRange markerRange = Internal::PrepareGeometry(marker, 0, marker->Request.Length);
        const i32 markerWidth = (i32)ceilf(markerRange.Width);
        const u32 end = Fit(*run, range.Start, range.Length, max(0.0f, available - (f32)markerWidth));
        const ShapedRange prefix = Internal::PrepareGeometry(run, range.Start, end - range.Start);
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

    void Draw(Run* run, u32 start, u32 length, Rect32 rect, Color color,
        Renderer::TextAlign align, Renderer::TextOverflow overflow)
    {
        if (!run || !length || !color.A) return;
        Draw(Internal::PrepareGeometry(run, start, length), rect, color, align, overflow);
    }

    namespace
    {
        bool EnsureOverflowMarker(Run* run, Renderer::TextOverflow overflow)
        {
            if (overflow != Renderer::TextOverflow::Ellipsis || run->Ellipsis) return true;
            auto request = run->Request;
            request.Text = S("\u2026");
            request.Length = 1;
            request.Spans = nullptr;
            request.SpanCount = 0;
            run->Ellipsis = Internal::MakeRun(request, run->Storage);
            if (!run->Ellipsis) return false;
            Internal::PrepareGeometry(run->Ellipsis, 0, request.Length);
            return true;
        }

        PreparedRange* LeaseRange(Run* run, u32 start, u32 length)
        {
            const ShapedRange view = Internal::PrepareGeometry(run, start, length);
            const size_t indexBytes = (size_t)view.VisualClusterCount * sizeof(u32);
            PreparedRange* prepared = (PreparedRange*)Internal::AllocateLease(run->Storage, sizeof(PreparedRange) + indexBytes);
            prepared->View = view;
            if (indexBytes)
            {
                u32* indices = (u32*)(prepared + 1);
                memcpy(indices, view.VisualClusters, indexBytes);
                prepared->View.VisualClusters = indices;
            }
            return prepared;
        }
    }

    PreparedRange* PrepareRange(Run* run, u32 start, u32 length, Renderer::TextOverflow overflow)
    {
        if (!run || !EnsureOverflowMarker(run, overflow)) return nullptr;
        Internal::AddRef(run);
        return LeaseRange(run, start, length);
    }

    PreparedRange* Internal::PrepareWhole(Run* run, Renderer::TextOverflow overflow)
    {
        if (!run || !EnsureOverflowMarker(run, overflow)) return nullptr;
        if (!run->Whole) run->Whole = LeaseRange(run, 0, run->Request.Length);
        return run->Whole;
    }

    void ReleasePreparedRange(PreparedRange* range)
    {
        if (!range) return;
        Internal::ReleaseRun(range->View.Text);
        Internal::ReleaseLease(range);
    }

    void Draw(const PreparedRange* range, Rect32 rect, Color color,
        Renderer::TextAlign align, Renderer::TextOverflow overflow)
    {
        if (range) Draw(range->View, rect, color, align, overflow);
    }

    namespace
    {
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
    }

    void Internal::ClearHistory(State* state)
    {
        state->RecordCount = state->RecordPosition = 0;
        for (SArena& arena : state->UndoArenas)
            if (arena.Base) SArena_ResetAndDecommit(&arena);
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

    State* Internal::MakeTransientState(SArena* arena)
    {
        State* state = MakeState(arena);
        if (state) state->TransientArena = arena;
        return state;
    }

    void SetConfig(State* state, const Config& config)
    {
        if (!state) return;
        const bool editable = config.Interaction == Mode::Editable;
        const u32 initialCapacity = config.InitialCapacity ? config.InitialCapacity : 64;
        if (editable && sizeof(SStringData) + (size_t)initialCapacity * sizeof(SChar) > config.BufferReserve)
        {
            Log::Error("TextCore: initial editing capacity exceeds its reservation");
            return;
        }
        if (state->Buffer.Data && editable != SString_IsGrowable(state->Buffer))
        {
            const SChar* source = state->Buffer.Data->Base;
            const u32 originalLength = state->Buffer.Data->Length;
            u32 length = config.MaxLength ? min(originalLength, config.MaxLength) : originalLength;
            if (length && length < originalLength && SChar_IsHighSurrogate(source[length - 1])
                && SChar_IsLowSurrogate(source[length])) --length;
            SArena replacementArena = {};
            SString replacement = {};
            if (length)
            {
                if (editable)
                {
                    replacement = SStringInternal::MakeGrowableInOwnedArena(&replacementArena, initialCapacity, config.BufferReserve);
                    if (!SString_Reserve(replacement, length + 1))
                    {
                        SArena_Release(&replacementArena);
                        Log::Error("TextCore: existing content exceeds the requested editing reservation");
                        return;
                    }
                    SString_InsertRange(replacement, 0, source, length);
                }
                else
                {
                    replacementArena = SArena_MakeWithReserve(ContentStorageBytes(length), "text content");
                    replacement = SString_Make(&replacementArena, length + 1, source, length);
                }
            }
            SArena_Release(&state->ContentArena);
            state->ContentArena = replacementArena;
            state->Buffer = replacement;
            if (editable && replacement.Data) replacement.Data->OwnedArena = &state->ContentArena;
            state->Cursor = min(state->Cursor, length);
            state->Mark = min(state->Mark, length);
            state->LayoutInvalid = true;
        }
        state->Configuration = config;
        if (!editable)
        {
            Internal::ClearHistory(state);
            if (state->RecordArena.Base) SArena_Release(&state->RecordArena);
            state->Records = nullptr;
            for (SArena& undo : state->UndoArenas)
                if (undo.Base) SArena_Release(&undo);
            state->UndoArenaIndex = 0;
        }
        if (!state->UndoArenas[0].Base && !state->UndoArenas[1].Base)
            state->UndoBudgetBytes = config.UndoBudgetBytes ? config.UndoBudgetBytes : 1;
    }

    Config GetConfig(const State* state) { return state ? state->Configuration : Config{}; }

    void Internal::EnsureContent(State* state)
    {
        if (state->Buffer.Data) return;
        if (state->Configuration.Interaction == Mode::Editable)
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

    SString GetText(State* state)
    {
        if (!state) return {};
        Internal::EnsureContent(state);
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
        else if (state->Configuration.Interaction != Mode::Editable)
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
            Internal::EnsureContent(state);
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
        Internal::ClearHistory(state);
    }

    void Clear(State* state) { SetText(state, nullptr, 0); }

    Run* Retain(State* state, const Renderer::Text::ShapeRequest& request)
    {
        if (!state || (!request.Text && request.Length) || (!request.Spans && request.SpanCount))
        {
            Log::Error("TextCore: invalid retained text request");
            return nullptr;
        }
        const u32 generation = Renderer::GlyphAtlas::GetMetricsGeneration();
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
            candidate->LastUsed = state->RunClock;
            return candidate;
        }
        Run* run = Internal::MakeRun(request, state->RetainedStorage);
        if (!run) return nullptr;
        head = SSparseSet_GetOrCreate(&state->Runs, hash);
        if (!head)
        {
            Internal::ReleaseRun(run);
            Log::Error("TextCore: could not index retained text");
            return nullptr;
        }
        run->LastUsed = state->RunClock;
        run->NextHashMatch = *head;
        *head = run;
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
                Internal::ReleaseRun(run);
                run = next;
            }
        }
        state->Runs = {};
        Internal::ReleaseStorage(state->RetainedStorage);
        state->RetainedStorage = nullptr;
    }

    void Internal::TrimRuns(State* state, u32 maxAge, size_t garbageFloor)
    {
        if (!state) return;
        bool emptiedChain = false;
        size_t liveBytes = 0;
        for (u32 i = 0; i < state->Runs.HighWater; i++)
        {
            if (!state->Runs.Alive[i]) continue;
            Run** link = &state->Runs.Values[i];
            while (Run* run = *link)
            {
                if (state->RunClock - run->LastUsed <= maxAge)
                {
                    liveBytes += run->Bytes + (run->Ellipsis ? run->Ellipsis->Bytes : 0);
                    link = &run->NextHashMatch;
                    continue;
                }
                *link = run->NextHashMatch;
                run->NextHashMatch = nullptr;
                Internal::ReleaseRun(run);
            }
            emptiedChain |= state->Runs.Values[i] == nullptr;
        }
        if (emptiedChain) SSparseSet_Prune(&state->Runs, [](u64, Run* head) { return head == nullptr; });

        if (RunStorage* storage = state->RetainedStorage)
        {
            // Garbage is what dropped runs left and the blocks the index outgrew: the index's
            // current arrays and the inline lease page are live.
            const SSparseSet<Run*>& runs = state->Runs;
            liveBytes += sizeof(RunStorage) + (storage->InlineLeasePage ? c_inlineLeaseBytes : 0)
                + (size_t)runs.DenseCapacity * (sizeof(Run*) + sizeof(u64) + sizeof(u8) + sizeof(u32))
                + (size_t)runs.SparseCapacity * sizeof(SSparseSetInternal::Slot);
            const size_t used = storage->Arena.Used;
            const size_t garbage = used > liveBytes ? used - liveBytes : 0;
            if (garbage > garbageFloor && garbage > liveBytes) ClearRuns(state);
        }
        state->RunClock++;
    }

    RetentionStats GetRetentionStats(const State* state)
    {
        RetentionStats stats = {};
        if (!state) return stats;
        const auto addArena = [&stats](const SArena& arena)
        {
            stats.UsedBytes += arena.Used;
            stats.CommittedBytes += arena.Committed;
        };
        const auto addStorage = [&addArena](const RunStorage* storage)
        {
            if (!storage) return;
            addArena(storage->Arena);
            for (const LeasePage* page = storage->LeasePages; page; page = page->Next)
                if (page != storage->InlineLeasePage) addArena(page->Arena);
        };
        for (u32 i = 0; i < state->Runs.HighWater; i++)
        {
            if (!state->Runs.Alive[i]) continue;
            for (const Run* run = state->Runs.Values[i]; run; run = run->NextHashMatch)
                stats.RunCount += run->Ellipsis ? 2 : 1;
        }
        addStorage(state->RetainedStorage);
        for (u32 i = 0; i < state->ParagraphCount; ++i)
        {
            const Run* run = state->Shapes[i].Retained;
            if (!run || run->Storage == state->RetainedStorage) continue;
            stats.RunCount += run->Ellipsis ? 2 : 1;
            addStorage(run->Storage);
        }
        for (const auto& arena : state->MetricArenas) addArena(arena);
        for (const auto& arena : state->WrapArenas) addArena(arena);
        for (const auto& arena : state->LayoutArenas) addArena(arena);
        addArena(state->FontArena);
        if (state->Configuration.Interaction != Mode::Editable)
            addArena(state->ContentArena);
        return stats;
    }

    const Layout* GetLayout(const State* state)
    {
        if (!state || state->LayoutInvalid || !state->Current
            || state->MetricsGeneration != Renderer::GlyphAtlas::GetMetricsGeneration()) return nullptr;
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
        Internal::ReleaseLayoutStorage(state);
        if (state->ContentArena.Base) SArena_Release(&state->ContentArena);
        if (state->FontArena.Base) SArena_Release(&state->FontArena);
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
}
