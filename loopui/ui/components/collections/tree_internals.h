#pragma once

#include "loopui/ui/components/collections/tree_view.h"
#include "loopui/ui/components/collections/id_table.h"
#include "loopui/core/types/arena.h"

#include <string.h>

namespace UI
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
        // Changes whenever a node opens or closes.
        u32 Revision = 0;
        u8 DefaultExpanded = 0;
    };

    inline bool ExpandMapGet(const ExpandMap* map, u64 id)
    {
        const u8 state = IdTableGet(&map->Table, id);
        return state ? (state & ExpandStateExpanded) != 0 : map->DefaultExpanded != 0;
    }

    inline void ExpandMapSet(ExpandMap* map, u64 id, bool expanded)
    {
        const bool was = ExpandMapGet(map, id);
        IdTableSet(&map->Table, id, (u8)(ExpandStateOccupied | (expanded ? ExpandStateExpanded : 0)));
        if (was != expanded) map->Revision++;
    }

    inline void ExpandMapSetAll(ExpandMap* map, bool expanded)
    {
        if (map->Table.Count == 0 && map->DefaultExpanded == (u8)expanded) return;
        IdTableClear(&map->Table);
        map->DefaultExpanded = expanded;
        map->Revision++;
    }

    // The map can be used again afterwards.
    inline void ExpandMapRelease(ExpandMap* map)
    {
        if (map) IdTableRelease(&map->Table);
    }

    inline void ExpandMapSetSubtrees(ExpandMap* expandState, const TreeView::Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount,
        bool expanded)
    {
        if (!expandState || !nodes || nodeCount <= 0 || !rootIDs || rootCount <= 0) return;

        IdTable roots = { .Name = "tree subtree roots" };
        IdTable descendants = { .Name = "tree subtree nodes" };
        for (i64 i = 0; i < rootCount; ++i)
        {
            if (rootIDs[i] != 0) IdTableSet(&roots, rootIDs[i], 1);
        }

        for (i64 i = 0; i < nodeCount; ++i)
        {
            const TreeView::Node& node = nodes[i];
            const bool selectedRoot = IdTableGet(&roots, node.ID) != 0;
            const bool selectedDescendant = node.ParentID != 0 && IdTableGet(&descendants, node.ParentID) != 0;
            if (!selectedRoot && !selectedDescendant) continue;

            IdTableSet(&descendants, node.ID, 1);
            if (node.HasChildren) ExpandMapSet(expandState, node.ID, expanded);
        }

        IdTableRelease(&descendants);
        IdTableRelease(&roots);
    }

    struct VisibleRow
    {
        i64 OriginalIndex;
        u64 NodeID;
        u8 IndentLevel;
        u8 HasChildren : 1;
        u8 IsExpanded : 1;
    };

    // rowArena must hold nothing else: its chunks form one contiguous array.
    inline i64 FlattenTree(SArena* rowArena, SArena* scratch, const TreeView::Node* nodes, i64 nodeCount, const ExpandMap* expandState,
        VisibleRow** outRows, bool forceExpanded = false)
    {
        *outRows = nullptr;
        if (nodeCount <= 0) return 0;

        constexpr i64 c_rowChunk = 1024;
        VisibleRow* rows = nullptr;
        i64 rowCapacity = 0;
        i64 visibleCount = 0;

        struct AncestorEntry
        {
            u64 ID;
            u16 Depth;
            bool ChildrenVisible;
        };
        i64 stackCapacity = 64;
        AncestorEntry* ancestorStack = (AncestorEntry*)SArena_Alloc(scratch, sizeof(AncestorEntry) * stackCapacity, alignof(AncestorEntry));
        i64 stackDepth = 0;

        for (i64 i = 0; i < nodeCount; ++i)
        {
            const TreeView::Node& node = nodes[i];
            u16 depth = 0;
            bool visible = true;

            if (node.ParentID == 0)
            {
                stackDepth = 0;
            }
            else
            {
                i64 parentSlot = 0;
                for (i64 s = stackDepth; s > 0; --s)
                {
                    if (ancestorStack[s - 1].ID == node.ParentID)
                    {
                        parentSlot = s;
                        break;
                    }
                }

                if (parentSlot == 0)
                {
                    continue;
                }

                stackDepth = parentSlot;

                const AncestorEntry& parent = ancestorStack[parentSlot - 1];
                depth = parent.Depth < 0xFFFF ? (u16)(parent.Depth + 1) : parent.Depth;
                visible = parent.ChildrenVisible;
            }

            const bool expanded = visible && node.HasChildren && (forceExpanded || ExpandMapGet(expandState, node.ID));
            if (visible)
            {
                if (visibleCount == rowCapacity)
                {
                    VisibleRow* chunk = (VisibleRow*)SArena_Alloc(rowArena, sizeof(VisibleRow) * c_rowChunk, alignof(VisibleRow));
                    S_FAIL_IF(rows && chunk != rows + rowCapacity, S("FlattenTree: the row arena must hold only the rows"));
                    if (!rows) rows = chunk;
                    rowCapacity += c_rowChunk;
                }
                rows[visibleCount++] = {
                    i,
                    node.ID,
                    depth > 0xFF ? (u8)0xFF : (u8)depth,
                    node.HasChildren,
                    (u8)expanded,
                };
            }

            if (node.HasChildren)
            {
                if (stackDepth == stackCapacity)
                {
                    AncestorEntry* grown = (AncestorEntry*)SArena_Alloc(scratch, sizeof(AncestorEntry) * stackCapacity * 2, alignof(AncestorEntry));
                    memcpy(grown, ancestorStack, sizeof(AncestorEntry) * stackCapacity);
                    ancestorStack = grown;
                    stackCapacity *= 2;
                }
                ancestorStack[stackDepth++] = { node.ID, depth, expanded };
            }
        }

        *outRows = rows;
        return visibleCount;
    }
}
