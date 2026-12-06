#pragma once
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/core/types/ssparseset.h"

namespace UI::TextCore
{
    struct Boundary { u32 Position = 0; u32 LogicalCluster = 0; };
    struct Bounds { f32 Left = 0.0f; f32 Right = 0.0f; };
    struct RunStorage
    {
        SArena Arena = {};
        u32 References = 0;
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
        u32 LastUsed = 0;
        size_t Bytes = 0;
        Renderer::InlineMetrics WholeMetrics = {};
        PreparedRange* Whole = nullptr; // in the run's storage, for as long as the run
        u8 HasWholeMetrics : 1 = false;
        u8 HasBreakOpportunity : 1 = false;
        u8 HasTrailingSpace : 1 = false;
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
        u32 LinesOrigin = 0; // the text position Lines' starts count from: 0 for fresh, Start once in a layout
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
    // Two arenas that take turns: the next layout is built in one while the current one is read.
    struct ArenaPair
    {
        SArena Halves[2] = {};
        u8 Index = 0; // the current half
    };
    struct State
    {
        Config Configuration = {};
        SArena* TransientArena = nullptr;
        State* RunSource = nullptr;
        SSparseSet<Run*> Runs = {};
        RunStorage* RetainedStorage = nullptr;
        u32 RunGeneration = 0;
        u32 RunFontGeneration = 0;
        u32 RunClock = 0;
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

    namespace Internal
    {
        void EnsureIndex(const Run& run);
        void TouchRun(State* state, Run* run);
        Run* MakeRun(const Renderer::Text::ShapeRequest& request, RunStorage* storage = nullptr);
        State* MakeTransientState(SArena* arena);
        void ReleaseStorage(RunStorage* storage);
        void AddRef(Run* run);
        void ReleaseRun(Run* run);
        ShapedRange PrepareGeometry(Run* run, u32 start, u32 length);
        void ReleaseLayoutStorage(State* state);
        void EnsureContent(State* state);
        void ClearHistory(State* state);
        void TrimRuns(State* state, u32 maxAge, size_t garbageFloor);
        void ReleaseStoragePool();
        // The run storage pool and the label cache are the process's and take no lock: the thread
        // that first uses text keeps it until process shutdown hands it on. Debug builds check.
#if defined(_DEBUG)
        void CheckThread();
        void ForgetThread();
#else
        inline void CheckThread() {}
        inline void ForgetThread() {}
#endif
        PreparedRange* PrepareWhole(Run* run, Renderer::TextOverflow overflow);
        u32 CaretStop(const Layout* layout, u32 index, bool forward, u32 fallback);
    }
}
