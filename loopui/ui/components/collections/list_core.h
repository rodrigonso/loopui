#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/scroll_core.h"
#include "loopui/ui/components/reorder_core.h"
#include "loopui/ui/components/collections/virtualization_core.h"
#include "loopui/ui/components/collections/collection_data.h"

// Shared vertical virtualization for row-based components.

namespace UI::ListCore
{
    struct State;
    struct Selection;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

    Selection* MakeSelection(SArena* arena, u32 initialCapacity = 256);
    void ReleaseSelection(Selection* selection);
    bool SelectionContains(const Selection* selection, u64 id);
    u32 SelectionCount(const Selection* selection);
    void SelectionAdd(Selection* selection, u64 id);
    void SelectionRemove(Selection* selection, u64 id);
    void SelectionToggle(Selection* selection, u64 id);
    void SelectionClear(Selection* selection);
    // Changes whenever the selection's contents may have.
    u32 SelectionRevision(const Selection* selection);
    // Keeps only the selected ids found in ids[0, count) whose keep flag is set (keep may be null).
    void SelectionRetain(Selection* selection, const u64* ids, const u8* keep, i64 count, SArena* scratch);

    struct RowMetrics
    {
        f32 Height = 0.0f;
        f32 SpacingBefore = 0.0f;
        u8 DividerBefore : 1 = false;
    };

    // Runs for every row unless Options::Reconcile owns retained metric freshness.
    using RowMetricsResolver = RowMetrics (*)(i64 rowIndex, void* context);
    f32 MeasureRow(const RowMetrics& metrics, f32 dividerThickness);

    struct Params
    {
        i64 ItemCount = 0;
        f32 RowHeight = 0.0f;
        f32 DividerSpacing = 0.0f;
        f32 DividerThickness = 0.0f;
        Opt<Color> DividerColor = {};
        RowMetricsResolver ResolveRowMetrics = nullptr;
        void* RowMetricsContext = nullptr;
        u8 AlternatingRows : 1 = false;
        // Wheel notches move whole rows, so the list rests with a whole row at the top.
        u8 RowSnap : 1 = false;
    };

    using EventHandler = bool (*)(State* core, Event* event, void* context);
    using BeforeResolveHandler = void (*)(State* core, void* context);

    // How a host displaces its rows, as a drag reorder does.
    struct Projection
    {
        ReorderCore::Arrangement Arrangement = {};
        i64 Pinned = -1; // built even when out of view
    };
    // Runs after the scroll animation; must not change scroll or metrics.
    using ProjectHandler = Projection (*)(State* core, void* context);

    // Updates retained metrics for [first, last). Return true when geometry changed.
    using ReconcileHandler = bool (*)(State* core, i64 first, i64 last, void* context);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("listViewport");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
    };

    struct Options
    {
        // A composite may own the viewport's typed payload and render callbacks.
        const ElementType* Type = &ElementTypeOf<Result>;
        ElementOptions ScrollOptions = {};
        Opt<Size> RowWidth = {};
        EventHandler HandleEvent = nullptr;
        void* EventContext = nullptr;
        ReconcileHandler Reconcile = nullptr;
        void* ReconcileContext = nullptr;
        BeforeResolveHandler BeforeResolve = nullptr;
        void* BeforeResolveContext = nullptr;
        // With a projection the host places each row with PositionRow, and builds the rows
        // BuildRowCount and BuildRowIndex give, which include displaced rows moving into view.
        ProjectHandler Project = nullptr;
        void* ProjectContext = nullptr;
    };

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    ElementResult EndBuild(State* state, const SChar* scrollbarID, const SChar* horizontalScrollbarID = nullptr);

    bool Navigate(State* state, i64 itemCount, const Input::NavigateInfo& nav, i64* index);
    void EnsureRowVisible(State* state, i64 rowIndex);
    f32 SettleHorizontal(State* state, f32 contentWidth);
    void ScrollBy(State* state, FlexDirection axis, f32 deltaPixels, bool animate, bool byRows = false);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 BuildRowCount(const State* state);
    i64 BuildRowIndex(const State* state, i64 buildIndex);
    f32 RowHeight(const State* state);
    f32 ViewportExtent(const State* state, FlexDirection axis);
    f32 ScrollPixels(const State* state, FlexDirection axis);
    f32 MaxScroll(const State* state, FlexDirection axis);
    f32 RowHeightAt(const State* state, i64 rowIndex);
    f32 RowSpacingBefore(const State* state, i64 rowIndex);
    f32 ContentHeight(const State* state);
    i64 RowIndexAtViewportY(const State* state, f32 viewportY);
    i64 RowIndexOffsetBy(const State* state, i64 fromRow, f32 deltaPixels);
    Element* ScrollElement(const State* state);
    f32 RowStart(const State* state, i64 rowIndex);
    void PositionRow(State* state, Element* row, i64 rowIndex);
    // Keeps out-of-range positions in signed visual space instead of u16 layout offsets.
    void PositionRowAt(Element* row, f32 rowStart, f32 sliceStart);

    // Retained geometry for indexed rows.
    VirtualizationCore::State* Virtualization(State* state);
    // Re-resolves the retained scroll anchor after a host updates item extents.
    void RefreshExtents(State* state);

    f32 TotalContentHeight(i64 itemCount, f32 rowHeight, f32 dividerHeight);
    i64 NavigateIndex(i64 currentIndex, i64 itemCount, i64 visibleRows, const Input::NavigateInfo& nav, bool* handled = nullptr);
    ElementOptions SurfaceDefaults(FlexDirection direction);

    struct VisibleRange
    {
        i64 First = 0;
        i64 Last = 0; // exclusive
        i64 VisibleRows = 0;
        f32 OffsetPixels = 0.0f;
    };

    constexpr i64 c_unmeasuredViewportRowCap = 64;
    VisibleRange ResolveVisibleRange(const ScrollCore::Metrics& metrics, ScrollCore::Pt pt);

    // How far a sticky edge's shadow reaches over what slides beneath it.
    constexpr u16 c_stickyShadowWidthDesign = 6;

    f32 StickyShadowFade(f32 scrollPx);
    void DrawStickyShadow(Rect32 rect, f32 fade, f32 angleDegrees);
    void ApplyHorizontalScroll(Element* element, f32 scrollX);
    Color CompositeOver(Color base, Color overlay);
    Color OpaqueRowColor(Color outerBackground, bool alternatingRows, i64 rowIndex);
}
