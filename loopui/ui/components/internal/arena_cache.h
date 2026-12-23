#pragma once

#include "loopui/core/types/arena.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/core/utils.h"

namespace UI::Internal
{
    struct ArenaCacheConfig
    {
        const char* Name = "arena cache";
        size_t ReserveBytes = 64ull * 1024ull * 1024ull;
        size_t BudgetBytes = 4u * 1024u * 1024u;
        size_t GarbageFloor = 512u * 1024u;
        u32 MaxAge = 120;
        u32 PressureMaxAge = 1;
        u32 InitialCapacity = 64;
    };

    template <typename TEntry> struct ArenaCache
    {
        SSparseSet<TEntry*> Table = {};
        SArena* OwnedArena = nullptr;
        size_t LastLiveBytes = 0;
        u32 Clock = 0;
        u32 OldestClock = 0;
        u32 ClearEpoch = 1;
        u32 LiveCount = 0;
        u32 TouchedThisClock = 0;
        u8 HasGarbage : 1 = false;
    };

    template <typename TEntry> SArena* ArenaCache_Ensure(ArenaCache<TEntry>* cache, const ArenaCacheConfig& config)
    {
        if (cache->OwnedArena) return cache->OwnedArena;
        cache->OwnedArena = SArena_Create({ .Name = config.Name, .Reserve = config.ReserveBytes });
        cache->Table = SSparseSet_MakeInArena<TEntry*>(cache->OwnedArena, config.InitialCapacity);
        cache->LastLiveBytes = 0;
        cache->LiveCount = 0;
        cache->TouchedThisClock = 0;
        cache->OldestClock = cache->Clock;
        cache->HasGarbage = false;
        return cache->OwnedArena;
    }

    template <typename TEntry> bool ArenaCache_Touch(ArenaCache<TEntry>* cache, TEntry* entry)
    {
        if (!cache || !entry || !entry->InCache || entry->LastUsed == cache->Clock) return false;
        entry->LastUsed = cache->Clock;
        cache->TouchedThisClock++;
        return true;
    }

    template <typename TEntry, typename TMatch> TEntry* ArenaCache_Find(ArenaCache<TEntry>* cache, u64 hash, TMatch&& match)
    {
        TEntry** head = SSparseSet_Find(&cache->Table, hash);
        for (TEntry* entry = head ? *head : nullptr; entry; entry = entry->NextHashMatch)
        {
            if (match(*entry)) return entry;
        }
        return nullptr;
    }

    template <typename TEntry> bool ArenaCache_Insert(ArenaCache<TEntry>* cache, u64 hash, TEntry* entry)
    {
        TEntry** head = SSparseSet_GetOrCreate(&cache->Table, hash);
        if (!head) return false;
        if (cache->LiveCount == 0) cache->OldestClock = cache->Clock;
        entry->InCache = true;
        entry->LastUsed = cache->Clock;
        entry->NextHashMatch = *head;
        *head = entry;
        cache->LiveCount++;
        cache->TouchedThisClock++;
        return true;
    }

    template <typename TEntry, typename TOnEvict> void ArenaCache_ClearEntries(ArenaCache<TEntry>* cache, TOnEvict&& onEvict)
    {
        for (u32 i = 0; i < cache->Table.HighWater; i++)
        {
            if (!cache->Table.Alive[i]) continue;
            for (TEntry* entry = cache->Table.Values[i]; entry;)
            {
                TEntry* next = entry->NextHashMatch;
                entry->NextHashMatch = nullptr;
                entry->InCache = false;
                onEvict(entry);
                entry = next;
            }
        }
        cache->Table = {};
        cache->ClearEpoch++;
        cache->OldestClock = cache->Clock;
        cache->LastLiveBytes = 0;
        cache->LiveCount = 0;
        cache->TouchedThisClock = 0;
        cache->HasGarbage = false;
    }

    template <typename TEntry, typename TOnEvict> void ArenaCache_Clear(ArenaCache<TEntry>* cache, TOnEvict&& onEvict)
    {
        if (!cache->OwnedArena) return;
        ArenaCache_ClearEntries(cache, onEvict);
        SArena_Release(cache->OwnedArena);
        cache->OwnedArena = nullptr;
    }

    template <typename TEntry, typename TOnEvict, typename TEntryBytes, typename TOnClear>
    void ArenaCache_Trim(ArenaCache<TEntry>* cache, const SArena* arena, size_t storageOverhead, const ArenaCacheConfig& config,
        TOnEvict&& onEvict, TEntryBytes&& entryBytes, TOnClear&& onClear)
    {
        const auto advanceClock = [cache]
        {
            cache->TouchedThisClock = 0;
            cache->Clock++;
        };

        if (cache->TouchedThisClock == cache->LiveCount && !cache->HasGarbage)
        {
            cache->OldestClock = cache->Clock;
            return advanceClock();
        }

        const size_t used = arena ? arena->Used : 0;
        const bool overBudget = used > config.BudgetBytes && used > cache->LastLiveBytes + config.GarbageFloor;
        const u32 maxAge = overBudget ? config.PressureMaxAge : config.MaxAge;
        if (!overBudget && !cache->HasGarbage && cache->Clock - cache->OldestClock <= maxAge)
        {
            return advanceClock();
        }

        bool emptiedChain = false;
        size_t liveBytes = 0;
        u32 liveCount = 0;
        u32 oldestClock = cache->Clock;
        for (u32 i = 0; i < cache->Table.HighWater; i++)
        {
            if (!cache->Table.Alive[i]) continue;
            TEntry** link = &cache->Table.Values[i];
            while (TEntry* entry = *link)
            {
                if (cache->Clock - entry->LastUsed <= maxAge)
                {
                    liveBytes += entryBytes(entry);
                    liveCount++;
                    oldestClock = min(oldestClock, entry->LastUsed);
                    link = &entry->NextHashMatch;
                    continue;
                }
                *link = entry->NextHashMatch;
                entry->NextHashMatch = nullptr;
                entry->InCache = false;
                onEvict(entry);
            }
            emptiedChain |= cache->Table.Values[i] == nullptr;
        }
        cache->LiveCount = liveCount;
        cache->OldestClock = liveCount ? oldestClock : cache->Clock;
        if (emptiedChain) SSparseSet_Prune(&cache->Table, [](u64, TEntry* head) { return head == nullptr; });

        if (arena)
        {
            const SSparseSet<TEntry*>& table = cache->Table;
            liveBytes += storageOverhead
                + (size_t)table.DenseCapacity * (sizeof(TEntry*) + sizeof(u64) + sizeof(u8) + sizeof(u32))
                + (size_t)table.SparseCapacity * sizeof(SSparseSetInternal::Slot);
            cache->LastLiveBytes = liveBytes;
            const size_t garbage = used > liveBytes ? used - liveBytes : 0;
            cache->HasGarbage = garbage > config.GarbageFloor;
            if (garbage > config.GarbageFloor && garbage > liveBytes) onClear();
        }
        advanceClock();
    }

    template <typename TEntry, typename TOnEvict>
    void ArenaCache_Trim(ArenaCache<TEntry>* cache, const ArenaCacheConfig& config, TOnEvict&& onEvict)
    {
        if (!cache->OwnedArena) return;
        ArenaCache_Trim(cache, cache->OwnedArena, 0, config, onEvict, [](const TEntry* e) { return e->Bytes; },
            [&] { ArenaCache_Clear(cache, onEvict); });
    }
}
