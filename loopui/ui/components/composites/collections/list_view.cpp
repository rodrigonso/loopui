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
        TypeAhead::LabelFn _FrameLabelAt = nullptr;
        void* _FrameLabelContext = nullptr;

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
        u8 _FrameAnchorScroll : 1 = false;
        u64 AnchorKey = InvalidRowKey;
        f32 AnchorTop = 0.0f;
        f32 AnchorOffset = 0.0f;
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
            if (!state->_FrameReorderModel.Items && state->_FrameModel.Count > 0)
            {
                auto* items = SArena_PushArrayRaw<ReorderCore::Item>(GetArena(), (size_t)state->_FrameModel.Count);
                for (i64 i = 0; i < state->_FrameModel.Count; ++i)
                {
                    const RowInfo row = RowAt(state->_FrameModel, i);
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
            if (!IsSelectable(state->_FrameModel, rowIndex)) return;
            state->CursorIndex = rowIndex;
            state->CursorKey = RowKeyAt(state->_FrameModel, rowIndex);
        }

        void ResolveCursor(State* state)
        {
            const Model& model = state->_FrameModel;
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
            state->_FrameRevealCursor = resolved >= 0;
        }

        bool Navigate(State* state, const Input::NavigateInfo& nav)
        {
            if (!state || !state->_FrameActive || !IsValid(state->_FrameModel)) return false;
            i64 index = state->CursorIndex;
            const bool handled = ListCore::Navigate(state->Core, nav, &index,
                [](const void* context, i64 row) { return IsSelectable(*(const Model*)context, row); }, &state->_FrameModel);
            if (index != state->CursorIndex) SetCursorIndex(state, index);
            return handled;
        }
        void HandleCoreKeyboard(ListCore::State* core, Element* scroll, void* context)
        {
            State* state = (State*)context;
            if (!scroll || !scroll->State.IsKeyboardActive() || GetKeyboardFocus().TargetID != scroll->ID) return;

            if (state->_FrameAllowReorder)
            {
                for (Event* event = nullptr; NextEvent(&event);)
                {
                    if (event->Kind != EventKind::Action) continue;
                    if (event->Action != Input::Builtins::ReorderPrevious && event->Action != Input::Builtins::ReorderNext) continue;
                    ConsumeEvent(event);
                    if (state->_FrameReorderActive) continue;
                    const i64 source = state->CursorIndex;
                    const i64 step = event->Action == Input::Builtins::ReorderPrevious ? -1 : 1;
                    if (source >= 0 && RowAt(state->_FrameModel, source).Reorderable)
                    {
                        state->_FrameReorderActive = true;
                        for (i64 i = source + step; i >= 0 && i < state->_FrameModel.Count; i += step)
                        {
                            const RowInfo candidate = RowAt(state->_FrameModel, i);
                            if (!candidate.ReorderDropTarget) continue;
                            state->_FrameMove = ReorderCore::Normalize(ReorderModel(state), state->CursorKey, 0, { candidate.Key, step > 0 });
                            if (state->_FrameMove.Valid) ListCore::EnsureRowVisible(core, i);
                            break;
                        }
                    }
                }
            }

            const KeyboardInput kb = TakeKeyboardInput(scroll);
            if (!state->_FrameReorderActive && kb.Navigate.Valid) Navigate(state, kb.Navigate);
        }

        void BeforeCoreScroll(ListCore::State* core, void* context)
        {
            State* state = (State*)context;
            if (!state->_FrameAnchorScroll || state->AnchorKey == InvalidRowKey) return;
            const i64 newIdx = FindRow(state->_FrameModel, state->AnchorKey);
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
                        ListCore::ScrollBy(state->Core, FlexDirection::Column, direction * max(1.0f, edge) * 12.0f * min(UI::GetFrameDeltaMs(), 50.0f) / 1000.0f, false);
                        UI::RequestNextFrame(UI::FrameReason::Animation);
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
            if (hint >= 0 && hint < state->_FrameModel.Count && RowKeyAt(state->_FrameModel, hint) == state->CapturedKey) return hint;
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
                if (result.Released) UI::RequestNextFrame(UI::FrameReason::Input);
            }
            ListCore::Projection projection = {};
            if (state->Reorder.Arranged()) projection.Arrangement = ReorderCore::Arrange(state->Reorder, state->_FrameReorderModel);
            if (state->_FrameReorderActive && state->CapturedKey) projection.Pinned = CapturedIndex(state);
            state->_FrameArrangement = projection.Arrangement;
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
        state->CursorIndex = -1;
        state->_FrameCurrentRow = -1;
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
        if (!state->_FrameActive) return;

        i64 index = FindRow(state->_FrameModel, key);
        state->CursorIndex = IsSelectable(state->_FrameModel, index) ? index : -1;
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
        state->_FrameAnchorScroll = params.AnchorScroll;
        state->_FrameSubmit = params.Submit;
        state->_FrameRevealCursor = params.RevealCursor || state->RevealCursorPending;
        if (state->LastBuiltFrame + 1 < GetCurrentFrame()) TypeAhead::Reset(&state->TypeAhead);
        state->LastBuiltFrame = GetCurrentFrame();
        state->_FrameLabelAt = params.LabelAt;
        state->_FrameLabelContext = params.LabelContext;
        ResolveCursor(state);
        if (state->_FrameAllowReorder || state->Reorder.Arranged()) PrepareReorder(state);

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
            .RowMetricsContext = uniform ? nullptr : &state->_FrameModel,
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
        if (state->_FrameAllowReorder)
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

        state->_FrameCurrentRow = ListCore::FirstVisibleRow(state->Core);
        return outer;
    }

    Element& BeginRow(State* state, const ElementOptions& options) { return BeginRow(state, state->_FrameCurrentRow, options); }

    Element& BeginRow(State* state, i64 rowIndex, const ElementOptions& options)
    {
        S_FAIL_IF(rowIndex < 0 || rowIndex >= state->_FrameModel.Count);
        state->_FrameCurrentRow = rowIndex;
        const RowInfo info = RowAt(state->_FrameModel, rowIndex);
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

        Element& row = MakeElement<Collections::RowResult>(S("__row"), info.Key, merged);
        row.DataAs<Collections::RowResult>() = { info.Key, rowIndex, info.Selectable && rowIndex == state->CursorIndex };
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
            Element& storage = MakeElement<RowStateResult>(S("__lv_row_state"), ElementOptions{}.Position(Position::Absolute).Width(SizePixels(0)).Height(SizePixels(0)));
            auto* data = &storage.DataAs<RowStateResult>();
            ListCore::PositionRow(state->Core, &row, rowIndex);
            if (state->_FrameSnapOffsets) Snap(&data->Offset, 0);
            row.VisualTransform.TranslateY += Animate(&data->Offset, ReorderCore::DisplacementAt(state->_FrameArrangement, rowIndex), source ? 0.0f : Motion::State);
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
            if (!state->_FrameLabelAt || !TypeAhead::Feed(&state->TypeAhead, typed)) return;
            SelectableLabels labels = { &state->_FrameModel, state->_FrameLabelAt, state->_FrameLabelContext };
            const i64 found = TypeAhead::Find(state->TypeAhead, state->_FrameModel.Count, state->CursorIndex, SelectableLabelAt, &labels);
            if (found >= 0) RevealKey(state, RowKeyAt(state->_FrameModel, found));
        }
    }

    Result End(State* state)
    {
        if (state->_FrameReorderActive && state->CapturedKey && (!state->_FrameSourceBuilt || GetDragState(state->SourceElementID).Cancelled)) CancelReorder(state);
        if (state->_FrameDrag.Released || state->_FrameCancelled) CancelDrag(state->SourceElementID);
        ElementResult coreResult = ListCore::End(state->Core, S("__lv_scrollbar"));
        const f32 scrollPx = ListCore::ScrollPixels(state->Core, FlexDirection::Column);
        if (state->_FrameAnchorScroll && scrollPx > 0.5f && state->_FrameModel.Count > 0)
        {
            const i64 anchorIdx = ListCore::RowAtScroll(state->Core);
            if (anchorIdx >= 0 && anchorIdx < state->_FrameModel.Count)
            {
                state->AnchorKey = RowKeyAt(state->_FrameModel, anchorIdx);
                state->AnchorTop = ListCore::RowStart(state->Core, anchorIdx);
                state->AnchorOffset = scrollPx - state->AnchorTop;
            }
            else
            {
                state->AnchorKey = InvalidRowKey;
            }
        }
        else
        {
            state->AnchorKey = InvalidRowKey;
        }
        Element* outer = GetCurrentParent();
        Result result = MakeResult<Result>(coreResult, outer);
        result.Reorder = { state->_FrameMove.SourceKey, state->_FrameMove.LastSourceKey, state->_FrameMove.AnchorKey,
            state->_FrameMove.After, state->_FrameMove.Valid };
        result.ReorderActive = state->_FrameReorderActive;
        if (!result.ReorderActive && (coreResult.Submitted || state->_FrameSubmit) && state->CursorIndex >= 0)
        {
            result.ActivatedIndex = state->CursorIndex;
        }

        ApplyTypeAhead(state, coreResult.Text);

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
