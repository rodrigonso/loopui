#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/reorder_core.h"
#include "loopui/ui/components/composites/collections/collections.h"

namespace UI::Collections
{
    inline Json::Value CaptureKey(SArena* arena, u64 key)
    {
        SChar text[21] = {};
        SStr_Format(text, LOOPUI_S("%llu"), (unsigned long long)key);
        return Json::MakeString(arena, text);
    }

    inline Json::Value CaptureView(const ViewData& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, LOOPUI_S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, LOOPUI_S("firstVisibleRow"), Json::MakeNumber((f64)data.FirstVisibleRow));
        Json::ObjectSet(arena, &value, LOOPUI_S("lastVisibleRow"), Json::MakeNumber((f64)data.LastVisibleRow));
        Json::ObjectSet(arena, &value, LOOPUI_S("cursorKey"), data.CursorKey ? CaptureKey(arena, data.CursorKey) : Json::MakeNull());
        Json::ObjectSet(arena, &value, LOOPUI_S("selectionCount"), Json::MakeNumber((f64)data.SelectionCount));
        return value;
    }

    struct RowResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("collectionRow");
        struct Data
        {
            u64 Key = 0;
            i64 Index = 0;
            bool Selected = false;
            bool Expanded = false;
            u32 Depth = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena)
        {
            Json::Value value = Json::MakeObject(arena, 5);
            Json::ObjectSet(arena, &value, LOOPUI_S("key"), CaptureKey(arena, data.Key));
            Json::ObjectSet(arena, &value, LOOPUI_S("index"), Json::MakeNumber((f64)data.Index));
            Json::ObjectSet(arena, &value, LOOPUI_S("selected"), Json::MakeBool(data.Selected));
            Json::ObjectSet(arena, &value, LOOPUI_S("expanded"), Json::MakeBool(data.Expanded));
            Json::ObjectSet(arena, &value, LOOPUI_S("depth"), Json::MakeNumber(data.Depth));
            return value;
        }
    };
}

namespace UI::ListCore
{
    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    struct RowMetrics
    {
        f32 Height = 0.0f;
        f32 SpacingBefore = 0.0f;
        u8 DividerBefore : 1 = false;
    };

    using RowMetricsResolver = RowMetrics (*)(i64 rowIndex, void* context);
    using RowKeyResolver = u64 (*)(i64 rowIndex, void* context);
    f32 PixelExtent(f32 logical);
    f32 MeasureRow(const RowMetrics& metrics, f32 dividerThickness);

    struct Params
    {
        i64 ItemCount = 0;
        f32 RowHeight = 0.0f;
        u16 RowGap = 0;
        u16 PaddingTop = 0;
        u16 PaddingBottom = 0;
        Collections::BodyStyle Style = {};
        RowMetricsResolver ResolveRowMetrics = nullptr;
        void* RowMetricsContext = nullptr;
        u64 RowMetricsRevision = 0;
        RowKeyResolver RowKeyAt = nullptr;
        void* RowKeyContext = nullptr;
        u8 RowSnap : 1 = false;
        u8 FitHeight : 1 = false;
    };

    using KeyboardHandler = void (*)(State* core, Element* scroll, void* context);
    using BeforeScrollHandler = void (*)(State* core, void* context);
    using BeforeResolveHandler = void (*)(State* core, void* context);

    struct Projection
    {
        ReorderCore::Arrangement Arrangement = {};
        i64 Pinned = -1;
    };
    using ProjectHandler = Projection (*)(State* core, void* context);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("listViewport");
        using Data = Collections::ViewData;
        static Json::Value CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
    };

    struct Options
    {
        const ElementType* Type = &ElementTypeOf<Result>;
        ElementOptions ScrollOptions = {};
        Chrome::RowRegion* Region = nullptr;
        Opt<Size> RowWidth = {};
        KeyboardHandler HandleKeyboard = nullptr;
        void* KeyboardContext = nullptr;
        BeforeScrollHandler BeforeScroll = nullptr;
        void* BeforeScrollContext = nullptr;
        BeforeResolveHandler BeforeResolve = nullptr;
        void* BeforeResolveContext = nullptr;
        ProjectHandler Project = nullptr;
        void* ProjectContext = nullptr;
    };

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    ElementResult End(State* state, const SChar* scrollbarID, const SChar* horizontalScrollbarID = nullptr);

    using RowFilter = bool (*)(const void* context, i64 index);
    bool Navigate(State* state, const Input::NavigateInfo& nav, i64* index, RowFilter selectable = nullptr, const void* context = nullptr);
    void EnsureRowVisible(State* state, i64 rowIndex);
    f32 SettleHorizontal(State* state, f32 contentWidth);
    bool ScrollVertical(State* state, f32 delta, bool animate, bool rowSnap = false);
    void ConsumeWheel(State* state, ElementID target);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 VisibleRowCount(const State* state);
    i64 VisibleRowIndex(const State* state, i64 buildIndex);
    f32 RowHeight(const State* state);
    f32 ViewportExtent(const State* state, FlexDirection axis);
    f32 ScrollPixels(const State* state, FlexDirection axis);
    f32 MaxScroll(const State* state, FlexDirection axis);
    f32 RowHeightAt(const State* state, i64 rowIndex);
    f32 RowSpacingBefore(const State* state, i64 rowIndex);
    f32 ContentHeight(const State* state);
    i64 RowIndexAtViewportY(const State* state, f32 viewportY);
    Element* ScrollElement(const State* state);
    f32 RowStart(const State* state, i64 rowIndex);
    i64 RowAtScroll(const State* state);
    void AnchorScrollTo(State* state, f32 displayedPixels);
    void PositionRow(State* state, Element* row, i64 rowIndex);

    bool NextMeasuredRow(State* state, i64* rowIndex);
    void MeasureBuiltRow(State* state, Element* row, i64 rowIndex);
    u64 MeasuredRowKey(const State* state, i64 rowIndex);
    void FindMeasuredRow(const State* state, u64 key, i64* row);
    void ScrollToEnd(State* state);
    void ScrollToRow(State* state, u64 key, ScrollAlignment alignment = ScrollAlignment::Start);
    void HoldRow(State* state, u64 key);
    bool FollowsEnd(const State* state);

    struct Body
    {
        Chrome::RowRegion Region = {};
        Collections::BodyStyle Style = {};
        bool Columns = false;

        ElementOptions RowOptions(f32 height, bool selected, const ElementOptions& options) const;
    };

    ElementOptions Surface(const ElementOptionsData& options, bool bare, bool columns = false);
    Body ResolveBody(ElementOptions& surface, const Collections::BodyStyle& style, bool bare, bool columns = false);

    ElementOptions Embedded(ComponentSize size, bool fitHeight, bool suppressFocus, bool focusable = true);

    constexpr u16 StickyShadowWidthDesign = 6;

    f32 StickyShadowFade(f32 scrollPx);
    void DrawStickyShadow(Physical::Rect rect, f32 fade, f32 angleDegrees);
    void ApplyHorizontalScroll(Element* element, f32 scrollX);
    Color CompositeOver(Color base, Color overlay);
    Color OpaqueRowColor(Color outerBackground, bool alternatingRows, i64 rowIndex);
}

namespace UI::ListView
{
    struct State;
    struct Params;
    struct Model;
    f32 MeasureBodyHeight(const Model& rows, const ListCore::Body& body);
    Element& BeginBody(const SChar* id, State* state, const Params& params, ElementOptions outer, const ListCore::Body& body);
}

namespace UI::TreeView
{
    struct State;
    struct Params;
    struct Options;
    Element& BeginBody(const SChar* id, State* state, const Params& params, ElementOptions outer, const ListCore::Body& body,
        const Options* grid = nullptr);
}
