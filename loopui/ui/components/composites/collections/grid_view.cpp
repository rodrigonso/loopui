#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/grid_view.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/composites/internal/selection_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::GridView
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Collections::CaptureView(data, arena);
        Json::ObjectSet(arena, &value, S("columns"), Json::MakeNumber(data.Columns));
        Json::ObjectSet(arena, &value, S("firstVisibleItem"), Json::MakeNumber((f64)data.FirstVisibleItem));
        Json::ObjectSet(arena, &value, S("lastVisibleItem"), Json::MakeNumber((f64)data.LastVisibleItem));
        Json::ObjectSet(arena, &value, S("cursorIndex"), Json::MakeNumber((f64)data.CursorIndex));
        return value;
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("key"), Collections::CaptureKey(arena, data.Key));
        Json::ObjectSet(arena, &value, S("index"), Json::MakeNumber((f64)data.Index));
        Json::ObjectSet(arena, &value, S("current"), Json::MakeBool(data.Current));
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        return value;
    }

    struct State
    {
        ListCore::State* Core = nullptr;
        SelectionCore::State Sel = {};
        SArray<u64> SelectableKeys = {};
        i64 CursorIndex = -1;
        bool FocusRequested = false;
        Params Model = {};
        Physical::Size Window = {};
        Chrome::RowRegion Region = {};
        u32 Columns = 1;
        i32 RowSpan = 0;
        i64 Next = 0;
        i64 Last = 0;
        i64 Activated = -1;
        bool Submit = false;
        Element* Slice = nullptr;
        Element* Item = nullptr;
    };

    namespace
    {
        void DestroyState(State* state)
        {
            ListCore::ReleaseState(state->Core);
            SelectionCore::Release(&state->Sel);
            SArray_ReleaseOwned(&state->SelectableKeys);
        }

        Internal::StatePool<State, DestroyState> g_statePool("UI::GridView::State");

        u64 SelectableKey(const State* state, i64 index)
        {
            if (index < 0 || index >= state->Model.ItemCount) return 0;
            return state->Model.Items ? state->SelectableKeys.Data[index] : (u64)index + 1;
        }

        i64 IndexOf(const State* state, u64 key)
        {
            if (!key) return -1;
            if (!state->Model.Items) return key <= (u64)state->Model.ItemCount ? (i64)key - 1 : -1;
            if (SelectableKey(state, state->CursorIndex) == key) return state->CursorIndex;
            for (i64 i = 0; i < state->Model.ItemCount; ++i)
                if (state->SelectableKeys.Data[i] == key) return i;
            return -1;
        }

        SelectionCore::Rows ItemsOf(const State* state)
        {
            return {
                state->Model.ItemCount,
                [](const void* context, i64 index) { return SelectableKey(static_cast<const State*>(context), index); },
                [](const void* context, u64 key) { return IndexOf(static_cast<const State*>(context), key); },
                state, state->Columns
            };
        }

        void SyncItems(State* state, const Params& params)
        {
            const bool changed = params.ItemCount != state->Model.ItemCount || params.Items != state->Model.Items ||
                (params.Items && (!params.ItemsRevision || params.ItemsRevision != state->Model.ItemsRevision));
            state->Model = params;
            auto& sel = state->Sel;
            if (changed)
            {
                auto& keys = state->SelectableKeys;
                SArray_Clear(&keys);
                if (params.Items && params.ItemCount)
                {
                    S_FAIL_IF(params.ItemCount > UINT32_MAX, S("GridView: too many keyed items"));
                    if (!keys.OwnedArena) keys = SArray_MakeOwned<u64>((u32)params.ItemCount, "grid item keys");
                    else SArray_Reserve(&keys, (u32)params.ItemCount);
                    for (i64 i = 0; i < params.ItemCount; ++i)
                    {
                        const ItemInfo& item = params.Items[i];
                        S_FAIL_IF(!item.Key, S("GridView: item keys must be nonzero"));
                        SArray_Push(&keys, item.Selectable ? item.Key : 0);
                    }
                }
                SelectionCore::Retain(&sel, params.Items ? keys.Data : nullptr, nullptr, params.ItemCount, GetArena());
                if (IndexOf(state, sel.Anchor) < 0) sel.Anchor = 0;
                if (sel.DragSelecting && IndexOf(state, sel.DragAnchor) < 0) sel.DragSelecting = false;
            }
            if (sel.Reveal && sel.Reveal != sel.Cursor && IndexOf(state, sel.Reveal) >= 0) sel.Cursor = sel.Reveal;
            state->CursorIndex = IndexOf(state, sel.Cursor);
            if (state->CursorIndex < 0)
            {
                if (SelectionCore::Contains(&sel, sel.Cursor)) SelectionCore::Clear(&sel);
                sel.Cursor = 0;
            }
        }

        i64 FindSelectable(const State* state, i64 start, i64 end)
        {
            const i64 step = start < end ? 1 : -1;
            for (i64 i = start; i != end; i += step)
                if (SelectableKey(state, i)) return i;
            return -1;
        }

        i64 ItemInRow(const State* state, i64 row)
        {
            const i64 start = row * state->Columns;
            const i64 count = min((i64)state->Columns, state->Model.ItemCount - start);
            const i64 target = start + min(state->CursorIndex % state->Columns, count - 1);
            const i64 next = FindSelectable(state, target, start + count);
            return next >= 0 ? next : FindSelectable(state, target - 1, start - 1);
        }

        void Navigate(State* state, const Input::NavigateInfo& nav, u16 modifiers)
        {
            const i64 current = state->CursorIndex;
            const i32 delta = nav.DeltaY ? nav.DeltaY : nav.DeltaX;
            if (!nav.Valid || !delta) return;
            i64 next = -1;
            const bool edge = nav.DeltaUnit == Input::Unit::Document || nav.DeltaUnit == Input::Unit::Line;
            if (!edge && current >= 0 && nav.DeltaY)
            {
                i64 row = current / state->Columns;
                ListCore::Navigate(state->Core, nav, &row,
                    [](const void* context, i64 index) { return ItemInRow(static_cast<const State*>(context), index) >= 0; }, state);
                next = ItemInRow(state, row);
            }
            else
            {
                const i64 direction = delta < 0 ? -1 : 1;
                const i64 step = edge ? -direction : direction;
                const i64 count = state->Model.ItemCount;
                const i64 first = step > 0 ? 0 : count - 1;
                const i64 start = edge || current < 0 ? first : current + step;
                next = FindSelectable(state, start, step > 0 ? count : -1);
                if (next >= 0 && next != current) ListCore::EnsureRowVisible(state->Core, next / state->Columns);
            }
            if (next < 0 || current == next) return;
            const u64 previous = state->Sel.Cursor;
            state->CursorIndex = next;
            state->Sel.Cursor = SelectableKey(state, next);
            SelectionCore::CursorMoved(&state->Sel, ItemsOf(state), previous, modifiers, state->Model.MultiSelect);
        }

        void HandleKeyboard(ListCore::State*, Element* scroll, void* context)
        {
            auto* state = static_cast<State*>(context);
            if (!state->Model.ItemCount || !GetKeyboardFocus().IsActive(scroll->ID)) return;
            ConsumeKeys(scroll, [&](const KeyboardOp& op) {
                switch (op.Kind)
                {
                case KeyboardOpKind::Navigate:
                    Navigate(state, op.Navigate, op.Modifiers);
                    return true;
                case KeyboardOpKind::Edit:
                    if (op.Edit.Op != Input::EditOp::SelectAll || !state->Model.MultiSelect) return false;
                    SelectAll(state);
                    return true;
                case KeyboardOpKind::Submit:
                case KeyboardOpKind::Space:
                    if (state->CursorIndex < 0)
                    {
                        const i64 first = FindSelectable(state, 0, state->Model.ItemCount);
                        if (first < 0) return false;
                        SelectOnlyItem(state, SelectableKey(state, first));
                    }
                    state->Submit = true;
                    ListCore::EnsureRowVisible(state->Core, state->CursorIndex / state->Columns);
                    return true;
                default: return false;
                }
            });
        }

        void RevealCursor(ListCore::State* core, void* context)
        {
            auto* state = static_cast<State*>(context);
            SelectionCore::RevealPending(&state->Sel, ItemsOf(state), core);
        }

        void ResolveColumns(State* state, i32 width)
        {
            const auto& model = state->Model;
            const i32 gap = ToPhysical(model.Gap);
            const bool fixed = model.ItemWidth.Value != 0;
            const i32 basis = (i32)PhysicalPixels(fixed ? model.ItemWidth : model.MinItemWidth);
            width = max(width, 1);
            u32 columns = model.Columns ? model.Columns : 1;
            if (basis)
            {
                columns = (u32)max(1, (width + gap) / (basis + gap));
                if (model.Columns) columns = min(columns, (u32)model.Columns);
            }
            if (columns != state->Columns && state->Sel.Cursor)
                SelectionCore::RequestReveal(&state->Sel, state->Sel.Cursor);
            state->Columns = columns;
            state->RowSpan = fixed ? (i32)columns * (min(width, basis) + gap) : width + gap;
        }

        i32 ColumnOffset(const State* state, i64 column)
        {
            return (i32)(column * state->RowSpan / state->Columns);
        }

        i64 ColumnAt(const State* state, i64 x)
        {
            x = clamp(x, 0LL, (i64)state->RowSpan - 1);
            return ((x + 1) * state->Columns - 1) / state->RowSpan;
        }
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Core = ListCore::MakeState();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (state) g_statePool.Free(state);
    }

    u64 CursorKey(const State* state) { return state ? state->Sel.Cursor : 0; }
    i64 CursorIndex(const State* state) { return state ? state->CursorIndex : -1; }
    i64 FirstVisibleRow(const State* state) { return state ? ListCore::FirstVisibleRow(state->Core) : 0; }
    i64 LastVisibleRow(const State* state) { return state ? ListCore::LastVisibleRow(state->Core) : 0; }
    i64 FirstVisibleItem(const State* state) { return state ? FirstVisibleRow(state) * state->Columns : 0; }
    i64 LastVisibleItem(const State* state) { return state ? state->Last : 0; }
    u32 ColumnCount(const State* state) { return state ? state->Columns : 0; }
    f32 ScrollPixels(const State* state) { return state ? ListCore::ScrollPixels(state->Core, FlexDirection::Column) : 0; }
    bool IsSelected(const State* state, u64 key) { return state && SelectionCore::Contains(&state->Sel, key); }
    i64 SelectionCount(const State* state) { return state ? SelectionCore::Count(&state->Sel) : 0; }
    void RequestFocus(State* state) { if (state) state->FocusRequested = true; }

    void SetCursorKey(State* state, u64 key)
    {
        if (!state) return;
        state->Sel.Cursor = key;
        state->CursorIndex = IndexOf(state, key);
    }

    void SelectOnlyItem(State* state, u64 key)
    {
        if (!state) return;
        SelectionCore::SelectOnly(&state->Sel, key);
        state->CursorIndex = IndexOf(state, key);
    }

    void ClearSelection(State* state) { SelectOnlyItem(state, 0); }

    void SelectAll(State* state)
    {
        if (!state) return;
        SelectionCore::SelectAll(&state->Sel, ItemsOf(state));
        state->CursorIndex = IndexOf(state, state->Sel.Cursor);
    }

    void RevealKey(State* state, u64 key, bool select)
    {
        if (!state || !key) return;
        if (select) SelectOnlyItem(state, key);
        else SetCursorKey(state, key);
        SelectionCore::RequestReveal(&state->Sel, key);
    }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(!state || state->Slice, S("GridView: expected an idle state"));
        S_FAIL_IF(params.ItemCount < 0 || !params.ItemHeight.Value, S("GridView: expected a nonnegative count and positive item height"));
        S_FAIL_IF(params.ItemWidth.Value && params.MinItemWidth.Value, S("GridView: choose a fixed or minimum item width, not both"));
        const Physical::Size window = GetWindowPixels();
        if (state->Window.Width != window.Width || state->Window.Height != window.Height)
            RequestNextFrame(FrameReason::Layout);
        state->Window = window;
        SyncItems(state, params);
        state->Activated = -1;
        state->Submit = false;

        auto surface = ListCore::Surface(options, options._Bare);
        if (!surface.Layout.Width) surface.Width(SizeFill());
        state->Region = ListCore::ResolveBody(surface, {}, options._Bare).Region;
        const auto focus = Internal::TakeFocusOptions(surface.Behavior);
        Element& outer = MakeElement<Result>(id, surface);
        BeginParent(&outer);
        const auto& bounds = outer.Geometry.ContentRect;
        ResolveColumns(state, bounds.Right - bounds.Left);
        const i64 rows = params.ItemCount ? 1 + (params.ItemCount - 1) / state->Columns : 0;
        ListCore::Options core = {};
        core.Region = &state->Region;
        core.ScrollOptions.Behavior = focus;
        core.HandleKeyboard = HandleKeyboard;
        core.KeyboardContext = state;
        core.BeforeResolve = RevealCursor;
        core.BeforeResolveContext = state;
        Element& scroll = ListCore::Begin(S("__gv_scroll_content"), state->Core,
            { .ItemCount = rows, .RowHeight = params.ItemHeight, .RowGap = params.Gap, .RowSnap = params.RowSnap }, core);
        if (state->FocusRequested)
        {
            state->FocusRequested = false;
            SetKeyboardFocus(scroll.ID);
        }
        if (state->Sel.DragSelecting)
        {
            const i64 x = GetMousePositionInScrollSpace(&scroll).X - scroll.Geometry.ContentRect.Left;
            SelectionCore::UpdateDrag(&state->Sel, ItemsOf(state), state->Core, scroll, params.MultiSelect, ColumnAt(state, x));
            state->CursorIndex = IndexOf(state, state->Sel.Cursor);
        }
        state->Next = FirstVisibleItem(state);
        const i64 lastRow = LastVisibleRow(state);
        state->Last = lastRow == rows ? params.ItemCount : lastRow * state->Columns;
        const i64 visibleRows = ListCore::VisibleRowCount(state->Core);
        const i64 gap = ToPhysical(params.Gap);
        const i64 height = visibleRows ? visibleRows * (PhysicalPixels(params.ItemHeight) + gap) - gap : 0;
        state->Slice = &BeginContainer(S("__tiles"), ElementOptions{}.Width(SizeFill())
            .Height(SizePhysical((u32)height)).FlexShrink(0).Overflow(Overflow::Visible));
        return outer;
    }

    Element& BeginItem(State* state, i64 index, const ElementOptions& options)
    {
        S_FAIL_IF(!state || !state->Slice || GetCurrentParent() != state->Slice, S("GridView: expected BeginItem inside the grid"));
        S_FAIL_IF(index != state->Next || index >= LastVisibleItem(state), S("GridView: build the visible items in order"));
        const ItemInfo info = state->Model.Items ? state->Model.Items[index] : ItemInfo{ (u64)index + 1 };
        const bool current = state->Sel.Cursor == info.Key;
        const bool selected = IsSelected(state, info.Key);
        auto defaults = Chrome::Panel(options._Size).Column().AlignItems(AlignItems::Center)
            .JustifyContent(JustifyContent::Center).Overflow(Overflow::Hidden);
        if (info.Selectable) defaults.Clickable().Hoverable().SetCursor(Cursor::Hand);
        if (selected) defaults.BackgroundColor(Theme::GetColor(Theme::ColorToken::Selection));
        if (current && ListCore::ScrollElement(state->Core)->State.IsKeyboardActive())
            defaults.BorderColor(Theme::GetColor(Theme::ColorToken::Accent));
        const i64 column = index % state->Columns;
        const i32 left = ColumnOffset(state, column);
        const i32 width = max(1, ColumnOffset(state, column + 1) - left - ToPhysical(state->Model.Gap));
        if (state->Region.Radius)
            defaults.BorderRadius(ClampCornerRadius(*state->Region.Radius, ToLogical(width), ToLogical(state->Model.ItemHeight)));
        auto item = options.WithDefaults(defaults);
        item.Width(SizePhysical((u32)width)).Height(state->Model.ItemHeight).KeyboardFocusable(false);
        state->Item = &BeginContainer<ItemResult>(KeyedID(S("__item"), info.Key), item);
        state->Item->Layout.Inset = Physical::Inset(0, InsetAuto, InsetAuto, left);
        ListCore::PositionRow(state->Core, state->Item, index / state->Columns);
        state->Item->DataAs<ItemResult>() = { info.Key, index, current, selected };
        ++state->Next;
        return *state->Item;
    }

    ItemResult EndItem(State* state)
    {
        S_FAIL_IF(!state || !state->Item || GetCurrentParent() != state->Item, S("GridView: unmatched EndItem"));
        const auto data = state->Item->DataAs<ItemResult>();
        const bool disabled = state->Item->Behavior.Disabled;
        ItemResult result = MakeResult<ItemResult>(EndContainer());
        if (!disabled && SelectableKey(state, data.Index))
        {
            SelectionCore::HandleRowResult(&state->Sel, ItemsOf(state), data.Index, result, state->Model.MultiSelect);
            if (result.Activated() || (data.Current && state->Submit))
            {
                state->CursorIndex = data.Index;
                state->Activated = data.Index;
            }
        }
        state->Item = nullptr;
        return result;
    }

    ItemResult BuildItem(State* state, i64 index, SString label, const ElementOptions& options)
    {
        BeginItem(state, index, options);
        Text(S("__label"), label, TextOptions{}.Width(SizeFill()).TextWrap(TextWrap::NoWrap)
            .TextOverflow(Renderer::TextOverflow::Ellipsis).TextAlign(Renderer::TextAlign::TopCenter));
        return EndItem(state);
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state || !state->Slice || GetCurrentParent() != state->Slice, S("GridView: unmatched End or missing EndItem"));
        S_FAIL_IF(state->Next != LastVisibleItem(state), S("GridView: missing visible items"));
        EndContainer();
        const ElementResult scroll = ListCore::End(state->Core, S("__gv_scrollbar"));
        SelectionCore::ClearOnEmptyClick(&state->Sel, scroll);
        if (!state->Sel.Cursor) state->CursorIndex = -1;
        Element* outer = GetCurrentParent();
        outer->DataAs<Result>() = {
            { state->Model.ItemCount, FirstVisibleRow(state), LastVisibleRow(state), CursorKey(state), SelectionCount(state) },
            state->Columns, FirstVisibleItem(state), LastVisibleItem(state), state->CursorIndex
        };
        Result result = MakeResult<Result>(scroll, outer);
        result.ActivatedIndex = state->Activated;
        EndParent();
        state->Slice = nullptr;
        return result;
    }
}
