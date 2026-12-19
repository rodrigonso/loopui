#include "loopui/pch_core.h"
#include "loopui/core/types/spool.h"
#include "loopui/core/crash_internal.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/memory/memory_internal.h"

namespace SPoolInternal
{
    constexpr u32 None = UINT32_MAX;

    struct Slab
    {
        void* Free;     // freed slots, linked through their first bytes
        u32 Live;
        u32 Bumped;     // slots handed out from the slab's start, freed or not
        u32 Committed;  // bytes committed from the slab's start
        u32 Prev;       // the list of slabs with room
        u32 Next;
        u8 Listed;
    };
}

using SPoolInternal::Slab;

struct SPool
{
    SArena* Meta; // holds this struct and, after it, the slab records, which grow in place
    u8* Slabs;
    size_t SlabsReserved;
    size_t SlabBytes;
    size_t Committed;
    Slab* Records;
    u32 RecordCapacity;
    u32 SlabCount;
    u32 MaxSlabs;
    u32 SlotSize;
    u32 SlotsPerSlab;
    u32 Head;
    u32 Tail;
    u32 Live;
    u32 EmptyKept; // the one empty slab that keeps its pages, or None
    const char* Name;
};

namespace
{
    using SPoolInternal::None;

    constexpr size_t c_slabBytes = 64 * 1024;
    constexpr size_t c_defaultReserve = 1ULL << 30;
    constexpr u32 c_initialRecords = 16;

    inline size_t AlignForward(size_t value, size_t alignment) { return (value + alignment - 1) & ~(alignment - 1); }

    size_t PageSize()
    {
        static const size_t s_page = Memory::PageSize();
        return s_page;
    }

    [[noreturn]] S_NOINLINE void FailPool(const SPool* pool, const SChar* what)
    {
        static SChar s_message[300];
        SStr_Format(s_message, S("Pool '%hs': %s"), pool->Name ? pool->Name : "unnamed", what);
        S_FAIL(s_message);
    }

    u8* SlabBase(const SPool* pool, u32 slab) { return pool->Slabs + (size_t)slab * pool->SlabBytes; }

    void Unlist(SPool* pool, u32 index)
    {
        Slab& slab = pool->Records[index];
        if (!slab.Listed) return;
        if (slab.Prev != None) pool->Records[slab.Prev].Next = slab.Next;
        else pool->Head = slab.Next;
        if (slab.Next != None) pool->Records[slab.Next].Prev = slab.Prev;
        else pool->Tail = slab.Prev;
        slab.Prev = slab.Next = None;
        slab.Listed = 0;
    }

    void ListAtHead(SPool* pool, u32 index)
    {
        Slab& slab = pool->Records[index];
        slab.Prev = None;
        slab.Next = pool->Head;
        if (pool->Head != None) pool->Records[pool->Head].Prev = index;
        else pool->Tail = index;
        pool->Head = index;
        slab.Listed = 1;
    }

    void ListAtTail(SPool* pool, u32 index)
    {
        Slab& slab = pool->Records[index];
        slab.Next = None;
        slab.Prev = pool->Tail;
        if (pool->Tail != None) pool->Records[pool->Tail].Next = index;
        else pool->Head = index;
        pool->Tail = index;
        slab.Listed = 1;
    }

    u32 StartSlab(SPool* pool)
    {
        if (pool->SlabCount == pool->MaxSlabs) FailPool(pool, S("it is full. Free what it holds, or reserve more."));
        if (pool->SlabCount == pool->RecordCapacity)
        {
            const u32 capacity = pool->RecordCapacity * 2 < pool->MaxSlabs ? pool->RecordCapacity * 2 : pool->MaxSlabs;
            S_FAIL_IF(!SArena_Extend(pool->Meta, pool->Records, (size_t)pool->RecordCapacity * sizeof(Slab), (size_t)capacity * sizeof(Slab)));
            pool->RecordCapacity = capacity;
        }
        const u32 index = pool->SlabCount++;
        pool->Records[index] = { nullptr, 0, 0, 0, None, None, 0 };
        ListAtHead(pool, index);
        return index;
    }

    // Commits from the slab's start to `bytes`, a page at a time and at least doubling.
    void CommitSlab(SPool* pool, u32 index, size_t bytes)
    {
        Slab& slab = pool->Records[index];
        if (bytes <= slab.Committed) return;
        size_t target = AlignForward(bytes, PageSize());
        if (target < (size_t)slab.Committed * 2) target = (size_t)slab.Committed * 2;
        if (target > pool->SlabBytes) target = pool->SlabBytes;
        const size_t grow = target - slab.Committed;
        if (!Memory::Commit(SlabBase(pool, index) + slab.Committed, grow)) FailPool(pool, S("the system could not commit more memory"));
        SArena_AddCommitted((i64)grow);
        pool->Committed += grow;
        slab.Committed = (u32)target;
    }

    void DecommitSlab(SPool* pool, u32 index)
    {
        Slab& slab = pool->Records[index];
        if (slab.Committed)
        {
            Memory::Decommit(SlabBase(pool, index), slab.Committed);
            SArena_AddCommitted(-(i64)slab.Committed);
            pool->Committed -= slab.Committed;
        }
        slab.Free = nullptr;
        slab.Bumped = 0;
        slab.Committed = 0;
    }

    struct Use
    {
#if defined(_DEBUG)
        SArena* A;
        explicit Use(const SPool* pool) : A(pool->Meta) { SArenaInternal::Enter(A, 1); }
        ~Use() { SArenaInternal::Leave(A); }
#else
        explicit Use(const SPool*) {}
#endif
    };
}

SPool* SPool_Create(const SPoolDesc& desc)
{
    S_FAIL_IF(desc.SlotSize == 0 || desc.SlotSize > UINT32_MAX / 2, S("SPool_Create needs a slot size"));
    S_FAIL_IF(!desc.SlotAlignment || (desc.SlotAlignment & (desc.SlotAlignment - 1)) || desc.SlotAlignment > PageSize(),
        S("SPool_Create takes a power-of-two alignment of at most a page"));

    const size_t alignment = desc.SlotAlignment > alignof(void*) ? desc.SlotAlignment : alignof(void*);
    const size_t slotSize = AlignForward(desc.SlotSize > sizeof(void*) ? desc.SlotSize : sizeof(void*), alignment);
    const size_t slabBytes = slotSize * 16 > c_slabBytes ? AlignForward(slotSize * 16, c_slabBytes) : c_slabBytes;
    const size_t reserve = AlignForward(desc.Reserve ? desc.Reserve : c_defaultReserve, slabBytes);
    const size_t maxSlabs = reserve / slabBytes;
    S_FAIL_IF(maxSlabs > UINT32_MAX, S("SPool_Create: the reservation holds too many slabs"));

    SArena* meta = SArena_Create({ .Name = desc.Name ? desc.Name : "pool", .Reserve = sizeof(SPool) + maxSlabs * sizeof(Slab) + PageSize() });
    SPool* pool = SArena_Push<SPool>(meta);
    pool->Meta = meta;
    pool->Name = desc.Name;
    pool->Slabs = (u8*)Memory::Reserve(reserve);
    S_FAIL_IF(!pool->Slabs, S("Could not reserve address space for a pool"));
    pool->SlabsReserved = reserve;
    pool->SlabBytes = slabBytes;
    pool->MaxSlabs = (u32)maxSlabs;
    pool->SlotSize = (u32)slotSize;
    pool->SlotsPerSlab = (u32)(slabBytes / slotSize);
    pool->RecordCapacity = c_initialRecords < pool->MaxSlabs ? c_initialRecords : pool->MaxSlabs;
    pool->Records = SArena_PushArray<Slab>(meta, pool->RecordCapacity);
    pool->Head = pool->Tail = None;
    pool->EmptyKept = None;
    Crash::NoteRegion(pool->Slabs, pool->SlabsReserved, pool->Name ? pool->Name : "pool");
    return pool;
}

void SPool_Release(SPool* pool)
{
    if (!pool) return;
    Crash::ForgetRegion(pool->Slabs);
    Memory::Release(pool->Slabs, pool->SlabsReserved);
    SArena_AddCommitted(-(i64)pool->Committed);
    SArena_Release(pool->Meta);
}

void* SPool_Alloc(SPool* pool)
{
    Use use(pool);
    const u32 index = pool->Head != None ? pool->Head : StartSlab(pool);
    Slab& slab = pool->Records[index];
    if (index == pool->EmptyKept) pool->EmptyKept = None;

    void* slot;
    if (slab.Free)
    {
        slot = slab.Free;
        memcpy(&slab.Free, slot, sizeof(void*));
    }
    else
    {
        const size_t offset = (size_t)slab.Bumped * pool->SlotSize;
        CommitSlab(pool, index, offset + pool->SlotSize);
        slot = SlabBase(pool, index) + offset;
        slab.Bumped++;
    }
    slab.Live++;
    pool->Live++;
    if (!slab.Free && slab.Bumped == pool->SlotsPerSlab) Unlist(pool, index);
    return memset(slot, 0, pool->SlotSize);
}

void SPool_Free(SPool* pool, void* slot)
{
    if (!slot) return;
    Use use(pool);
    const size_t offset = (size_t)((u8*)slot - pool->Slabs);
    const u32 index = (u32)(offset / pool->SlabBytes);
#if defined(_DEBUG)
    const size_t within = offset % pool->SlabBytes;
    if ((u8*)slot < pool->Slabs || index >= pool->SlabCount || within % pool->SlotSize
        || within >= (size_t)pool->Records[index].Bumped * pool->SlotSize)
    {
        FailPool(pool, S("SPool_Free was given memory that isn't one of its slots"));
    }
    if (pool->SlotSize > sizeof(void*))
    {
        bool filled = true;
        for (u32 i = sizeof(void*); filled && i < pool->SlotSize; i++) filled = ((u8*)slot)[i] == 0xCD;
        if (filled) FailPool(pool, S("a slot was freed twice"));
    }
    memset(slot, 0xCD, pool->SlotSize);
#endif
    Slab& slab = pool->Records[index];
    memcpy(slot, &slab.Free, sizeof(void*));
    slab.Free = slot;
    slab.Live--;
    pool->Live--;
    if (!slab.Listed) ListAtHead(pool, index);
    if (slab.Live) return;

    // An empty slab gives its pages back and goes last in line, except the one kept for reuse.
    if (pool->EmptyKept == None)
    {
        pool->EmptyKept = index;
        return;
    }
    DecommitSlab(pool, index);
    Unlist(pool, index);
    ListAtTail(pool, index);
}

u32 SPool_Live(const SPool* pool) { return pool ? pool->Live : 0; }

size_t SPool_Committed(const SPool* pool) { return pool ? pool->Committed : 0; }
