#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/composites/collections/tree_view_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"

namespace UI::TreeSelect
{
    struct State
    {
        Overlay::FlyoutState Core = {};
        TreeView::State* Tree = nullptr;
        PickerCore::SearchField Search;
        u64 SelectedNodeID = 0;
        PickerCore::FrameSlot<struct BuildFrame> Scope;
    };

    namespace
    {
        constexpr f32 c_defaultWidthEm = 16.0f;

        void DestroyState(State* state)
        {
            Overlay::Reset(&state->Core);
            TreeView::ReleaseState(state->Tree);
            state->Search.Release();
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TreeSelect::State");

        SString ResolveTriggerLabel(const Params& params, u64 selectedID, bool showPath)
        {
            if (selectedID == 0 || !params.LabelAt || !params.Nodes || params.NodeCount <= 0) return {};

            const i64 idx = TreeView::FindNodeIndex(params.Nodes, params.NodeCount, selectedID);
            if (idx < 0) return {};
            if (!showPath) return CopyFrameString(params.LabelAt(idx, params.LabelContext));

            constexpr u32 c_maxDepth = 32;
            i64 chain[c_maxDepth];
            u32 depth = 0;
            i64 cur = idx;
            while (cur >= 0 && depth < c_maxDepth)
            {
                chain[depth++] = cur;
                const u64 parentID = params.Nodes[cur].ParentID;
                if (parentID == 0) break;
                const i64 parentIdx = TreeView::FindNodeIndex(params.Nodes, params.NodeCount, parentID);
                if (parentIdx == cur) break;
                cur = parentIdx;
            }

            u32 totalLen = 0;
            for (u32 k = 0; k < depth; ++k)
            {
                totalLen += SString_Length(params.LabelAt(chain[k], params.LabelContext));
                if (k + 1 < depth) totalLen += 3;
            }

            SString out = SString_MakeEmpty(GetArena(), totalLen + 1);
            for (u32 k = depth; k > 0; --k)
            {
                const SString part = params.LabelAt(chain[k - 1], params.LabelContext);
                if (!SString_IsEmpty(part)) SString_InsertRange(out, SString_Length(out), SString_Cstr(part), SString_Length(part));
                if (k > 1) SString_InsertRange(out, SString_Length(out), S(" / "), 3);
            }
            return out;
        }

        struct FilteredTree
        {
            const Node* Nodes = nullptr;
            const i64* OriginalIndices = nullptr;
            i64 Count = 0;
        };

        FilteredTree FilterNodes(const Params& params, SString query)
        {
            FilteredTree out = {};
            if (!params.Nodes || params.NodeCount <= 0 || !params.LabelAt) return out;

            const SArenaTemp scratch = SArena_BeginScratch(GetArena());
            u8* keep = nullptr;

            // Follow parent IDs with at most one pass in each direction. Siblings reuse the
            // cursor; only a second reversal (or a missing parent) needs the full index.
            TreeView::TreeIndex index = {};
            i64 cursor = 0;
            bool backwards = false;
            auto parentIndex = [&](u64 id) -> i64 {
                if (!id) return -1;
                if (index.Slots) return index.Find(id);
                if (!backwards)
                {
                    const i64 offset = TreeView::FindNodeIndex(params.Nodes + cursor, params.NodeCount - cursor, id);
                    if (offset >= 0)
                    {
                        cursor += offset;
                        return cursor;
                    }
                    backwards = true;
                }
                while (cursor >= 0 && params.Nodes[cursor].ID != id) --cursor;
                if (cursor >= 0) return cursor;
                index = TreeView::BuildTreeIndex(scratch.Arena, params.Nodes, params.NodeCount);
                return index.Find(id);
            };

            i64 count = 0;
            i64 first = params.NodeCount;
            i64 last = -1;
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (keep && keep[i]) continue;
                if (!SString_ContainsIgnoreCaseAscii(params.LabelAt(i, params.LabelContext), query)) continue;
                if (!keep) keep = SArena_PushArray<u8>(scratch.Arena, (u64)params.NodeCount);
                // Each ancestor is marked once, even for shared paths or malformed cycles.
                for (i64 node = i; node >= 0 && !keep[node]; node = parentIndex(params.Nodes[node].ParentID))
                {
                    keep[node] = 1;
                    first = min(first, node);
                    last = max(last, node);
                    ++count;
                }
            }
            if (count > 0)
            {
                Node* nodes = SArena_PushArrayRaw<Node>(GetArena(), (u64)count);
                i64* orig = SArena_PushArrayRaw<i64>(GetArena(), (u64)count);
                i64 pos = 0;
                for (i64 i = first; i <= last; ++i)
                {
                    if (!keep[i]) continue;
                    nodes[pos] = params.Nodes[i];
                    orig[pos++] = i;
                }
                out = { nodes, orig, count };
            }
            SArena_EndScratch(scratch);
            return out;
        }

        struct FilteredLabelCtx
        {
            LabelFn BaseFn = nullptr;
            void* BaseCtx = nullptr;
            const i64* OriginalIndices = nullptr;
        };

        SString FilteredLabelAt(i64 index, void* ctx)
        {
            const auto* c = static_cast<const FilteredLabelCtx*>(ctx);
            return c->BaseFn(c->OriginalIndices[index], c->BaseCtx);
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("selectedNodeID"), Json::MakeNumber((f64)data.SelectedNodeID));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("selectedLabel"), CaptureString(arena, data.SelectedLabel));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("searchText"), CaptureString(arena, data.SearchText));
        return value;
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Tree = TreeView::MakeState();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    u64 SelectedNodeID(const State* state) { return state ? state->SelectedNodeID : 0; }

    void SetSelectedNodeID(State* state, u64 nodeID)
    {
        if (!state) return;
        state->SelectedNodeID = nodeID;
        if (nodeID != 0) TreeView::RevealNode(state->Tree, nodeID, true);
        else TreeView::ClearSelection(state->Tree);
    }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        if (state->SelectedNodeID != 0) TreeView::RevealNode(state->Tree, state->SelectedNodeID, true);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
        state->Search.Reset();
    }

    bool IsExpanded(const State* state, u64 nodeID) { return state && TreeView::IsExpanded(state->Tree, nodeID); }

    void SetExpanded(State* state, u64 nodeID, bool expanded)
    {
        if (state) TreeView::SetExpanded(state->Tree, nodeID, expanded);
    }

    void ExpandAll(State* state)
    {
        if (state) TreeView::ExpandAll(state->Tree);
    }

    void CollapseAll(State* state)
    {
        if (state) TreeView::CollapseAll(state->Tree);
    }

    SString SearchText(const State* state) { return state ? state->Search.Text() : SString{}; }

    void ClearSearch(State* state)
    {
        if (state) state->Search.Clear();
    }

    namespace
    {
        SString TriggerLabel(SString selectedLabelOverride, bool showPath, const Params& params, u64 selectedID)
        {
            return !SString_IsEmpty(selectedLabelOverride) ? selectedLabelOverride
                                                           : ResolveTriggerLabel(params, selectedID, showPath);
        }
    }

    struct BuildFrame : PickerCore::ScopeFrame
    {
        Params Items = {};
        Result Outcome = {};
        SString SelectedLabelOverride = {};
        SString SelectedLabel = {};
        SString SearchText = {};
        const SChar* SearchPlaceholder = nullptr;
        PickerCore::SearchResult Search = {};
        FilteredTree Filtered = {};
        FilteredLabelCtx FilteredCtx = {};
        u64 ActivatedNodeID = 0;
        TreeView::RowInfo OpenRow = {};
        u16 ItemFontSize = 0;
        Overlay::Anchor Anchor = {};
        ValidationState Status = ValidationState::None;
        u8 ActivatedHasChildren : 1 = false;
        u8 ActivatedIsExpanded : 1 = false;
        u8 SearchActive : 1 = false;
        u8 Disabled : 1 = false;
        u8 Clearable : 1 = false;
        u8 ShowChevron : 1 = false;
        u8 Searchable : 1 = false;
        u8 ShowPath : 1 = false;
        u8 SelectParents : 1 = false;
    };
    static_assert(sizeof(BuildFrame) <= 384);

    Element& BeginTrigger(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(!id || !id[0]);
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.BeginTrigger();
        frame.Items = params;
        frame.SelectedLabelOverride = CopyFrameString(options._SelectedLabel);
        frame.SearchPlaceholder = CopyFrameText(options._SearchPlaceholder);
        frame.Size = EffectiveComponentSize(options._Size);
        frame.RowHeight = TreeView::DefaultRowHeight(frame.Size);
        frame.ItemFontSize = PickerCore::FontSize(options);
        frame.Anchor = options._Anchor;
        frame.Status = options._Status;
        frame.Disabled = options.Behavior.Disabled.Or(false);
        frame.Clearable = options._Clearable;
        frame.ShowChevron = options._ShowChevron;
        frame.Searchable = options._Searchable;
        frame.ShowPath = options._ShowPath != 0;
        frame.SelectParents = options._SelectParents != 0;
        frame.SelectedLabel = TriggerLabel(frame.SelectedLabelOverride, frame.ShowPath, params, state->SelectedNodeID);
        frame.Outcome.SelectedNodeID = state->SelectedNodeID;
        frame.Trigger = &PickerCore::BeginTrigger<Result>(id, options, frame.Size, options._Style, SizePixels(Em(c_defaultWidthEm)), options._Status);
        return *frame.Trigger;
    }

    SString SelectedLabel(const State* state)
    {
        const BuildFrame* frame = state ? state->Scope.Current() : nullptr;
        return frame ? frame->SelectedLabel : SString{};
    }

    ElementResult EndTrigger(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndTrigger();
        const bool disabled = frame.Disabled;
        const bool clearClicked = PickerCore::EndTriggerAffixes(frame.Clearable && !disabled && state->SelectedNodeID != 0,
            frame.ShowChevron ? IconId::ChevronDown : IconId{});
        const ElementResult trigger = Button::End<Result>();

        Result& result = frame.Outcome;
        if (!disabled && (clearClicked || PickerCore::TakeClear(trigger, !frame.Clearable, state->SelectedNodeID != 0)))
        {
            state->SelectedNodeID = 0;
            TreeView::ClearSelection(state->Tree);
            frame.SelectedLabel = {};
            result.SelectedNodeID = 0;
            result.SelectionChanged = true;
            result.Cleared = true;
            Close(state);
        }
        else
        {
            if (PickerCore::TakeToggle(trigger, &state->Core, disabled) == PickerCore::Toggle::Opened) Open(state);
            if (!Overlay::IsShowing(&state->Core) && !disabled)
            {
                for (const KeyboardOp& op : trigger.Keyboard)
                {
                    if (op.Kind == KeyboardOpKind::Navigate && op.Navigate.DeltaY != 0) { Open(state); break; }
                }
            }
        }
        static_cast<ElementResult&>(result) = trigger;
        frame.Trigger->DataAs<Result>() = { state->SelectedNodeID, frame.Items.NodeCount, IsOpen(state), frame.SelectedLabel, frame.Status, {} };
        return trigger;
    }

    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const Options& options)
    {
        BeginTrigger(id, state, params, options);
        PickerCore::ValueLabel(state->Scope.Frame->SelectedLabel, CopyFrameString(options._Placeholder));
        return EndTrigger(state);
    }

    Element& Begin(const SChar* id, State* state)
    {
        S_FAIL_IF(!id || !state);
        if (!state->Scope.Current())
        {
            state->Scope.Push();
            Close(state);
        }
        BuildFrame& frame = state->Scope.BeginPopup();

        const Params& params = frame.Items;
        const ComponentSize size = frame.Size;
        const bool searchable = frame.Searchable && params.LabelAt != nullptr;
        const Overlay::FlyoutOptions flyoutOptions = Overlay::SurfaceDefaults(size).Column().Padding(Padding(0)).Gap(0);
        const auto coreParams = PickerCore::ListFlyoutParams(frame.Trigger, frame.Anchor, flyoutOptions, size,
            { .Count = params.NodeCount, .MaxRows = params.PopupMaxRows, .RowHeight = frame.RowHeight, .Searchable = searchable, .ReserveEmptyRow = true });
        Element& flyout = Overlay::BeginFlyout(id, &state->Core, coreParams, flyoutOptions);
        if (!Overlay::AcceptsContent(&state->Core)) return flyout;

        if (searchable)
        {
            frame.Search = state->Search.Build(S("__ts_search"), state->Core, size, frame.SearchPlaceholder);
            frame.SearchText = frame.Search.Query;
        }
        frame.SearchActive = !SString_IsEmpty(frame.Search.Query);
        if (frame.SearchActive)
        {
            frame.Filtered = FilterNodes(params, frame.Search.Query);
            frame.FilteredCtx = { params.LabelAt, params.LabelContext, frame.Filtered.OriginalIndices };
        }
        if (frame.Search.Cancelled) Close(state);

        const Node* activeNodes = frame.SearchActive ? frame.Filtered.Nodes : params.Nodes;
        const i64 activeCount = frame.SearchActive ? frame.Filtered.Count : params.NodeCount;
        if (activeCount == 0)
        {
            PickerCore::NoMatches(S("__ts_empty"), true);
            return flyout;
        }

        TreeView::Params tvParams = {};
        tvParams.Nodes = activeNodes;
        tvParams.NodeCount = activeCount;
        tvParams.NodesRevision = frame.SearchActive ? 0 : params.NodesRevision;
        tvParams.RowHeight = frame.RowHeight;
        tvParams.ForceExpanded = frame.SearchActive ? 1u : 0u;
        tvParams.LabelAt = frame.SearchActive ? FilteredLabelAt : params.LabelAt;
        tvParams.LabelContext = frame.SearchActive ? (void*)&frame.FilteredCtx : params.LabelContext;

        TreeView::Begin(S("__ts_tree"), state->Tree, tvParams,
            TreeView::Options{}
                .Width(SizeFill())
                .Height(SizeFill())
                .FlexGrow(1)
                .Border(Border(0))
                .BackgroundColor(Color{})
                .BorderRadius(BorderRadius(0))
                .SuppressKeyboardFocusRing()
                .Size(size));

        if (!searchable && Overlay::IsFreshOpen(&state->Core)) TreeView::RequestFocus(state->Tree);
        for (const KeyboardOp& op : frame.Search.Keyboard)
            if (op.Kind == KeyboardOpKind::Navigate && op.Navigate.DeltaY) TreeView::Navigate(state->Tree, op.Navigate);
        frame.ListStarted = true;
        frame.FirstVisibleRow = TreeView::FirstVisibleRow(state->Tree);
        frame.LastVisibleRow = TreeView::LastVisibleRow(state->Tree);
        return flyout;
    }

    bool AcceptsContent(const State* state) { return state && state->Scope.AcceptsContent(); }
    i64 FirstVisibleRow(const State* state) { return state ? state->Scope.FirstVisibleRow() : 0; }
    i64 LastVisibleRow(const State* state) { return state ? state->Scope.LastVisibleRow() : 0; }

    TreeView::RowInfo Row(const State* state, i64 row)
    {
        if (!AcceptsContent(state)) return {};
        TreeView::RowInfo info = TreeView::Row(state->Tree, row);
        const BuildFrame& frame = *state->Scope.Frame;
        if (info.NodeID != 0 && frame.SearchActive) info.NodeIndex = frame.Filtered.OriginalIndices[info.NodeIndex];
        return info;
    }

    Element& BeginItem(State* state, i64 row)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.BeginItem();
        frame.OpenRow = TreeView::Row(state->Tree, row);
        return TreeView::BeginRow(state->Tree, row);
    }

    ElementResult EndItem(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndItem();
        const ElementResult result = TreeView::EndRow(state->Tree);
        if (result.Activated() && frame.ActivatedNodeID == 0)
        {
            frame.ActivatedNodeID = frame.OpenRow.NodeID;
            frame.ActivatedHasChildren = frame.OpenRow.HasChildren != 0;
            frame.ActivatedIsExpanded = frame.OpenRow.IsExpanded != 0;
        }
        return result;
    }

    ElementResult BuildItem(State* state, i64 row, SString label)
    {
        if (!AcceptsContent(state)) return {};
        BeginItem(state, row);
        PickerCore::Label(CopyFrameString(label), state->Scope.Frame->ItemFontSize, Theme::GetColor(Theme::ColorToken::Text));
        return EndItem(state);
    }

    Result End(State* state)
    {
        S_FAIL_IF(!state);
        BuildFrame& frame = state->Scope.EndPopup();
        const Params& params = frame.Items;
        Result& result = frame.Outcome;

        if (frame.ListStarted)
        {
            frame.ListStarted = false;
            const TreeView::Result treeResult = TreeView::End(state->Tree);
            u64 commitNodeID = 0;
            if (!treeResult.Toggled)
            {
                if (frame.ActivatedNodeID != 0)
                {
                    if (!frame.SelectParents && frame.ActivatedHasChildren)
                        TreeView::SetExpanded(state->Tree, frame.ActivatedNodeID, !frame.ActivatedIsExpanded);
                    else
                        commitNodeID = frame.ActivatedNodeID;
                }
                else if (frame.Search.Submitted || treeResult.Activated())
                {
                    const u64 cursorID = TreeView::CursorNodeID(state->Tree);
                    if (cursorID != 0)
                    {
                        const i64 cIdx = TreeView::FindNodeIndex(params.Nodes, params.NodeCount, cursorID);
                        const bool isParent = cIdx >= 0 && params.Nodes[cIdx].HasChildren != 0;
                        if (!frame.SelectParents && isParent)
                            TreeView::SetExpanded(state->Tree, cursorID, !TreeView::IsExpanded(state->Tree, cursorID));
                        else
                            commitNodeID = cursorID;
                    }
                }
            }

            if (commitNodeID != 0)
            {
                state->SelectedNodeID = commitNodeID;
                result.SelectedNodeID = commitNodeID;
                result.SelectionChanged = true;
                frame.SelectedLabel = TriggerLabel(frame.SelectedLabelOverride, frame.ShowPath, params, commitNodeID);
                Close(state);
            }
        }
        const Overlay::FlyoutResult flyoutResult = PickerCore::EndListFlyout(&state->Core, state->Search);
        result.Closed = flyoutResult.Closed;
        if (frame.Trigger)
        {
            frame.Trigger->DataAs<Result>() = { state->SelectedNodeID, params.NodeCount, IsOpen(state), frame.SelectedLabel, frame.Status, frame.SearchText };
        }
        return result;
    }

    Result Build(const SChar* id, State* state, const Params& params, const Options& options)
    {
        BuildTrigger(id, state, params, options);
        Begin(Overlay::SuffixedID(id, S("_flyout")), state);
        if (AcceptsContent(state))
        {
            const i64 last = LastVisibleRow(state);
            for (i64 row = FirstVisibleRow(state); row < last; ++row)
            {
                const TreeView::RowInfo info = Row(state, row);
                if (info.NodeID == 0) break;
                BuildItem(state, row, params.LabelAt ? params.LabelAt(info.NodeIndex, params.LabelContext) : SString{});
            }
        }
        return End(state);
    }
}
