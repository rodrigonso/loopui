#pragma once
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/internal/id_table.h"

namespace UI::TreeView
{
    // For isolated lookups (e.g. a closed picker's selected label), avoid building a table.
    inline i64 FindNodeIndex(const Node* nodes, i64 count, u64 id)
    {
        if (nodes && id != 0)
            for (i64 i = 0; i < count; ++i)
                if (nodes[i].ID == id) return i;
        return -1;
    }

    // Bulk lookups borrow the node array. Store index + 1 so zero marks an empty slot.
    struct TreeIndex
    {
        const Node* Nodes = nullptr;
        i32* Slots = nullptr;
        u32 Mask = 0;

        u32 Probe(u64 id) const
        {
            u32 slot = UI::Internal::IdTableHome(id, Mask);
            while (Slots[slot] && Nodes[Slots[slot] - 1].ID != id) slot = (slot + 1) & Mask;
            return slot;
        }

        i32 Find(u64 id) const { return id && Slots ? Slots[Probe(id)] - 1 : -1; }
    };

    inline TreeIndex BuildTreeIndex(SArena* arena, const Node* nodes, i64 count)
    {
        if (!nodes || count <= 0) return {};
        S_FAIL_IF(count > (1 << 30), LOOPUI_S("UI::TreeView: node count exceeds maximum supported size"));
        u32 capacity = 16;
        while ((u64)capacity < (u64)count * 2) capacity <<= 1;
        TreeIndex index = { nodes, SArena_PushArray<i32>(arena, capacity), capacity - 1 };
        for (i32 i = 0; i < count; ++i)
        {
            if (!nodes[i].ID) continue;
            i32& slot = index.Slots[index.Probe(nodes[i].ID)];
            if (!slot) slot = i + 1;
        }
        return index;
    }
}
