#include "loopui/pch.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/ui/components/collections/list_core.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/input/builtin_actions.h"

namespace UI::ListView
{
    struct State
    {
        ListCore::State* Core = nullptr;
        u64 CursorKey = InvalidRowKey;
        i64 CursorIndex = -1;
        ReorderCore::State Reorder = {};
        ElementID SourceElementID = 0;
        u64 CapturedKey = 0;
        ElementID ScrollElementID = 0;

        Model _FrameModel = {};
        ReorderCore::Model _FrameReorderModel = {};
        ReorderCore::Move _FrameMove = {};
        Input::NavigateInfo _FrameInitialNavigation = {};
        i64 _FrameCurrentRow = -1;
        DragState _FrameDrag = {};
        ReorderCore::Arrangement _FrameArrangement = {};
        u8 _FrameActive : 1 = false;
        u8 _FrameRevealCursor : 1 = false;
        u8 _FrameSubmit : 1 = false;
        u8 RevealCursorPending : 1 = false;
        u8 _FrameAllowReorder : 1 = false;
        u8 _FrameReorderActive : 1 = false;
        u8 _FrameDragging : 1 = false;
        u8 _FrameCancelled : 1 = false;
        u8 _FrameSourceBuilt : 1 = false;
        u8 _FrameSnapOffsets : 1 = false;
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
            state->_FrameReorderActive |= state->Reorder.Active();
            state->_FrameCancelled = true;
            state->_FrameMove = {};
            CancelDrag(state->SourceElementID);
            ReorderCore::Cancel(&state->Reorder);
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        f32 PointerInContent(State* state, Point32 pointer)
        {
            Element* scroll = GetElement(state->ScrollElementID);
            // Ancestor transform excludes this scrollport's virtual slice remainder.
            const f32 top = scroll ? (f32)scroll->Geometry.ContentRect.Top - (f32)scroll->Geometry.CumulativeScrollTransform.TranslateY : 0.0f;
            return (f32)pointer.Y - top + ListCore::ScrollPixels(state->Core, FlexDirection::Column);
        }

        // Every row's key, built only on frames that reorder: a drag, its press, or a keyboard move.
        const ReorderCore::Model& ReorderModel(State* state)
        {
            if (!state->_FrameReorderModel.Items && state->_FrameModel.Count > 0)
            {
                auto* items = (ReorderCore::Item*)SArena_Alloc(GetArena(), sizeof(ReorderCore::Item) * state->_FrameModel.Count, alignof(ReorderCore::Item));
                for (i64 i = 0; i < state->_FrameModel.Count; ++i)
                {
                    const RowInfo& row = state->_FrameModel.Rows[i];
                    items[i] = { .Key = row.Key, .Reorderable = row.Reorderable, .DropTarget = row.ReorderDropTarget };
                }
                state->_FrameReorderModel = { items, state->_FrameModel.Count };
            }
            return state->_FrameReorderModel;
        }

        void PrepareReorder(State* state)
        {
            const bool active = state->Reorder.Active();
            const ReorderCore::Model model = active && state->_FrameAllowReorder ? ReorderModel(state) : ReorderCore::Model{};
            state->_FrameSnapOffsets = ReorderCore::Sync(&state->Reorder, model, state->_FrameAllowReorder);
            if (active && !state->Reorder.Active()) CancelReorder(state);

            state->_FrameDrag = GetDragState();
            const auto& drag = state->_FrameDrag;
            if (!state->Reorder.Active()) return;
            state->_FrameReorderActive = true;
            if (drag.SourceID != state->SourceElementID || drag.Cancelled) CancelReorder(state);
        }

        bool IsValid(const Model& model) { return model.Rows && model.Count > 0; }

        bool IsSelectable(const Model& model, i64 rowIndex)
        {
            return rowIndex >= 0 && rowIndex < model.Count && model.Rows[rowIndex].Selectable;
        }

        i64 FindRow(const Model& model, u64 key)
        {
            if (!IsValid(model) || key == InvalidRowKey) return -1;
            for (i64 index = 0; index < model.Count; index++)
            {
                if (model.Rows[index].Key == key) return index;
            }
            return -1;
        }

        i64 FindSelectable(const Model& model, i64 start, i8 direction)
        {
            if (!IsValid(model) || direction == 0) return -1;
            for (i64 index = start; index >= 0 && index < model.Count; index += direction)
            {
                if (model.Rows[index].Selectable) return index;
            }
            return -1;
        }

        i64 FirstSelectable(const Model& model) { return FindSelectable(model, 0, 1); }
        i64 LastSelectable(const Model& model) { return FindSelectable(model, model.Count - 1, -1); }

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
            if (!IsSelectable(state->_FrameModel, rowIndex)) return;
            state->CursorIndex = rowIndex;
            state->CursorKey = state->_FrameModel.Rows[rowIndex].Key;
        }

        // Preserve the key across filtering; if its row disappears, keep the nearest position.
        void ResolveCursor(State* state)
        {
            const Model& model = state->_FrameModel;
            i64 previous = state->CursorIndex;
            const bool unmoved = previous >= 0 && previous < model.Count && state->CursorKey != InvalidRowKey && model.Rows[previous].Key == state->CursorKey;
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
            state->CursorKey = resolved >= 0 ? model.Rows[resolved].Key : InvalidRowKey;
            state->_FrameRevealCursor = resolved >= 0;
        }

        i64 PageTarget(State* state, i64 current, i8 direction)
        {
            const Model& model = state->_FrameModel;
            if (current < 0) return direction > 0 ? FirstSelectable(model) : LastSelectable(model);

            f32 pagePixels = max(1.0f, ListCore::ViewportExtent(state->Core, FlexDirection::Column) - ListCore::RowHeightAt(state->Core, current));

            i64 target = ListCore::RowIndexOffsetBy(state->Core, current, (f32)direction * pagePixels);
            target = direction > 0 ? max(current + 1, target) : min(current - 1, target);

            i64 result = NearestSelectable(model, target, direction);
            bool moved = result >= 0 && (direction > 0 ? result > current : result < current);
            return moved ? result : current;
        }

        bool Navigate(State* state, const Input::NavigateInfo& nav)
        {
            if (!state || !state->_FrameActive || !nav.Valid || !IsValid(state->_FrameModel))
            {
                return false;
            }

            const Model& model = state->_FrameModel;
            const i64 current = state->CursorIndex;
            const i8 step = nav.DeltaY < 0 ? (i8)-1 : (i8)1;
            i64 next = current;

            switch (nav.DeltaUnit)
            {
            case Input::Unit::Char:
                if (nav.DeltaY == 0) return false;
                next = current >= 0 ? FindSelectable(model, current + step, step) : (step > 0 ? FirstSelectable(model) : LastSelectable(model));
                break;

            case Input::Unit::Page:
                if (nav.DeltaY == 0) return false;
                next = PageTarget(state, current, step);
                break;

            case Input::Unit::Document:
                next = (nav.DeltaY != 0 ? nav.DeltaY : nav.DeltaX) < 0 ? FirstSelectable(model) : LastSelectable(model);
                break;

            case Input::Unit::Line:
                if (nav.DeltaX == 0) return false;
                next = nav.DeltaX < 0 ? FirstSelectable(model) : LastSelectable(model);
                break;

            default:
                return false;
            }

            if (next >= 0 && next != current)
            {
                SetCursorIndex(state, next);
                ListCore::EnsureRowVisible(state->Core, next);
            }
            return true;
        }

        bool HandleCoreEvent(ListCore::State* core, Event* event, void* context)
        {
            State* state = (State*)context;
            Element* scroll = ListCore::ScrollElement(core);
            if (!scroll || !scroll->State.IsKeyboardActive() || GetKeyboardFocus().TargetID != scroll->ID || event->Kind != EventKind::Action)
            {
                return false;
            }
            const auto& actions = Input::Builtins::Get();
            if (state->_FrameAllowReorder && (event->Action == actions.ReorderPrevious || event->Action == actions.ReorderNext))
            {
                if (state->_FrameReorderActive) return true;
                const i64 source = state->CursorIndex;
                const i64 step = event->Action == actions.ReorderPrevious ? -1 : 1;
                if (source >= 0 && state->_FrameModel.Rows[source].Reorderable)
                {
                    state->_FrameReorderActive = true;
                    for (i64 i = source + step; i >= 0 && i < state->_FrameModel.Count; i += step)
                    {
                        if (!state->_FrameModel.Rows[i].ReorderDropTarget) continue;
                        state->_FrameMove = ReorderCore::Normalize(ReorderModel(state), state->CursorKey, 0, { state->_FrameModel.Rows[i].Key, step > 0 });
                        if (state->_FrameMove.Valid) ListCore::EnsureRowVisible(core, i);
                        break;
                    }
                }
                return true;
            }
            if (event->Semantics.Kind != Input::Semantic::Navigate) return false;
            if (state->_FrameReorderActive) return true;
            return Navigate(state, NavigateFromEvent(*event));
        }

        void BeforeCoreResolve(ListCore::State*, void* context)
        {
            State* state = (State*)context;
            if (state->_FrameAllowReorder && state->Reorder.Active())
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
                for (const DragSample* sample = state->_FrameDrag.Samples; sample; sample = sample->Next)
                {
                    input.Pointer = PointerInContent(state, sample->Position);
                    ReorderCore::Update(&state->Reorder, model, input);
                }
                input.Pointer = PointerInContent(state, state->_FrameDrag.Position);
                ReorderCore::Update(&state->Reorder, model, input);
                if (state->Reorder.Phase == ReorderCore::Phase::Dragging && !state->_FrameDrag.Released)
                {
                    Element* scroll = ListCore::ScrollElement(state->Core);
                    const f32 top = (f32)scroll->Geometry.ContentRect.Top - (f32)scroll->Geometry.CumulativeScrollTransform.TranslateY;
                    const f32 height = ListCore::ViewportExtent(state->Core, FlexDirection::Column);
                    const f32 edge = min(height * 0.25f, (f32)Sp(Theme::Spacing::L));
                    const f32 y = (f32)state->_FrameDrag.Position.Y - top;
                    const f32 direction = y < edge ? -min(1.0f, (edge - y) / max(1.0f, edge)) : y > height - edge ? min(1.0f, (y - height + edge) / max(1.0f, edge)) : 0.0f;
                    if (height > 0 && direction != 0)
                    {
                        ListCore::ScrollBy(state->Core, FlexDirection::Column, direction * max(1.0f, edge) * 12.0f * min(Runtime::GetFrameDeltaMs(), 50.0f) / 1000.0f, false);
                        Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
                    }
                }
            }
            if (state->_FrameReorderActive) return;
            if (state->_FrameInitialNavigation.Valid)
            {
                Navigate(state, state->_FrameInitialNavigation);
            }

            if (!state->_FrameRevealCursor) return;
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
            if (hint >= 0 && hint < state->_FrameModel.Count && state->_FrameModel.Rows[hint].Key == state->CapturedKey) return hint;
            return FindRow(state->_FrameModel, state->CapturedKey);
        }

        ListCore::Projection ProjectRows(ListCore::State*, void* context)
        {
            State* state = (State*)context;
            if (state->Reorder.Active())
            {
                ReorderCore::Input input = {};
                input.Pointer = PointerInContent(state, state->_FrameDrag.Position);
                input.Threshold = input.Hysteresis = (f32)Sp(Theme::Spacing::XS);
                input.Released = state->_FrameDrag.Released;
                const auto result = ReorderCore::Update(&state->Reorder, state->_FrameReorderModel, input);
                state->_FrameDragging = result.Dragging;
                state->_FrameMove = result.Reorder;
                if (result.Released) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }
            ListCore::Projection projection = {};
            if (state->Reorder.Arranged()) projection.Arrangement = ReorderCore::Arrange(state->Reorder, state->_FrameReorderModel);
            // The drag source stays built so its pointer capture survives scrolling out of view.
            if (state->_FrameReorderActive && state->CapturedKey) projection.Pinned = CapturedIndex(state);
            state->_FrameArrangement = projection.Arrangement;
            return projection;
        }
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Core = ListCore::MakeState(arena);
        state->CursorIndex = -1;
        state->_FrameCurrentRow = -1;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (state)
        {
            CancelDrag(state->SourceElementID);
            ListCore::ReleaseState(state->Core);
        }
    }

    i64 GetCursorIndex(const State* state) { return state ? state->CursorIndex : -1; }

    void SetCursorKey(State* state, u64 key)
    {
        if (!state) return;
        state->CursorKey = key;
        if (!state->_FrameActive) return;

        i64 index = FindRow(state->_FrameModel, key);
        state->CursorIndex = IsSelectable(state->_FrameModel, index) ? index : -1;
    }

    void SelectFirstRow(State* state, const Model& model)
    {
        i64 index = FirstSelectable(model);
        SetCursorKey(state, index >= 0 ? model.Rows[index].Key : InvalidRowKey);
    }

    f32 DefaultRowHeight(ComponentSize size) { return ComputeControlHeight(size); }

    f32 MeasureContentHeight(const Model& rows, f32 dividerThickness)
    {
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

    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(params.Rows.Count < 0);
        S_FAIL_IF(params.Rows.Count > 0 && !params.Rows.Rows);

        ElementOptions outerOptions = MergeElementOptions(static_cast<const ElementOptions&>(options), ListCore::SurfaceDefaults(FlexDirection::Row));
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

        state->_FrameModel = params.Rows;
        state->_FrameAllowReorder = params.AllowReorder && !outer.Behavior.Disabled;
        state->_FrameReorderActive = state->Reorder.Active();
        if (!state->Reorder.Active()) state->CapturedKey = 0;
        state->_FrameMove = {};
        state->_FrameDragging = state->_FrameCancelled = state->_FrameSourceBuilt = false;
        state->_FrameSnapOffsets = false;
        state->_FrameDrag = {};
        state->_FrameReorderModel = {};
        state->_FrameArrangement = {};
        state->_FrameInitialNavigation = params.InitialNavigation;
        state->_FrameActive = true;
        state->_FrameSubmit = params.Submit;
        state->_FrameRevealCursor = params.RevealCursor || state->RevealCursorPending;
        ResolveCursor(state);
        if (state->_FrameAllowReorder || state->Reorder.Arranged()) PrepareReorder(state);

        ListCore::Params coreParams = {
            .ItemCount = params.Rows.Count,
            .DividerThickness = params.DividerThickness,
            .DividerColor = params.DividerColor,
            .ResolveRowMetrics = ResolveMetrics,
            .RowMetricsContext = &state->_FrameModel,
            .AlternatingRows = params.AlternatingRows,
            .RowSnap = params.RowSnap,
        };
        ListCore::Options coreOptions = {};
        coreOptions.ScrollOptions = scrollOptions;
        coreOptions.HandleEvent = HandleCoreEvent;
        coreOptions.EventContext = state;
        coreOptions.BeforeResolve = BeforeCoreResolve;
        coreOptions.BeforeResolveContext = state;
        if (state->_FrameAllowReorder)
        {
            coreOptions.Project = ProjectRows;
            coreOptions.ProjectContext = state;
        }
        state->ScrollElementID = ListCore::BeginBuild(S("__lv_scroll_content"), state->Core, coreParams, coreOptions).ID;
        if (fitHeight)
        {
            // The core has every row's extent once it has begun.
            const f32 height = (f32)listPadding.Top + (f32)listPadding.Bottom + (f32)outer.Layout.Border.Top + (f32)outer.Layout.Border.Bottom + ListCore::ContentHeight(state->Core);
            outer.Layout.Height = SizePixels((u16)min(height, (f32)UINT16_MAX));
        }

        state->_FrameCurrentRow = ListCore::FirstVisibleRow(state->Core);
        return outer;
    }

    Element& BeginRow(State* state, const ElementOptions& options) { return BeginRow(state, state->_FrameCurrentRow, options); }

    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options)
    {
        S_FAIL_IF(rowIndex < 0 || rowIndex >= state->_FrameModel.Count);
        state->_FrameCurrentRow = rowIndex;
        const RowInfo& info = state->_FrameModel.Rows[rowIndex];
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
        merged.Behavior.Draggable = state->_FrameAllowReorder && info.Reorderable;
        const bool source = state->Reorder.Arranged() && info.Key == state->Reorder.SourceKey;
        if (source && state->_FrameDragging)
        {
            merged.Style.Layer = Layer::Drag;
            merged.Behavior.SuppressHoverOverlay = true;
            merged.Behavior.SuppressPressedOverlay = true;
        }

        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), info.Key), merged);
        row.DataAs<Collections::RowResult>() = { info.Key, rowIndex, info.Selectable && rowIndex == state->CursorIndex };
        // A press lands on a row built the frame before, whose key is known once it is built again.
        const DragState& drag = state->_FrameDrag;
        if (drag.Started && !drag.Released && !drag.Cancelled && row.ID == drag.SourceID && merged.Behavior.Draggable && !row.Behavior.Disabled
            && !state->_FrameCancelled && ReorderCore::Begin(&state->Reorder, ReorderModel(state), info.Key, PointerInContent(state, drag.PressPosition)))
        {
            state->SourceElementID = row.ID;
            state->CapturedKey = info.Key;
            state->_FrameReorderActive = true;
        }
        BeginParent(&row);
        if (state->_FrameAllowReorder)
        {
            // First child holds the row's animated displacement; the row's own data belongs to the caller.
            Element& storage = MakeElement<RowStateResult>(S("__lv_row_state"), ElementOptions{}.Position(Position::Absolute).Width(SizePixels(0)).Height(SizePixels(0)));
            auto* data = &storage.DataAs<RowStateResult>();
            ListCore::PositionRow(state->Core, &row, rowIndex);
            if (state->_FrameSnapOffsets) Snap(&data->Offset, 0);
            row.VisualTransform.TranslateY += (i32)Animate(&data->Offset, ReorderCore::DisplacementAt(state->_FrameArrangement, rowIndex), source ? 0.0f : Motion::State);
        }
        if (row.ID == state->SourceElementID) state->_FrameSourceBuilt = true;
        return row;
    }

    ElementResult EndRow(State* state)
    {
        Element* row = GetCurrentParent();
        i64 rowIndex = state->_FrameCurrentRow++;
        EndParent();
        ElementResult result = ResultFromElement(row);
        if (row->ID == state->SourceElementID && GetDragState(row->ID).Cancelled) CancelReorder(state);
        if (row->ID == state->SourceElementID && (state->_FrameDragging || state->_FrameCancelled))
        {
            result.Flags &= ~(ElementResultFlag::LeftClicked | ElementResultFlag::LeftDoubleClicked | ElementResultFlag::LeftTripleClicked | ElementResultFlag::KeyboardPressed);
        }
        if (result.Activated()) SetCursorIndex(state, rowIndex);
        return result;
    }

    Result EndBuild(State* state)
    {
        if (state->_FrameReorderActive && state->CapturedKey && (!state->_FrameSourceBuilt || GetDragState(state->SourceElementID).Cancelled)) CancelReorder(state);
        if (state->_FrameDrag.Released || state->_FrameCancelled) CancelDrag(state->SourceElementID);
        ElementResult coreResult = ListCore::EndBuild(state->Core, S("__lv_scrollbar"));
        Element* outer = GetCurrentParent();
        Result result = MakeResult<Result>(coreResult, outer);
        result.Reorder = state->_FrameMove;
        result.ReorderActive = state->_FrameReorderActive;
        if (!result.ReorderActive && (coreResult.Submitted || state->_FrameSubmit) && state->CursorIndex >= 0)
        {
            result.ActivatedIndex = state->CursorIndex;
        }

        if (state->CursorIndex >= 0 && !result.ReorderActive)
        {
            bool plainEmptyClick = coreResult.Activated() && !::Input::HasMultiSelectModifier(coreResult.Modifiers) && !(coreResult.Modifiers & ::Input::Modifier::Shift);
            if (coreResult.Cancelled || plainEmptyClick) ClearCursor(state);
        }

        outer->DataAs<Result>() = { state->_FrameModel.Count, FirstVisibleRow(state), LastVisibleRow(state),
            state->CursorKey, state->CursorIndex >= 0 ? 1LL : 0LL };
        EndParent();
        state->_FrameActive = false;
        return result;
    }
}
