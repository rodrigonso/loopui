#pragma once
#include "loopui/ui/components/text/text_core.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/core/types/ssparseset.h"

namespace UI::TextCore
{
    struct Boundary { u32 Position = 0; u32 LogicalCluster = 0; };
    struct Bounds { f32 Left = 0.0f; f32 Right = 0.0f; };
    struct LeasePage;
    struct RunStorage
    {
        SArena Arena = {};
        u32 References = 0;
        LeasePage* LeasePages = nullptr;
        LeasePage* InlineLeasePage = nullptr;
        LeasePage* SpareLeasePage = nullptr;
    };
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
        // Retained runs only: the owning state's RunClock when the run was last retained, and the
        // storage bytes its creation took, so TrimRuns can age it out and account for it.
        u32 LastUsed = 0;
        size_t Bytes = 0;
        // For hosts that draw a run whole every frame (labels): its inline face metrics with the
        // run's width, and a full-range view, owned by the run and released with it.
        Renderer::InlineMetrics WholeMetrics = {};
        PreparedRange* Whole = nullptr;
        u8 HasWholeMetrics : 1 = false;
    };
    struct PreparedRange
    {
        ShapedRange View = {};
    };
    enum WrapUnitFlags : u8
    {
        WrapUnit_None = 0, WrapUnit_BreakingSpace = 1 << 0, WrapUnit_BreakAfter = 1 << 1,
    };
    struct WrapUnit { u32 End = 0; f32 BoundaryX = 0.0f; };
    inline constexpr size_t WrapUnitFlagBytes(u32 count) { return ((size_t)count + 3u) / 4u; }
    inline WrapUnitFlags WrapUnitFlagAt(const u8* flags, u32 index)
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
    struct Paragraph
    {
        u32 Start = 0;
        u32 Length = 0;
        u64 Hash = 0;
        u32 LineCount = 0;
        Line* Lines = nullptr;
        f32 ContentWidth = 0.0f;
        ParagraphShape* Shape = nullptr;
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
    struct State
    {
        Config Configuration = {};
        SArena* TransientArena = nullptr;
        SSparseSet<Run*> Runs = {};
        RunStorage* RetainedStorage = nullptr;
        u32 RunGeneration = 0;
        u32 RunFontGeneration = 0;
        u32 RunClock = 0;
        size_t LiveRunBytes = 0;
        SArena WrapArenas[2] = {};
        u8 WrapArenaIndex = 0;
        SArena MetricArenas[2] = {};
        u8 MetricArenaIndex = 0;
        size_t FullShapeBytes = 0;
        ParagraphShape* Shapes = nullptr;
        SArena LayoutArenas[2] = {};
        u8 LayoutArenaIndex = 0;
        Layout* Current = nullptr;
        Paragraph* Paragraphs = nullptr;
        u32 ParagraphCount = 0;
        u32 TextRevision = 0;
        // The UI frame whose rendering reads Current, set as a field hands its layout over.
        u32 PaintedFrame = 0;
        f32 WrapWidth = 0.0f;
        const SChar* FontFamily = nullptr;
        u16 FontSize = 0;
        u16 StyleFlags = 0;
        u32 MetricsGeneration = 0;
        SArena ContentArena = {};
        SArena FontArena = {};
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

    namespace Internal
    {
        Run* MakeRun(const Renderer::Text::ShapeRequest& request, RunStorage* storage = nullptr);
        State* MakeTransientState(SArena* arena);
        void ReleaseStorage(RunStorage* storage);
        void* AllocateLease(RunStorage* storage, size_t bytes);
        void ReleaseLease(void* allocation);
        void AddRef(Run* run);
        void ReleaseRun(Run* run);
        ShapedRange PrepareGeometry(Run* run, u32 start, u32 length);
        void ReleaseLayoutStorage(State* state);
        void EnsureContent(State* state);
        void ClearHistory(State* state);
        // Evicts retained runs not retained within maxAge calls of this one, then advances the
        // clock. Evicted runs leave their bytes in the storage until it is dropped as a whole, so
        // once that garbage exceeds both garbageFloor and the live bytes, every run is dropped.
        void TrimRuns(State* state, u32 maxAge, size_t garbageFloor);
        void ReleaseStoragePool();
        // The run's own full-range view, prepared on first use and released with the run. Unlike
        // PrepareRange it takes no reference: the caller keeps the run alive.
        PreparedRange* PrepareWhole(Run* run, Renderer::TextOverflow overflow);
    }
}
