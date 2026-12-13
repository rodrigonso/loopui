#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/internal/type_ahead.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"

namespace UI::ListView
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
    struct State
    {
        ListCore::State* Core = nullptr;
        u64 CursorKey = InvalidRowKey;
        i64 CursorIndex = -1;
        ReorderCore::State Reorder = {};
        ElementID SourceElementID = {};
        u64 CapturedKey = 0;
        ElementID ScrollElementID = {};
        const RowInfo* RevisedRows = nullptr;
        TypeAhead::State TypeAhead = {};
        u32 LastBuiltFrame = 0;
        u8 RevealCursorPending : 1 = false;
        u64 AnchorKey = InvalidRowKey;
        f32 AnchorTop = 0.0f;
        f32 AnchorOffset = 0.0f;

        // Keep Rows at a stable address: ListCore uses the metrics context as part of its revision key.
        struct BuildFrame
        {
            Model Rows = {};
            TypeAhead::LabelFn LabelAt = nullptr;
            void* LabelContext = nullptr;
            Input::NavigateInfo InitialNavigation = {};
            KeyboardOps FilterKeyboard = {};
            i64 CurrentRow = -1;
            ReorderCore::Model ReorderModel = {};
            ReorderCore::Move Move = {};
            ReorderCore::Arrangement Arrangement = {};
            DragState Drag = {};
            u8 Active : 1 = false;
            u8 RevealCursor : 1 = false;
            u8 Submit : 1 = false;
            u8 AnchorScroll : 1 = false;
            u8 AllowReorder : 1 = false;
            u8 ReorderActive : 1 = false;
            u8 Dragging : 1 = false;
            u8 Cancelled : 1 = false;
            u8 SourceBuilt : 1 = false;
            u8 SnapOffsets : 1 = false;
        } Frame;
    };

    namespace
    {
        struct RowStateResult : ElementResult
        {
            static constexpr const SChar* TypeName = S("listRowState");
            struct Data
            {
                AnimFloat Offset = {};
            };
            static Json::Value CaptureData(const Data&, SArena* arena) { return Json::MakeObject(arena, 0); }
        };

        void CancelReorder(State* state)
        {
            state->Frame.ReorderActive |= state->Reorder.Active();
            state->Frame.Cancelled = true;
            state->Frame.Move = {};
            CancelDrag(state->SourceElementID);
            ReorderCore::Cancel(&state->Reorder);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        f32 PointerInContent(State* state, Point32 pointer)
        {
            Element* scroll = GetElement(state->ScrollElementID);
            const f32 top = scroll ? (f32)scroll->Geometry.ContentRect.Top - (f32)scroll->Geometry.CumulativeScrollTransform.TranslateY : 0.0f;
            return (f32)pointer.Y - top + ListCore::ScrollPixels(state->Core, FlexDirection::Column);
        }

        bool IsUniform(const Model& model) { return !model.Rows && model.Count > 0 && model.UniformRowHeight > 0.0f; }

        bool IsValid(const Model& model) { return model.Count > 0 && (model.Rows != nullptr || model.UniformRowHeight > 0.0f); }

        RowInfo RowAt(const Model& model, i64 rowIndex)
        {
            if (model.Rows) return model.Rows[rowIndex];
            return { .Key = (u64)rowIndex + 1, .Height = model.UniformRowHeight };
        }

        u64 RowKeyAt(const Model& model, i64 rowIndex)
        {
            return model.Rows ? model.Rows[rowIndex].Key : (u64)rowIndex + 1;
        }

        const ReorderCore::Model& ReorderModel(State* state)
        {
            if (!state->Frame.ReorderModel.Items && state->Frame.Rows.Count > 0)
            {
                auto* items = SArena_PushArrayRaw<ReorderCore::Item>(GetArena(), (size_t)state->Frame.Rows.Count);
                for (i64 i = 0; i < state->Frame.Rows.Count; ++i)
                {
                    const RowInfo row = RowAt(state->Frame.Rows, i);
                    items[i] = { .Key = row.Key, .Reorderable = row.Reorderable, .DropTarget = row.ReorderDropTarget };
                }
                state->Frame.ReorderModel = { items, state->Frame.Rows.Count };
            }
            return state->Frame.ReorderModel;
        }

        void PrepareReorder(State* state)
        {
            const bool active = state->Reorder.Active();
            const ReorderCore::Model model = active && state->Frame.AllowReorder ? ReorderModel(state) : ReorderCore::Model{};
            state->Frame.SnapOffsets = ReorderCore::Sync(&state->Reorder, model, state->Frame.AllowReorder);
            if (active && !state->Reorder.Active()) CancelReorder(state);

            state->Frame.Drag = GetDragState();
            const auto& drag = state->Frame.Drag;
            if (!state->Reorder.Active()) return;
            state->Frame.ReorderActive = true;
            if (drag.SourceID != state->SourceElementID || drag.Cancelled) CancelReorder(state);
        }

        bool IsSelectable(const Model& model, i64 rowIndex)
        {
            if (rowIndex < 0 || rowIndex >= model.Count) return false;
            return model.Rows ? model.Rows[rowIndex].Selectable != 0 : model.UniformRowHeight > 0.0f;
        }

        i64 FindRow(const Model& model, u64 key)
        {
            if (!IsValid(model) || key == InvalidRowKey) return -1;
            if (!model.Rows)
            {
                const u64 index = key - 1;
                return index < (u64)model.Count ? (i64)index : -1;
            }
            for (i64 index = 0; index < model.Count; index++)
            {
                if (model.Rows[index].Key == key) return index;
            }
            return -1;
        }

        i64 FindSelectable(const Model& model, i64 start, i8 direction)
        {
            if (!IsValid(model) || direction == 0) return -1;
            if (!model.Rows) return (start >= 0 && start < model.Count) ? start : -1;
            for (i64 index = start; index >= 0 && index < model.Count; index += direction)
            {
                if (model.Rows[index].Selectable) return index;
            }
            return -1;
        }

        i64 FirstSelectable(const Model& model) { return FindSelectable(model, 0, 1); }

        i64 NearestSelectable(const Model& model, i64 start, i8 direction)
        {
            i64 found = FindSelectable(model, start, direction);
            return found >= 0 ? found : FindSelectable(model, start - direction, (i8)-direction);
        }

        ListCore::RowMetrics MetricsOf(const RowInfo& row)
        {
            return { .Height = row.Height, .SpacingBefore = row.SpacingBefore, .DividerBefore = row.DividerBefore };
        }

        ListCore::RowMetrics ResolveMetrics(i64 rowIndex, void* context)
        {
            const Model* model = (const Model*)context;
            return MetricsOf(model->Rows[rowIndex]);
        }

        void ClearCursor(State* state)
        {
            state->CursorKey = InvalidRowKey;
            state->CursorIndex = -1;
        }

        void SetCursorIndex(State* state, i64 rowIndex)
        {
            if (!IsSelectable(state->Frame.Rows, rowIndex)) return;
            state->CursorIndex = rowIndex;
            state->CursorKey = RowKeyAt(state->Frame.Rows, rowIndex);
        }

        void ResolveCursor(State* state)
        {
            const Model& model = state->Frame.Rows;
            i64 previous = state->CursorIndex;
            const bool unmoved = previous >= 0 && previous < model.Count && state->CursorKey != InvalidRowKey && RowKeyAt(model, previous) == state->CursorKey;
            i64 resolved = unmoved ? previous : FindRow(model, state->CursorKey);
            if (IsSelectable(model, resolved))
            {
                state->CursorIndex = resolved;
                return;
            }

            if (state->CursorKey == InvalidRowKey || !IsValid(model))
            {
                state->CursorIndex = -1;
                return;
            }

            resolved = NearestSelectable(model, max(0LL, min(previous, model.Count - 1)), 1);
            state->CursorIndex = resolved;
            state->CursorKey = resolved >= 0 ? RowKeyAt(model, resolved) : InvalidRowKey;
            state->Frame.RevealCursor = resolved >= 0;
        }

        bool Navigate(State* state, const Input::NavigateInfo& nav)
        {
            if (!state || !state->Frame.Active || !IsValid(state->Frame.Rows)) return false;
            i64 index = state->CursorIndex;
            const bool handled = ListCore::Navigate(state->Core, nav, &index,
                [](const void* context, i64 row) { return IsSelectable(*(const Model*)context, row); }, &state->Frame.Rows);
            if (index != state->CursorIndex) SetCursorIndex(state, index);
            return handled;
        }
        void HandleCoreKeyboard(ListCore::State* core, Element* scroll, void* context)
        {
            State* state = (State*)context;
            if (!scroll || !scroll->State.IsKeyboardActive() || GetKeyboardFocus().TargetID != scroll->ID) return;

            if (state->Frame.AllowReorder)
            {
                for (Event* event = nullptr; NextEvent(&event);)
                {
                    if (event->Action != Input::Builtins::ReorderPrevious && event->Action != Input::Builtins::ReorderNext) continue;
                    ConsumeEvent(event);
                    if (state->Frame.ReorderActive) continue;
                    const i64 source = state->CursorIndex;
                    const i64 step = event->Action == Input::Builtins::ReorderPrevious ? -1 : 1;
                    if (source >= 0 && RowAt(state->Frame.Rows, source).Reorderable)
                    {
                        state->Frame.ReorderActive = true;
                        for (i64 i = source + step; i >= 0 && i < state->Frame.Rows.Count; i += step)
                        {
                            const RowInfo candidate = RowAt(state->Frame.Rows, i);
                            if (!candidate.ReorderDropTarget) continue;
                            state->Frame.Move = ReorderCore::Normalize(ReorderModel(state), state->CursorKey, 0, { candidate.Key, step > 0 });
                            if (state->Frame.Move.Valid) ListCore::EnsureRowVisible(core, i);
                            break;
                        }
                    }
                }
            }

            for (const KeyboardOp& op : TakeKeyboardInput(scroll))
            {
                if (!state->Frame.ReorderActive && op.Kind == KeyboardOpKind::Navigate) Navigate(state, op.Navigate);
            }
        }

        void BeforeCoreScroll(ListCore::State* core, void* context)
        {
            State* state = (State*)context;
            if (!state->Frame.AnchorScroll || state->AnchorKey == InvalidRowKey) return;
            const i64 newIdx = FindRow(state->Frame.Rows, state->AnchorKey);
            if (newIdx < 0) return;
            const f32 newTop = ListCore::RowStart(core, newIdx);
            if (fabsf(newTop - state->AnchorTop) > 0.5f)
            {
                ListCore::AnchorScrollTo(core, newTop + state->AnchorOffset);
            }
        }

        void BeforeCoreResolve(ListCore::State*, void* context)
        {
            State* state = (State*)context;
            if (state->Frame.AllowReorder && state->Reorder.Active())
            {
                const ReorderCore::Model& model = ReorderModel(state);
                auto* items = const_cast<ReorderCore::Item*>(model.Items);
                f32 start = 0.0f;
                for (i64 i = 0; i < model.Count; ++i)
                {
                    const f32 spacing = ListCore::RowSpacingBefore(state->Core, i);
                    items[i].Start = start + spacing;
                    items[i].Extent = ListCore::RowHeightAt(state->Core, i);
                    start = items[i].Start + items[i].Extent;
                }
                ReorderCore::Input input = {};
                input.Threshold = input.Hysteresis = (f32)Sp(Theme::Spacing::XS);
                for (const DragSample* sample = state->Frame.Drag.Samples; sample; sample = sample->Next)
                {
                    input.Pointer = PointerInContent(state, sample->Position);
                    ReorderCore::Update(&state->Reorder, model, input);
                }
                input.Pointer = PointerInContent(state, state->Frame.Drag.Position);
                ReorderCore::Update(&state->Reorder, model, input);
                if (state->Reorder.Phase == ReorderCore::Phase::Dragging && !state->Frame.Drag.Released)
                {
                    Element* scroll = ListCore::ScrollElement(state->Core);
                    const f32 top = (f32)scroll->Geometry.ContentRect.Top - (f32)scroll->Geometry.CumulativeScrollTransform.TranslateY;
                    const f32 height = ListCore::ViewportExtent(state->Core, FlexDirection::Column);
                    const f32 edge = min(height * 0.25f, (f32)Sp(Theme::Spacing::L));
                    const f32 y = (f32)state->Frame.Drag.Position.Y - top;
                    const f32 direction = y < edge ? -min(1.0f, (edge - y) / max(1.0f, edge)) : y > height - edge ? min(1.0f, (y - height + edge) / max(1.0f, edge)) : 0.0f;
                    if (height > 0 && direction != 0)
                    {
                        ListCore::ScrollBy(state->Core, FlexDirection::Column, direction * max(1.0f, edge) * 12.0f * min(UI::GetFrameDeltaMs(), 50.0f) / 1000.0f, false);
                        UI::RequestNextFrame(UI::FrameReason::Animation);
                    }
                }
            }
            if (state->Frame.ReorderActive) return;
            if (state->Frame.InitialNavigation.Valid) Navigate(state, state->Frame.InitialNavigation);
            for (const KeyboardOp& op : state->Frame.FilterKeyboard)
                if (op.Kind == KeyboardOpKind::Navigate && op.Navigate.DeltaY) Navigate(state, op.Navigate);

            if (!state->Frame.RevealCursor) return;
            if (state->CursorIndex < 0)
            {
                state->RevealCursorPending = false;
            }
            else if (ListCore::ViewportExtent(state->Core, FlexDirection::Column) > 0.0f)
            {
                ListCore::EnsureRowVisible(state->Core, state->CursorIndex);
                state->RevealCursorPending = false;
            }
            else
            {
                state->RevealCursorPending = true;
            }
        }

        i64 CapturedIndex(const State* state)
        {
            const i64 hint = state->Reorder.SourceIndex;
            if (hint >= 0 && hint < state->Frame.Rows.Count && RowKeyAt(state->Frame.Rows, hint) == state->CapturedKey) return hint;
            return FindRow(state->Frame.Rows, state->CapturedKey);
        }

        ListCore::Projection ProjectRows(ListCore::State*, void* context)
        {
            State* state = (State*)context;
            if (state->Reorder.Active())
            {
                ReorderCore::Input input = {};
                input.Pointer = PointerInContent(state, state->Frame.Drag.Position);
                input.Threshold = input.Hysteresis = (f32)Sp(Theme::Spacing::XS);
                input.Released = state->Frame.Drag.Released;
                const auto result = ReorderCore::Update(&state->Reorder, state->Frame.ReorderModel, input);
                state->Frame.Dragging = result.Dragging;
                state->Frame.Move = result.Reorder;
                if (result.Released) UI::RequestNextFrame(UI::FrameReason::Input);
            }
            ListCore::Projection projection = {};
            if (state->Reorder.Arranged()) projection.Arrangement = ReorderCore::Arrange(state->Reorder, state->Frame.ReorderModel);
            if (state->Frame.ReorderActive && state->CapturedKey) projection.Pinned = CapturedIndex(state);
            state->Frame.Arrangement = projection.Arrangement;
            return projection;
        }
    }

    namespace
    {
        void DestroyState(State* state) { ListCore::ReleaseState(state->Core); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::ListView::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Core = ListCore::MakeState();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        CancelDrag(state->SourceElementID);
        g_statePool.Free(state);
    }

    i64 CursorIndex(const State* state) { return state ? state->CursorIndex : -1; }

    void SetCursorKey(State* state, u64 key)
    {
        if (!state) return;
        state->CursorKey = key;
        if (!state->Frame.Active) return;

        i64 index = FindRow(state->Frame.Rows, key);
        state->CursorIndex = IsSelectable(state->Frame.Rows, index) ? index : -1;
    }

    void RevealKey(State* state, u64 key)
    {
        if (!state) return;
        SetCursorKey(state, key);
        state->RevealCursorPending = true;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    bool SelectFirstRow(State* state, const Model& model)
    {
        i64 index = FirstSelectable(model);
        SetCursorKey(state, index >= 0 ? RowKeyAt(model, index) : InvalidRowKey);
        return index >= 0;
    }

    f32 DefaultRowHeight(Opt<ComponentSize> size) { return ComputeControlHeight(EffectiveComponentSize(size)); }

    f32 MeasureContentHeight(const Model& rows, f32 dividerThickness)
    {
        if (IsUniform(rows))
        {
            const f32 stride = (f32)(u16)min(max(0.0f, rows.UniformRowHeight), (f32)UINT16_MAX);
            return (f32)rows.Count * stride;
        }
        f32 height = 0.0f;
        for (i64 index = 0; index < rows.Count; index++)
        {
            height += ListCore::MeasureRow(MetricsOf(rows.Rows[index]), dividerThickness);
        }
        return height;
    }

    i64 FirstVisibleRow(const State* state) { return state ? ListCore::FirstVisibleRow(state->Core) : 0; }

    i64 LastVisibleRow(const State* state) { return state ? ListCore::LastVisibleRow(state->Core) : 0; }

    i64 BuildRowCount(const State* state) { return state ? ListCore::BuildRowCount(state->Core) : 0; }

    i64 BuildRowIndex(const State* state, i64 buildIndex) { return state ? ListCore::BuildRowIndex(state->Core, buildIndex) : -1; }

    f32 ScrollPixels(const State* state) { return state ? ListCore::ScrollPixels(state->Core, FlexDirection::Column) : 0.0f; }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(params.Rows.Count < 0);
        S_FAIL_IF(params.Rows.Count > 0 && !params.Rows.Rows && params.Rows.UniformRowHeight <= 0.0f);

        ElementOptions outerOptions = MergeElementOptions(options, ListCore::SurfaceDefaults(FlexDirection::Row));
        outerOptions.Behavior.MouseClickable = outerOptions.Behavior.MouseClickable.Or(true);

        Element& outer = MakeElement<Result>(id, outerOptions);
        BeginParent(&outer);

        Padding listPadding = options.Layout.Padding.Or(Padding(CollectionSurfaceInset(EffectiveComponentSize(options._Size))));
        outer.Layout.Padding = Padding{};
        const bool fitHeight = outer.Layout.Height.Kind == SizeKind::Fit;

        ElementOptions scrollOptions = ElementOptions{}
                                           .Width(SizeFill())
                                           .Height(SizeFill())
                                           .FlexGrow(1)
                                           .Column()
                                           .Overflow(Overflow::Scroll)
                                           .Padding(listPadding)
                                           .KeyboardActivatable(options.Behavior.KeyboardFocusable.Or(true))
                                           .SuppressKeyboardFocusRing(options.Behavior.SuppressKeyboardFocusRing.Or(false))
                                           .Clickable();

        state->Frame = {
            .Rows = params.Rows,
            .LabelAt = params.LabelAt,
            .LabelContext = params.LabelContext,
            .InitialNavigation = params.InitialNavigation,
            .FilterKeyboard = params.FilterKeyboard,
            .Active = true,
            .RevealCursor = params.RevealCursor || state->RevealCursorPending,
            .Submit = params.Submit,
            .AnchorScroll = params.AnchorScroll,
            .AllowReorder = params.AllowReorder && !outer.Behavior.Disabled,
            .ReorderActive = state->Reorder.Active(),
        };
        if (!state->Frame.ReorderActive) state->CapturedKey = 0;
        if (state->LastBuiltFrame + 1 < GetCurrentFrame()) TypeAhead::Reset(&state->TypeAhead);
        state->LastBuiltFrame = GetCurrentFrame();
        ResolveCursor(state);
        if (state->Frame.AllowReorder || state->Reorder.Arranged()) PrepareReorder(state);

        const bool uniform = IsUniform(params.Rows);
        const u64 rowsRevision = params.Rows.Rows == state->RevisedRows ? params.RowsRevision : 0;
        state->RevisedRows = params.Rows.Rows;
        const f32 verticalChrome = (f32)listPadding.Top + (f32)listPadding.Bottom + (f32)outer.Layout.Border.Top + (f32)outer.Layout.Border.Bottom;
        f32 maxViewportHeight = 0.0f;
        if (fitHeight && outer.Layout.MaxHeight.Kind == SizeKind::Pixels)
        {
            maxViewportHeight = max(0.0f, (f32)outer.Layout.MaxHeight.Value - verticalChrome);
        }
        ListCore::Params coreParams = {
            .ItemCount = params.Rows.Count,
            .RowHeight = uniform ? params.Rows.UniformRowHeight : 0.0f,
            .DividerThickness = uniform ? 0.0f : params.DividerThickness,
            .DividerColor = params.DividerColor,
            .ResolveRowMetrics = uniform ? nullptr : ResolveMetrics,
            .RowMetricsContext = uniform ? nullptr : &state->Frame.Rows,
            .RowMetricsRevision = uniform ? 0 : rowsRevision,
            .MaxViewportHeight = maxViewportHeight,
            .AlternatingRows = params.AlternatingRows,
            .RowSnap = params.RowSnap,
            .FitHeight = fitHeight,
        };
        ListCore::Options coreOptions = {};
        coreOptions.ScrollOptions = scrollOptions;
        coreOptions.HandleKeyboard = HandleCoreKeyboard;
        coreOptions.KeyboardContext = state;
        coreOptions.BeforeScroll = BeforeCoreScroll;
        coreOptions.BeforeScrollContext = state;
        coreOptions.BeforeResolve = BeforeCoreResolve;
        coreOptions.BeforeResolveContext = state;
        if (state->Frame.AllowReorder)
        {
            coreOptions.Project = ProjectRows;
            coreOptions.ProjectContext = state;
        }
        state->ScrollElementID = ListCore::Begin(S("__lv_scroll_content"), state->Core, coreParams, coreOptions).ID;
        if (fitHeight)
        {
            const f32 height = verticalChrome + ListCore::ContentHeight(state->Core);
            outer.Layout.Height = SizePixels((u16)min(height, (f32)UINT16_MAX));
        }

        state->Frame.CurrentRow = ListCore::FirstVisibleRow(state->Core);
        return outer;
    }

    Element& BeginRow(State* state, const ElementOptions& options) { return BeginRow(state, state->Frame.CurrentRow, options); }

    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options)
    {
        S_FAIL_IF(rowIndex < 0 || rowIndex >= state->Frame.Rows.Count);
        state->Frame.CurrentRow = rowIndex;
        const RowInfo info = RowAt(state->Frame.Rows, rowIndex);
        f32 height = ListCore::RowHeightAt(state->Core, rowIndex);

        ElementOptions defaults = {};
        defaults.Layout.Width = SizeFill();
        defaults.Layout.Padding = CollectionRowPadding();
        defaults.Layout.Direction = FlexDirection::Row;
        defaults.Layout.AlignItems = AlignItems::Center;
        defaults.Style.BorderRadius = BorderRadius(CornerRadiusForHeight(height));
        if (info.Selectable && rowIndex == state->CursorIndex)
        {
            defaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            defaults.Behavior.Selected = true;
        }

        ElementOptions merged = MergeElementOptions(options, defaults);
        merged.Layout.Height = SizePixels((u16)height);
        Margin margin = merged.Layout.Margin.Or(Margin{});
        margin.Top = (u16)ListCore::RowSpacingBefore(state->Core, rowIndex);
        margin.Bottom = 0;
        merged.Layout.Margin = margin;
        merged.Behavior.Hoverable = info.Selectable;
        merged.Behavior.MouseClickable = true;
        merged.Behavior.Draggable = state->Frame.AllowReorder && info.Reorderable;
        const bool source = state->Reorder.Arranged() && info.Key == state->Reorder.SourceKey;
        if (source && state->Frame.Dragging)
        {
            merged.Style.Layer = Layer::Drag;
            merged.Behavior.SuppressHoverOverlay = true;
            merged.Behavior.SuppressPressedOverlay = true;
        }

        Element& row = MakeElement<Collections::RowResult>(S("__row"), info.Key, merged);
        row.DataAs<Collections::RowResult>() = { info.Key, rowIndex, info.Selectable && rowIndex == state->CursorIndex };
        const DragState& drag = state->Frame.Drag;
        if (drag.Started && !drag.Released && !drag.Cancelled && row.ID == drag.SourceID && merged.Behavior.Draggable && !row.Behavior.Disabled
            && !state->Frame.Cancelled && ReorderCore::Begin(&state->Reorder, ReorderModel(state), info.Key, PointerInContent(state, drag.PressPosition)))
        {
            state->SourceElementID = row.ID;
            state->CapturedKey = info.Key;
            state->Frame.ReorderActive = true;
        }
        BeginParent(&row);
        if (state->Frame.AllowReorder)
        {
            Element& storage = MakeElement<RowStateResult>(S("__lv_row_state"), ElementOptions{}.Position(Position::Absolute).Width(SizePixels(0)).Height(SizePixels(0)));
            auto* data = &storage.DataAs<RowStateResult>();
            ListCore::PositionRow(state->Core, &row, rowIndex);
            if (state->Frame.SnapOffsets) Snap(&data->Offset, 0);
            row.VisualTransform.TranslateY += Animate(&data->Offset, ReorderCore::DisplacementAt(state->Frame.Arrangement, rowIndex), source ? 0.0f : Motion::State);
        }
        if (row.ID == state->SourceElementID) state->Frame.SourceBuilt = true;
        return row;
    }

    ElementResult EndRow(State* state)
    {
        Element* row = GetCurrentParent();
        i64 rowIndex = state->Frame.CurrentRow++;
        EndParent();
        ElementResult result = ResultFromElement(row);
        if (row->ID == state->SourceElementID && GetDragState(row->ID).Cancelled) CancelReorder(state);
        if (row->ID == state->SourceElementID && (state->Frame.Dragging || state->Frame.Cancelled))
        {
            result.Flags &= ~(ElementResultFlag::LeftClicked | ElementResultFlag::LeftDoubleClicked | ElementResultFlag::LeftTripleClicked | ElementResultFlag::KeyboardPressed);
        }
        if (result.Activated()) SetCursorIndex(state, rowIndex);
        return result;
    }

    namespace
    {
        struct SelectableLabels
        {
            const Model* Rows;
            TypeAhead::LabelFn LabelAt;
            void* Context;
        };

        SString SelectableLabelAt(i64 index, void* context)
        {
            const SelectableLabels* labels = static_cast<const SelectableLabels*>(context);
            return IsSelectable(*labels->Rows, index) ? labels->LabelAt(index, labels->Context) : SString{};
        }

        void ApplyTypeAhead(State* state, SString typed)
        {
            if (!state->Frame.LabelAt || !TypeAhead::Feed(&state->TypeAhead, typed)) return;
            SelectableLabels labels = { &state->Frame.Rows, state->Frame.LabelAt, state->Frame.LabelContext };
            const i64 found = TypeAhead::Find(state->TypeAhead, state->Frame.Rows.Count, state->CursorIndex, SelectableLabelAt, &labels);
            if (found >= 0) RevealKey(state, RowKeyAt(state->Frame.Rows, found));
        }
    }

    Result End(State* state)
    {
        if (state->Frame.ReorderActive && state->CapturedKey && (!state->Frame.SourceBuilt || GetDragState(state->SourceElementID).Cancelled)) CancelReorder(state);
        if (state->Frame.Drag.Released || state->Frame.Cancelled) CancelDrag(state->SourceElementID);
        ElementResult coreResult = ListCore::End(state->Core, S("__lv_scrollbar"));
        const f32 scrollPx = ListCore::ScrollPixels(state->Core, FlexDirection::Column);
        state->AnchorKey = InvalidRowKey;
        if (state->Frame.AnchorScroll && scrollPx > 0.5f && state->Frame.Rows.Count > 0)
        {
            const i64 anchorIdx = ListCore::RowAtScroll(state->Core);
            if (anchorIdx >= 0 && anchorIdx < state->Frame.Rows.Count)
            {
                state->AnchorKey = RowKeyAt(state->Frame.Rows, anchorIdx);
                state->AnchorTop = ListCore::RowStart(state->Core, anchorIdx);
                state->AnchorOffset = scrollPx - state->AnchorTop;
            }
        }
        Element* outer = GetCurrentParent();
        Result result = MakeResult<Result>(coreResult, outer);
        result.Reorder = { state->Frame.Move.SourceKey, state->Frame.Move.LastSourceKey, state->Frame.Move.AnchorKey,
            state->Frame.Move.After, state->Frame.Move.Valid };
        result.ReorderActive = state->Frame.ReorderActive;
        bool submitted = false;
        bool cancelled = false;
        for (const KeyboardOp& op : coreResult.Keyboard)
        {
            if (op.Kind == KeyboardOpKind::Submit) submitted = true;
            else if (op.Kind == KeyboardOpKind::Cancel) cancelled = true;
            else if (op.Kind == KeyboardOpKind::Text) ApplyTypeAhead(state, op.Text);
        }
        result.Cancelled = cancelled;
        if (!result.ReorderActive && (submitted || state->Frame.Submit) && state->CursorIndex >= 0)
        {
            result.ActivatedIndex = state->CursorIndex;
        }

        if (state->CursorIndex >= 0 && !result.ReorderActive)
        {
            bool plainEmptyClick = coreResult.Activated() && !::Input::HasMultiSelectModifier(coreResult.Modifiers) && !(coreResult.Modifiers & ::Input::Modifier::Shift);
            if (cancelled || plainEmptyClick) ClearCursor(state);
        }

        outer->DataAs<Result>() = { state->Frame.Rows.Count, FirstVisibleRow(state), LastVisibleRow(state),
            state->CursorKey, state->CursorIndex >= 0 ? 1LL : 0LL };
        EndParent();
        state->Frame.Active = false;
        return result;
    }
}
