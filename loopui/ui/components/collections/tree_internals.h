#pragma once

#include "loopui/ui/components/collections/tree_view.h"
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

    struct ExpandMap
    {
        u64* IDs = nullptr;
        u8* States = nullptr;
        u32 Capacity = 0;
        u32 Count = 0;
        // Changes whenever a node opens or closes.
        u32 Revision = 0;
        SArena OwnedArena = {};
    };

    inline void ExpandMapInit(ExpandMap* map, SArena* parentArena, u32 capacity = 256)
    {
        (void)parentArena;
        map->OwnedArena = SArena_MakeSmall();
        map->Capacity = capacity;
        map->Count = 0;
        map->IDs = (u64*)SArena_Alloc(&map->OwnedArena, sizeof(u64) * capacity, alignof(u64));
        map->States = (u8*)SArena_Alloc(&map->OwnedArena, sizeof(u8) * capacity, alignof(u8));
        memset(map->States, ExpandStateEmpty, sizeof(u8) * capacity);
    }

    inline u32 ExpandMapProbe(const ExpandMap* map, u64 id)
    {
        u64 h = id ^ (id >> 32);
        h *= 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
        u32 mask = map->Capacity - 1;
        u32 idx = (u32)h & mask;
        for (u32 probe = 0; probe < map->Capacity; ++probe)
        {
            u32 slot = (idx + probe) & mask;
            if (!(map->States[slot] & ExpandStateOccupied) || map->IDs[slot] == id)
            {
                return slot;
            }
        }
        return UINT32_MAX;
    }

    inline void ExpandMapGrow(ExpandMap* map)
    {
        u32 oldCapacity = map->Capacity;
        u64* oldIDs = map->IDs;
        u8* oldStates = map->States;
        u32 newCapacity = oldCapacity * 2;

        ExpandMap grown = {};
        grown.OwnedArena = SArena_MakeSmall();
        grown.Capacity = newCapacity;
        grown.IDs = (u64*)SArena_Alloc(&grown.OwnedArena, sizeof(u64) * newCapacity, alignof(u64));
        grown.States = (u8*)SArena_Alloc(&grown.OwnedArena, sizeof(u8) * newCapacity, alignof(u8));
        memset(grown.States, ExpandStateEmpty, sizeof(u8) * newCapacity);

        for (u32 i = 0; i < oldCapacity; ++i)
        {
            if (oldStates[i] & ExpandStateOccupied)
            {
                u32 slot = ExpandMapProbe(&grown, oldIDs[i]);
                if (slot != UINT32_MAX)
                {
                    grown.IDs[slot] = oldIDs[i];
                    grown.States[slot] = oldStates[i];
                    grown.Count++;
                }
            }
        }

        SArena_Release(&map->OwnedArena);
        grown.Revision = map->Revision;
        *map = grown;
    }

    inline bool ExpandMapGet(const ExpandMap* map, u64 id)
    {
        if (!map->States || map->Capacity == 0) return false;
        u32 slot = ExpandMapProbe(map, id);
        if (slot == UINT32_MAX) return false;
        return (map->States[slot] & (ExpandStateOccupied | ExpandStateExpanded))
            == (ExpandStateOccupied | ExpandStateExpanded);
    }

    inline void ExpandMapSet(ExpandMap* map, u64 id, bool expanded)
    {
        if (map->Count >= map->Capacity * 3 / 4)
        {
            ExpandMapGrow(map);
        }

        u32 slot = ExpandMapProbe(map, id);
        if (slot == UINT32_MAX) return;
        if (!(map->States[slot] & ExpandStateOccupied))
        {
            map->IDs[slot] = id;
            map->States[slot] = ExpandStateOccupied;
            map->Count++;
        }
        const bool was = (map->States[slot] & ExpandStateExpanded) != 0;
        if (expanded) map->States[slot] |= ExpandStateExpanded;
        else map->States[slot] &= (u8)~ExpandStateExpanded;
        if (was != expanded) map->Revision++;
    }

    inline void ExpandMapSetAll(ExpandMap* map, bool expanded)
    {
        for (u32 i = 0; i < map->Capacity; ++i)
        {
            if (map->States[i] & ExpandStateOccupied)
            {
                const bool was = (map->States[i] & ExpandStateExpanded) != 0;
                if (expanded) map->States[i] |= ExpandStateExpanded;
                else map->States[i] &= (u8)~ExpandStateExpanded;
                if (was != expanded) map->Revision++;
            }
        }
    }

    inline void ExpandMapClear(ExpandMap* map)
    {
        memset(map->States, ExpandStateEmpty, sizeof(u8) * map->Capacity);
        map->Count = 0;
        map->Revision++;
    }

    inline void ExpandMapRelease(ExpandMap* map)
    {
        if (!map || !map->OwnedArena.Base) return;
        SArena_Release(&map->OwnedArena);
        map->IDs = nullptr;
        map->States = nullptr;
        map->Capacity = 0;
        map->Count = 0;
    }

    inline void ExpandMapSetSubtrees(ExpandMap* expandState, const TreeView::Node* nodes, i64 nodeCount, const u64* rootIDs, i64 rootCount,
        bool expanded)
    {
        if (!expandState || !nodes || nodeCount <= 0 || !rootIDs || rootCount <= 0) return;

        ExpandMap roots = {};
        ExpandMap descendants = {};
        ExpandMapInit(&roots, nullptr);
        ExpandMapInit(&descendants, nullptr);

        for (i64 i = 0; i < rootCount; ++i)
        {
            if (rootIDs[i] != 0) ExpandMapSet(&roots, rootIDs[i], true);
        }

        for (i64 i = 0; i < nodeCount; ++i)
        {
            const TreeView::Node& node = nodes[i];
            const bool selectedRoot = ExpandMapGet(&roots, node.ID);
            const bool selectedDescendant = node.ParentID != 0 && ExpandMapGet(&descendants, node.ParentID);
            if (!selectedRoot && !selectedDescendant) continue;

            ExpandMapSet(&descendants, node.ID, true);
            if (node.HasChildren) ExpandMapSet(expandState, node.ID, expanded);
        }

        ExpandMapRelease(&descendants);
        ExpandMapRelease(&roots);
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
