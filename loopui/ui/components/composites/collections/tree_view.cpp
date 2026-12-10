#include "loopui/pch.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/internal/id_table.h"
#include "loopui/ui/components/internal/type_ahead.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/composites/internal/grid_core.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/scrollbar.h"

#include <string.h>

namespace UI::TreeView
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena) { return Collections::CaptureView(data, arena); }
    namespace
    {
        enum ExpandState : u8
        {
            ExpandStateEmpty = 0,
            ExpandStateOccupied = 1 << 0,
            ExpandStateExpanded = 1 << 1,
        };

        // The nodes whose state differs from DefaultExpanded, or that were set explicitly.
        struct ExpandMap
        {
            IdTable Table = { .Name = "tree expansion" };
            u32 Revision = 0;
            u8 DefaultExpanded = 0;
        };

        bool ExpandMapGet(const ExpandMap* map, u64 id)
        {
            const u8 state = IdTableGet(&map->Table, id);
            return state ? (state & ExpandStateExpanded) != 0 : map->DefaultExpanded != 0;
        }

        void ExpandMapSet(ExpandMap* map, u64 id, bool expanded)
        {
            const bool was = ExpandMapGet(map, id);
            IdTableSet(&map->Table, id, (u8)(ExpandStateOccupied | (expanded ? ExpandStateExpanded : 0)));
            if (was != expanded) map->Revision++;
        }

        void ExpandMapSetAll(ExpandMap* map, bool expanded)
        {
            if (map->Table.Count == 0 && map->DefaultExpanded == (u8)expanded) return;
            IdTableClear(&map->Table);
            map->DefaultExpanded = expanded;
            map->Revision++;
        }

        void ExpandMapRelease(ExpandMap* map)
        {
            if (map) IdTableRelease(&map->Table);
        }

        struct TreeAdjacency
        {
            struct Slot
            {
                u64 ID;
                i32 Index;
            };

            Slot* Table = nullptr;
            u32 TableMask = 0;
            i32* FirstChild = nullptr;
            i32* NextSibling = nullptr;
            i32 FirstRoot = -1;

            Slot* Probe(u64 id) const
            {
                u32 slot = UI::Internal::IdTableHome(id, TableMask);
                while (Table[slot].ID != 0 && Table[slot].ID != id) slot = (slot + 1) & TableMask;
                return &Table[slot];
            }

            i32 FindIndex(u64 id) const
            {
                if (id == 0 || !Table) return -1;
                const Slot* slot = Probe(id);
                return slot->ID == id ? slot->Index : -1;
            }
        };

        TreeAdjacency BuildTreeAdjacency(SArena* scratch, const Node* nodes, i64 nodeCount)
        {
            TreeAdjacency adj = {};
            if (!nodes || nodeCount <= 0) return adj;
            S_FAIL_IF(nodeCount > (1 << 30), S("UI::TreeView: node count exceeds maximum supported size"));
            const i32 count = (i32)nodeCount;

            u32 capacity = 16;
            while ((u64)capacity < (u64)count * 2) capacity <<= 1;
            adj.TableMask = capacity - 1;
            adj.Table = SArena_PushArray<TreeAdjacency::Slot>(scratch, capacity);
            adj.FirstChild = SArena_PushArrayRaw<i32>(scratch, (size_t)count);
            adj.NextSibling = SArena_PushArrayRaw<i32>(scratch, (size_t)count);
            i32* lastChild = SArena_PushArrayRaw<i32>(scratch, (size_t)count);
            memset(adj.FirstChild, 0xFF, sizeof(i32) * (size_t)count);
            memset(adj.NextSibling, 0xFF, sizeof(i32) * (size_t)count);
            memset(lastChild, 0xFF, sizeof(i32) * (size_t)count);

            for (i32 i = 0; i < count; ++i)
            {
                const u64 id = nodes[i].ID;
                if (id == 0) continue;
                TreeAdjacency::Slot* slot = adj.Probe(id);
                if (slot->ID == 0) *slot = { id, i };
            }

            i32 lastRoot = -1;
            for (i32 i = 0; i < count; ++i)
            {
                const u64 parentID = nodes[i].ParentID;
                if (parentID == 0)
                {
                    (lastRoot < 0 ? adj.FirstRoot : adj.NextSibling[lastRoot]) = i;
                    lastRoot = i;
                    continue;
                }
                const i32 parentIdx = adj.FindIndex(parentID);
                if (parentIdx < 0 || parentIdx == i) continue;
                (lastChild[parentIdx] < 0 ? adj.FirstChild[parentIdx] : adj.NextSibling[lastChild[parentIdx]]) = i;
                lastChild[parentIdx] = i;
            }
            return adj;
        }

        struct ScopedTreeArena
        {
            SArenaTemp Scratch = {};
            SArena* Owned = nullptr;
            SArena* Arena = nullptr;

            explicit ScopedTreeArena(i64 nodeCount)
            {
                if (nodeCount <= 4096)
                {
                    Scratch = SArena_BeginScratch();
                    Arena = Scratch.Arena;
                }
                else
                {
                    Owned = SArena_Create({ .Name = "tree adjacency", .Reserve = (size_t)nodeCount * 96 + 65536 });
                    Arena = Owned;
                }
            }

            ~ScopedTreeArena()
            {
                if (Owned) SArena_Release(Owned);
                else SArena_EndScratch(Scratch);
            }
        };

        void ExpandMapSetSubtrees(ExpandMap* expandState, const Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount, bool expanded)
        {
            if (!expandState || !nodes || nodeCount <= 0 || !rootIDs || rootCount <= 0) return;

            ScopedTreeArena temp(nodeCount);
            const TreeAdjacency adj = BuildTreeAdjacency(temp.Arena, nodes, nodeCount);
            u8* visited = SArena_PushArray<u8>(temp.Arena, (size_t)nodeCount);
            i32* stack = SArena_PushArrayRaw<i32>(temp.Arena, (size_t)nodeCount);
            i32 stackDepth = 0;

            auto push = [&](i32 idx)
            {
                if (idx >= 0 && !visited[idx])
                {
                    visited[idx] = 1;
                    stack[stackDepth++] = idx;
                }
            };
            for (i64 r = 0; r < rootCount; ++r) push(adj.FindIndex(rootIDs[r]));
            while (stackDepth > 0)
            {
                const i32 idx = stack[--stackDepth];
                if (nodes[idx].HasChildren) ExpandMapSet(expandState, nodes[idx].ID, expanded);
                for (i32 child = adj.FirstChild[idx]; child >= 0; child = adj.NextSibling[child]) push(child);
            }
        }

        struct VisibleRow
        {
            i64 OriginalIndex;
            u64 NodeID;
            u8 IndentLevel;
            u8 HasChildren : 1;
            u8 IsExpanded : 1;
        };

        void PushVisibleRow(SArray<VisibleRow>* rows, i64 originalIndex, const Node& node, u16 depth, bool expanded)
        {
            SArray_Push(rows, VisibleRow{
                originalIndex,
                node.ID,
                depth > 0xFF ? (u8)0xFF : (u8)depth,
                node.HasChildren,
                (u8)expanded,
            });
        }

        // Zero-allocation single-pass flatten for DFS pre-order inputs; returns false if any node's
        // parent is not on the active ancestor stack (out-of-order, orphan, cycle, or depth >= 256).
        bool TryFlattenTreePreOrder(SArray<VisibleRow>* rows, const Node* nodes, i64 nodeCount,
            const ExpandMap* expandState, bool forceExpanded)
        {
            struct AncestorEntry
            {
                u64 ID;
                u16 Depth;
                bool ChildrenVisible;
            };
            constexpr i32 c_maxFastDepth = 256;
            AncestorEntry stack[c_maxFastDepth];
            i32 stackDepth = 0;

            for (i64 i = 0; i < nodeCount; ++i)
            {
                const Node& node = nodes[i];
                u16 depth = 0;
                bool visible = true;

                if (node.ParentID == 0)
                {
                    stackDepth = 0;
                }
                else
                {
                    i32 parentSlot = 0;
                    for (i32 s = stackDepth; s > 0; --s)
                    {
                        if (stack[s - 1].ID == node.ParentID)
                        {
                            parentSlot = s;
                            break;
                        }
                    }
                    if (parentSlot == 0) return false;
                    stackDepth = parentSlot;
                    const AncestorEntry& parent = stack[parentSlot - 1];
                    depth = (u16)(parent.Depth + 1);
                    visible = parent.ChildrenVisible;
                }

                const bool expanded = visible && node.HasChildren && (forceExpanded || ExpandMapGet(expandState, node.ID));
                if (visible) PushVisibleRow(rows, i, node, depth, expanded);
                if (node.HasChildren)
                {
                    if (stackDepth >= c_maxFastDepth) return false;
                    stack[stackDepth++] = { node.ID, depth, expanded };
                }
            }
            return true;
        }

        void FlattenTree(SArray<VisibleRow>* rows, const Node* nodes, i64 nodeCount, const ExpandMap* expandState,
            bool forceExpanded = false)
        {
            SArray_Clear(rows);
            if (!nodes || nodeCount <= 0) return;
            if (TryFlattenTreePreOrder(rows, nodes, nodeCount, expandState, forceExpanded)) return;

            SArray_Clear(rows);
            ScopedTreeArena temp(nodeCount);
            const TreeAdjacency adj = BuildTreeAdjacency(temp.Arena, nodes, nodeCount);

            // Nodes reachable from roots (ParentID == 0, in-degree 0) form a strict forest because
            // every node has a single ParentID (in-degree <= 1), so cycles cannot be reached here.
            struct Frame
            {
                i32 NextChild;
                u16 Depth;
            };
            Frame* stack = SArena_PushArrayRaw<Frame>(temp.Arena, (size_t)nodeCount);
            i32 stackDepth = 0;
            if (adj.FirstRoot >= 0) stack[stackDepth++] = { adj.FirstRoot, 0 };

            while (stackDepth > 0)
            {
                Frame& top = stack[stackDepth - 1];
                if (top.NextChild < 0)
                {
                    --stackDepth;
                    continue;
                }

                const i32 i = top.NextChild;
                top.NextChild = adj.NextSibling[i];

                const Node& node = nodes[i];
                const u16 depth = top.Depth;
                const bool expanded = node.HasChildren && (forceExpanded || ExpandMapGet(expandState, node.ID));
                PushVisibleRow(rows, i, node, depth, expanded);

                if (expanded && adj.FirstChild[i] >= 0)
                    stack[stackDepth++] = { adj.FirstChild[i], depth < 0xFFFF ? (u16)(depth + 1) : depth };
            }
        }
    }

    struct State
    {
        ListCore::State* Core = nullptr;
        SelectionCore::State Sel = {};
        TypeAhead::State TypeAhead = {};
        GridCore::State* GridState = nullptr;
        ExpandMap ExpandState;

        // The last node the user opened or closed since End last reported one.
        u64 ToggledNodeID = 0;
        u8 ToggledExpanded : 1 = false;
        // Deferred ancestor expansion for RevealNode called outside Begin..End.
        u64 PendingRevealNodeID = 0;
        u8 PendingRevealBuilds = 0;

        Element* _FrameOuter = nullptr;
        Params _FrameParams = {};
        i64 _FrameCurrentRow = -1;
        i32 _FrameCurrentColumn = -1;
        bool _FocusRequested = false;
        u8 _FrameBodyStarted : 1 = false;
        Padding _FrameTreePadding = {};
        ComponentSize _FrameSize = ComponentSize::Medium;
        u8 _FrameKeyboardFocusable : 1 = true;
        u8 _FrameChevronClicked : 1 = false;
        u16 _FrameChevronModifiers = 0;

        // Holds only the flattened rows, which stay valid until the next build (SelectAll reads them between builds).
        SArray<VisibleRow> Rows = {};
        // What the rows were flattened from, when the caller gave a NodesRevision.
        const Node* FlattenedNodes = nullptr;
        i64 FlattenedNodeCount = 0;
        u64 FlattenedNodesRevision = 0;
        u32 FlattenedExpansion = 0;
        u8 FlattenedForceExpanded : 1 = false;
        f32 _FrameIndentWidth = 0.0f;
    };

    static const VisibleRow* VisibleRowAt(const State* state, i64 index)
    {
        if (!state || index < 0 || index >= (i64)state->Rows.Count) return nullptr;
        return &state->Rows.Data[index];
    }

    static i64 FindVisibleIndexForNodeID(const State* state, u64 nodeID)
    {
        for (i64 i = 0; i < (i64)state->Rows.Count; ++i)
        {
            if (state->Rows.Data[i].NodeID == nodeID) return i;
        }
        return -1;
    }

    static SelectionCore::Rows RowsOf(const State* state)
    {
        SelectionCore::Rows rows = {};
        rows.Count = (i64)state->Rows.Count;
        rows.IDAt = [](const void* context, i64 index) { return ((const State*)context)->Rows.Data[index].NodeID; };
        rows.IndexOf = [](const void* context, u64 id) { return FindVisibleIndexForNodeID((const State*)context, id); };
        rows.Context = state;
        return rows;
    }

    // A toggle by the user, which End reports; SetExpanded and the like are the app's own.
    static void Toggle(State* state, u64 nodeID, bool expanded)
    {
        ExpandMapSet(&state->ExpandState, nodeID, expanded);
        state->ToggledNodeID = nodeID;
        state->ToggledExpanded = expanded;
    }

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::TreeView::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Core = ListCore::MakeState();
        state->GridState = GridCore::MakeState();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        ListCore::ReleaseState(state->Core);
        SelectionCore::Release(&state->Sel);
        GridCore::ReleaseState(state->GridState);
        ExpandMapRelease(&state->ExpandState);
        SArray_ReleaseOwned(&state->Rows);
        g_statePool.Free(state);
    }

    u64 CursorNodeID(const State* state) { return state ? state->Sel.Cursor : 0; }

    void SetCursorNodeID(State* state, u64 nodeID)
    {
        if (state) state->Sel.Cursor = nodeID;
    }

    bool IsSelected(const State* state, u64 nodeID) { return state && SelectionCore::Contains(&state->Sel, nodeID); }

    void SelectOnlyNode(State* state, u64 nodeID)
    {
        if (state) SelectionCore::SelectOnly(&state->Sel, nodeID);
    }

    void RequestFocus(State* state)
    {
        if (state) state->_FocusRequested = true;
    }

    i64 SelectionCount(const State* state) { return state ? SelectionCore::Count(&state->Sel) : 0; }

    void ClearSelection(State* state)
    {
        if (state) SelectionCore::Clear(&state->Sel);
    }

    void SelectAll(State* state)
    {
        if (state) SelectionCore::SelectAll(&state->Sel, RowsOf(state));
    }

    bool IsExpanded(const State* state, u64 nodeID)
    {
        if (!state) return false;
        return ExpandMapGet(&state->ExpandState, nodeID);
    }

    void SetExpanded(State* state, u64 nodeID, bool expanded)
    {
        if (state) ExpandMapSet(&state->ExpandState, nodeID, expanded);
    }

    void SetSubtreesExpanded(State* state, const Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount, bool expanded)
    {
        if (!state) return;
        ExpandMapSetSubtrees(&state->ExpandState, nodes, nodeCount, rootIDs, rootCount, expanded);
    }

    void ExpandAll(State* state)
    {
        if (state) ExpandMapSetAll(&state->ExpandState, true);
    }

    void CollapseAll(State* state)
    {
        if (state) ExpandMapSetAll(&state->ExpandState, false);
    }

    u32 ExpansionRevision(const State* state) { return state ? state->ExpandState.Revision : 0; }

    i64 FirstVisibleRow(const State* state) { return state ? ListCore::FirstVisibleRow(state->Core) : 0; }

    i64 LastVisibleRow(const State* state) { return state ? ListCore::LastVisibleRow(state->Core) : 0; }

    f32 RowHeight(const State* state) { return state ? ListCore::RowHeight(state->Core) : 0.0f; }

    f32 DefaultRowHeight(Opt<ComponentSize> size) { return ComputeControlHeight(EffectiveComponentSize(size)); }

    RowInfo Row(const State* state, i64 visibleRow)
    {
        const VisibleRow* row = VisibleRowAt(state, visibleRow);
        if (!row) return {};
        return { row->NodeID, row->OriginalIndex, row->IndentLevel, row->IsExpanded, row->HasChildren };
    }

    namespace
    {
        i64 FindNodeIndexForID(const Params& params, u64 nodeID)
        {
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (params.Nodes[i].ID == nodeID) return i;
            }
            return -1;
        }

        template <typename Fn>
        bool WalkAncestors(const Params& params, u64 nodeID, Fn&& visit)
        {
            if (!params.Nodes || params.NodeCount <= 0 || nodeID == 0) return false;
            i64 index = FindNodeIndexForID(params, nodeID);
            if (index < 0) return false;
            for (i64 hops = 0; hops < params.NodeCount; ++hops)
            {
                const u64 parentID = params.Nodes[index].ParentID;
                if (parentID == 0 || parentID == nodeID) break;
                if (!visit(parentID)) break;
                index = FindNodeIndexForID(params, parentID);
                if (index < 0 || params.Nodes[index].ParentID == parentID) break;
            }
            return true;
        }

        i64 ResolveCursorIndex(const State* state, const Params& params)
        {
            i64 cursor = FindVisibleIndexForNodeID(state, state->Sel.Cursor);
            if (cursor >= 0) return cursor;
            WalkAncestors(params, state->Sel.Cursor, [&](u64 parentID) {
                cursor = FindVisibleIndexForNodeID(state, parentID);
                return cursor < 0;
            });
            return cursor;
        }

        void TreeViewNavigate(State* state, const Input::NavigateInfo& nav)
        {
            if (!state || state->Rows.Count == 0 || !nav.Valid) return;

            const Params& params = state->_FrameParams;
            const i64 visibleCount = (i64)state->Rows.Count;
            i64 cursor = ResolveCursorIndex(state, params);

            if (nav.DeltaX == 0 || nav.DeltaUnit != Input::Unit::Char)
            {
                if (!ListCore::Navigate(state->Core, nav, &cursor) || cursor < 0) return;
                state->Sel.Cursor = state->Rows.Data[cursor].NodeID;
                ListCore::EnsureRowVisible(state->Core, cursor);
                return;
            }

            if (cursor < 0 || cursor >= visibleCount) return;
            const VisibleRow& row = state->Rows.Data[cursor];

            if (nav.DeltaX > 0)
            {
                if (!row.HasChildren) return;
                if (!row.IsExpanded) { Toggle(state, row.NodeID, true); return; }
                if (cursor + 1 >= visibleCount) return;
                cursor += 1;
            }
            else
            {
                if (row.HasChildren && row.IsExpanded) { Toggle(state, row.NodeID, false); return; }
                const u64 parentID = params.Nodes ? params.Nodes[row.OriginalIndex].ParentID : 0;
                const i64 parentVisIdx = parentID != 0 ? FindVisibleIndexForNodeID(state, parentID) : -1;
                if (parentVisIdx < 0) return;
                cursor = parentVisIdx;
            }

            state->Sel.Cursor = state->Rows.Data[cursor].NodeID;
            ListCore::EnsureRowVisible(state->Core, cursor);
        }

        void HandleCoreKeyboard(ListCore::State*, Element* scroll, void* context)
        {
            State* state = (State*)context;
            if (!scroll || !scroll->State.IsKeyboardActive() || state->Rows.Count == 0) return;

            for (Event* event = nullptr; NextEvent(&event);)
            {
                if (event->Kind != EventKind::Key || event->Modifiers != ::Input::Modifier::Alt) continue;
                if (event->Key != ::Input::Keys::ArrowRight && event->Key != ::Input::Keys::ArrowLeft) continue;
                if (event->KeyPhase != ::Input::KeyPhase::Release)
                {
                    if (const VisibleRow* row = VisibleRowAt(state, ResolveCursorIndex(state, state->_FrameParams)))
                    {
                        ExpandMapSetSubtrees(&state->ExpandState, state->_FrameParams.Nodes, state->_FrameParams.NodeCount, &row->NodeID, 1,
                            event->Key == ::Input::Keys::ArrowRight);
                    }
                }
                ConsumeEvent(event);
            }

            const KeyboardInput kb = TakeKeyboardInput(scroll);
            if (kb.Navigate.Valid)
            {
                const u64 previous = state->Sel.Cursor;
                TreeViewNavigate(state, kb.Navigate);
                if (state->Sel.Cursor != previous)
                    SelectionCore::CursorMoved(&state->Sel, RowsOf(state), previous, kb.Modifiers, state->_FrameParams.MultiSelect);
            }
            else if (kb.Edit.Valid && kb.Edit.Op == Input::EditOp::SelectAll && state->_FrameParams.MultiSelect)
            {
                SelectAll(state);
            }
        }

        bool ExpandAncestors(State* state, const Params& params, u64 nodeID)
        {
            return WalkAncestors(params, nodeID, [&](u64 parentID) {
                ExpandMapSet(&state->ExpandState, parentID, true);
                return true;
            });
        }
    }

    void Navigate(State* state, const Input::NavigateInfo& nav) { TreeViewNavigate(state, nav); }

    void RevealNode(State* state, u64 nodeID, bool select)
    {
        if (!state || nodeID == 0) return;
        if (state->_FrameOuter && ExpandAncestors(state, state->_FrameParams, nodeID))
        {
            state->PendingRevealNodeID = 0;
            state->PendingRevealBuilds = 0;
        }
        else
        {
            state->PendingRevealNodeID = nodeID;
            state->PendingRevealBuilds = 4;
        }
        if (select) SelectOnlyNode(state, nodeID);
        else state->Sel.Cursor = nodeID;
        // A few builds: nodes the app gives lazily arrive once it sees the parents open.
        SelectionCore::RequestReveal(&state->Sel, nodeID);
    }

    static void EmitTreeBody(State* state)
    {
        if (state->_FrameBodyStarted) return;
        const Params& params = state->_FrameParams;
        const bool hasColumns = params.ColumnCount > 0;

        GridCore::BodyParams body = {};
        body.ListParams = GridCore::ListParamsOf(params, (i64)state->Rows.Count);
        body.Rows = RowsOf(state);
        body.BodyPadding = params.BodyPadding ? params.BodyPadding : (!hasColumns ? Opt<Padding>(state->_FrameTreePadding) : Opt<Padding>{});
        body.HandleKeyboard = HandleCoreKeyboard;
        body.KeyboardContext = state;
        body.WrapperID = S("__tree_body");
        body.HasColumns = hasColumns;
        body.MultiSelect = params.MultiSelect;
        body.KeyboardFocusable = state->_FrameKeyboardFocusable;
        body.SuppressKeyboardFocusRing = state->_FrameOuter && state->_FrameOuter->Behavior.SuppressKeyboardFocusRing;

        GridCore::BeginBody(state->GridState, state->Core, &state->Sel, body, &state->_FocusRequested);
        state->_FrameCurrentRow = ListCore::FirstVisibleRow(state->Core);
        state->_FrameBodyStarted = true;
    }

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options)
    {
        const bool hasColumns = params.ColumnCount > 0;
        const ComponentSize treeSize = EffectiveComponentSize(options._Size);
        const Padding treePadding = options.Layout.Padding.Or(Padding(CollectionSurfaceInset(treeSize)));

        ElementOptions outerOpts = MergeElementOptions(options,
            ListCore::SurfaceDefaults(hasColumns ? FlexDirection::Column : FlexDirection::Row));
        outerOpts.Layout.Padding = hasColumns ? treePadding : Padding{};
        if (hasColumns)
        {
            outerOpts.Layout.Direction = FlexDirection::Column;
            outerOpts.Layout.Overflow = Overflow::Hidden;
        }
        outerOpts.Behavior.MouseClickable = true;

        Element& outer = MakeElement<Result>(id, outerOpts);
        BeginParent(&outer);

        state->_FrameParams = params;
        if (state->_FrameParams.RowHeight <= 0.0f) state->_FrameParams.RowHeight = DefaultRowHeight(treeSize);
        state->_FrameOuter = &outer;
        state->_FrameBodyStarted = false;

        if (state->PendingRevealNodeID != 0)
        {
            if (ExpandAncestors(state, params, state->PendingRevealNodeID) || state->PendingRevealBuilds <= 1)
            {
                state->PendingRevealNodeID = 0;
                state->PendingRevealBuilds = 0;
            }
            else
            {
                --state->PendingRevealBuilds;
            }
        }

        state->_FrameIndentWidth = params.IndentWidth > 0.0f ? params.IndentWidth : (f32)Sp(Theme::Spacing::S);

        const bool unchanged = params.NodesRevision != 0 && params.NodesRevision == state->FlattenedNodesRevision
            && params.Nodes == state->FlattenedNodes && params.NodeCount == state->FlattenedNodeCount
            && state->ExpandState.Revision == state->FlattenedExpansion && params.ForceExpanded == state->FlattenedForceExpanded;
        if (!unchanged)
        {
            if (!state->Rows.OwnedArena && params.Nodes && params.NodeCount > 0)
                state->Rows = SArray_MakeOwned<VisibleRow>(1024, "tree rows");
            FlattenTree(&state->Rows, params.Nodes, params.NodeCount, &state->ExpandState, params.ForceExpanded);
            state->FlattenedNodes = params.Nodes;
            state->FlattenedNodeCount = params.NodeCount;
            state->FlattenedNodesRevision = params.NodesRevision;
            state->FlattenedExpansion = state->ExpandState.Revision;
            state->FlattenedForceExpanded = params.ForceExpanded;
        }

        state->_FrameTreePadding = hasColumns ? Padding{} : treePadding;
        state->_FrameSize = treeSize;
        state->_FrameKeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
        if (hasColumns)
        {
            f32 outerWidth = (f32)(outer.Geometry.ContentRect.Right - outer.Geometry.ContentRect.Left);
            GridCore::BeginFrame(state->GridState, state->Core, GridCore::ParamsOf(params, treeSize, Theme::GetColor(Theme::ColorToken::Background)), outerWidth);

            if (params.CustomHeader) return outer;
            if (params.ShowHeader) GridCore::EmitDefaultHeader(state->GridState);
        }
        else
        {
            GridCore::SkipFrame(state->GridState);
        }

        EmitTreeBody(state);
        return outer;
    }

    static void EmitIndentAndChevron(State* state)
    {
        const VisibleRow* vr = VisibleRowAt(state, state->_FrameCurrentRow);
        if (!vr) return;

        state->_FrameChevronClicked = false;
        state->_FrameChevronModifiers = 0;

        const u16 indentPx = (u16)max(0.0f, (f32)vr->IndentLevel * state->_FrameIndentWidth);
        if (indentPx > 0) MakeElement(S("__tv_indent"), ElementOptions{}.Width(SizePixels(indentPx)).Height(SizePixels(0)));
        if (!state->_FrameParams.ShowExpandIcons) return;

        const f32 chevronWidth = (f32)Sp(Theme::Spacing::L);
        if (vr->HasChildren)
        {
            const f32 rowHeight = ListCore::RowHeight(state->Core);
            const u16 rowCR = CornerRadiusForHeight(rowHeight);
            const ElementResult chevron = IconButton(S("__tv_chevron"), vr->IsExpanded ? IconId::ChevronDown : IconId::ChevronRight,
                ButtonOptions{}
                    .Ghost()
                    .SuppressInteractionOverlays()
                    .KeyboardFocusable(false)
                    .Width(SizePixels((u16)chevronWidth))
                    .Height(SizeFill())
                    .Padding(Padding(0))
                    .Border(Border(0))
                    .BorderRadius(BorderRadius(ClampCornerRadius(rowCR, chevronWidth, rowHeight)))
                    .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary))
                    .FontSize(Em(Theme::Type::Caption)));

            state->_FrameChevronClicked = chevron.Activated();
            if (state->_FrameChevronClicked) state->_FrameChevronModifiers = chevron.Modifiers;
        }
        else if (const u16 chevronPx = (u16)max(0.0f, chevronWidth); chevronPx > 0)
        {
            MakeElement(S("__tv_leaf_spacer"), ElementOptions{}.Width(SizePixels(chevronPx)).Height(SizePixels(0)));
        }

        if (const u16 gap = ComponentGap(state->_FrameSize); gap > 0)
            MakeElement(S("__tv_chevron_gap"), ElementOptions{}.Width(SizePixels(gap)).Height(SizePixels(0)));
    }

    Element& BeginRow(State* state, const ElementOptions& options)
    {
        const VisibleRow* visibleRow = VisibleRowAt(state, state->_FrameCurrentRow);
        S_FAIL_IF(!visibleRow, S("Tree row must have a model key"));

        const bool isSelected = visibleRow->NodeID == state->Sel.Cursor || SelectionCore::Contains(&state->Sel, visibleRow->NodeID);
        state->_FrameChevronClicked = false;
        state->_FrameChevronModifiers = 0;

        const f32 rowHeight = ListCore::RowHeight(state->Core);
        const u16 rowCR = CornerRadiusForHeight(rowHeight);

        ElementOptions defaults = {};
        defaults.Layout.Width = SizeFill();
        defaults.Layout.Padding = CollectionRowPadding();
        defaults.Layout.Direction = FlexDirection::Row;
        defaults.Layout.AlignItems = AlignItems::Center;
        defaults.Style.BorderRadius = state->_FrameOuter ? state->_FrameOuter->Style.BorderRadius : BorderRadius(rowCR);
        if (isSelected)
        {
            defaults.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::Selection);
            defaults.Behavior.Selected = true;
        }

        ElementOptions merged = MergeElementOptions(options, defaults);
        merged.Layout.Height = SizePixels((u16)max(0.0f, rowHeight));
        if (state->_FrameParams.ColumnCount > 0)
        {
            merged.Layout.Width =
                GridCore::FixedColumns(state->GridState) ? SizePixels(GridCore::RowWidthPixels(state->GridState)) : SizeFill();
            merged.Layout.Padding = Padding{};
            merged.Layout.Direction = FlexDirection::Row;
            merged.Layout.AlignItems = AlignItems::Stretch;
        }
        merged.Behavior.Hoverable = true;
        merged.Behavior.MouseClickable = true;

        Element& row = MakeElement<Collections::RowResult>(KeyedID(S("__row"), visibleRow->NodeID), merged);
        row.DataAs<Collections::RowResult>() = { visibleRow->NodeID, state->_FrameCurrentRow, isSelected,
            visibleRow->IsExpanded != 0, visibleRow->IndentLevel };
        BeginParent(&row);
        state->_FrameCurrentColumn = state->_FrameParams.ColumnCount > 0 ? 0 : -1;

        if (state->_FrameParams.ColumnCount > 0)
        {
            GridCore::EmitFrozenSpacer(state->GridState);
            return row;
        }

        EmitIndentAndChevron(state);
        return row;
    }

    ElementResult EndRow(State* state)
    {
        Element* row = GetCurrentParent();
        const i64 visibleIndex = state->_FrameCurrentRow;
        const VisibleRow* visibleRow = VisibleRowAt(state, visibleIndex);
        state->_FrameCurrentRow++;
        state->_FrameCurrentColumn = -1;
        EndParent();
        ElementResult result = ResultFromElement(row);
        if (!visibleRow) return result;

        if (state->_FrameChevronClicked)
        {
            const bool expanded = !visibleRow->IsExpanded;
            if ((state->_FrameChevronModifiers & ::Input::Modifier::Alt) != 0)
                ExpandMapSetSubtrees(&state->ExpandState, state->_FrameParams.Nodes, state->_FrameParams.NodeCount, &visibleRow->NodeID, 1, expanded);
            Toggle(state, visibleRow->NodeID, expanded);
            return result;
        }

        const SelectionCore::Rows rows = RowsOf(state);
        const bool multiSelect = state->_FrameParams.MultiSelect;
        if (result.Activated()) SelectionCore::Click(&state->Sel, rows, visibleIndex, result.Modifiers, multiSelect);
        if (result.MouseDoubleClicked(::Input::PointerButton::Left) && visibleRow->HasChildren) Toggle(state, visibleRow->NodeID, !visibleRow->IsExpanded);
        if (result.Activating()) SelectionCore::PressRow(&state->Sel, rows, visibleIndex, result.Modifiers, multiSelect);
        return result;
    }

    Element& BeginCell(State* state, const ElementOptions& options)
    {
        const i32 col = state->_FrameCurrentColumn;
        const Color rowBase = ListCore::OpaqueRowColor(state->_FrameOuter ? state->_FrameOuter->Style.BackgroundColor : Color{},
            state->_FrameParams.AlternatingRows, state->_FrameCurrentRow);
        Element& cell = GridCore::BeginCell(state->GridState, col, rowBase, options, col == 0);
        if (col == 0) EmitIndentAndChevron(state);
        state->_FrameCurrentColumn = col + 1;
        return cell;
    }

    ElementResult EndCell(State* state) { return GridCore::EndCell(state->GridState, state->_FrameCurrentColumn - 1); }

    Element& BeginHeader(State* state) { return GridCore::BeginHeader(state->GridState); }

    ElementResult EndHeader(State* state)
    {
        ElementResult result = GridCore::EndHeader(state->GridState);
        EmitTreeBody(state);
        return result;
    }

    Element& BeginHeaderCell(State* state, u32 col, const ElementOptions& options)
    {
        return GridCore::BeginHeaderCell(state->GridState, col, options);
    }

    ElementResult EndHeaderCell(State* state) { return GridCore::EndHeaderCell(state->GridState); }

    namespace
    {
        SString VisibleLabelAt(i64 visibleRow, void* context)
        {
            const State* state = static_cast<const State*>(context);
            return state->_FrameParams.LabelAt(state->Rows.Data[visibleRow].OriginalIndex, state->_FrameParams.LabelContext);
        }

        void ApplyTypeAhead(State* state, SString typed)
        {
            if (!state->_FrameParams.LabelAt || !TypeAhead::Feed(&state->TypeAhead, typed)) return;
            const u64 previous = state->Sel.Cursor;
            const i64 found = TypeAhead::Find(state->TypeAhead, (i64)state->Rows.Count, FindVisibleIndexForNodeID(state, previous), VisibleLabelAt, state);
            if (found < 0) return;
            state->Sel.Cursor = state->Rows.Data[found].NodeID;
            SelectionCore::CursorMoved(&state->Sel, RowsOf(state), previous, 0, state->_FrameParams.MultiSelect);
            ListCore::EnsureRowVisible(state->Core, found);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }
    }

    Result End(State* state)
    {
        ElementResult coreResult = GridCore::EndBody(state->GridState, state->Core, &state->Sel, state->_FrameParams.ColumnCount > 0, S("__tree_hscrollbar"));
        ApplyTypeAhead(state, coreResult.Text);

        EndParent();
        ResultFromElement(state->_FrameOuter);

        state->_FrameOuter->DataAs<Result>() = { (i64)state->Rows.Count, FirstVisibleRow(state), LastVisibleRow(state),
            state->Sel.Cursor, SelectionCount(state) };
        Result result = MakeResult<Result>(coreResult, state->_FrameOuter);
        GridCore::ApplyHeaderEvent(state->GridState, &result);
        state->_FrameOuter = nullptr;
        state->_FrameParams = {};
        if (state->ToggledNodeID != 0)
        {
            result.Toggled = true;
            result.ToggledNodeID = state->ToggledNodeID;
            result.Expanded = state->ToggledExpanded;
            state->ToggledNodeID = 0;
        }
        return result;
    }
}
