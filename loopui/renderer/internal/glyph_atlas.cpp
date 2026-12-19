#include "loopui/renderer/internal/glyph_atlas.h"

#include "loopui/core/perf_internal.h"
#include "loopui/core/utils.h"
#include "loopui/platform/logging/logger.h"

#include <math.h>
#include <string.h>

namespace Renderer::GlyphAtlas
{
    namespace
    {
        constexpr u32 c_initialSlotCapacity = 2048;
        constexpr u32 c_maxSlotCapacity = 65536;
        constexpr u32 c_initialMetricsCapacity = 1024;
        constexpr u32 c_maxMetricsCapacity = 65536;
        constexpr u32 c_glyphRecordChunkSize = 256;
        constexpr u32 c_maxGlyphRecordCount = 65535;
        constexpr u32 c_glyphRecordChunkCount = (c_maxGlyphRecordCount + c_glyphRecordChunkSize - 1) / c_glyphRecordChunkSize;
        constexpr u32 c_initialGlyphRecordMapCapacity = 1024;
        constexpr u32 c_maxGlyphRecordMapCapacity = 131072;

        constexpr u32 c_maxPages = c_maxPagesPerFormat * 2;
        constexpr u32 c_maxPlots = c_maxPages * c_plotsPerPage;

        constexpr u16 c_rectGutter = 1;

        enum class EntryKind : u8
        {
            Monochrome,
            ColorCluster,
            Symbol,
        };

        u32 TexelSize(TexelFormat format) { return format == TexelFormat::BGRA8 ? 4u : 1u; }

        struct SlotKey
        {
            u64 FontId;
            u64 ContentId;
            u16 PhysicalSize64;
            u8 PhaseX;
            u8 PhaseY;
            EntryKind Kind;

            bool operator==(const SlotKey&) const = default;
        };

        u64 HashKey(const SlotKey& key)
        {
            const u64 packed = (u64)key.PhysicalSize64 | ((u64)key.PhaseX << 16) | ((u64)key.PhaseY << 24) | ((u64)key.Kind << 32);
            u64 hash = Hash64Value(key.FontId ^ packed);
            return Hash64Value(key.ContentId, hash);
        }

        enum class SlotState : u8
        {
            Empty = 0,
            Resident,
            Missing,
            Tombstone,
        };

        struct CachedRaster
        {
            Entry Placed;
            u32 PlotGeneration;
            u16 PlotIndex;
            SlotState State;
        };

        struct Slot
        {
            SlotKey Key;
            CachedRaster Value;
        };

        struct GlyphRecord
        {
            u64 FontId;
            u16 GlyphIndex;
            u16 PhysicalSize64;
            CachedRaster Phases[c_subpixelPhaseCountX * c_subpixelPhaseCountY];
        };

        struct MetricsSlot
        {
            SlotKey Key;
            Metrics Value;
            u8 Occupied : 1;
        };

        struct Page
        {
            void* Handle;
            TexelFormat Format;
        };

        struct Plot
        {
            u16 PageIndex;
            u16 OriginX, OriginY;
            u16 Size;
            u16 CursorX, CursorY, RowHeight;
            u32 Generation;
            u32 LastUsedFrame;

            bool InUse() const { return CursorX != 0; }

            void Reset()
            {
                ++Generation;
                CursorX = CursorY = RowHeight = 0;
            }
        };

        enum class Phase : u8
        {
            Idle,
            Reclaim,
            Recording,
        };

        struct AtlasState
        {
            SArena* PermanentArena;
            SArena* FrameArena;

            SArena* OutOfFrameArena;

            SArena* SlotArenas[2];
            u8 SlotArenaIndex;
            Slot* Slots;
            u32 SlotCapacity;
            u32 LiveCount;
            u32 TombstoneCount;
            GlyphRecord* GlyphRecordChunks[c_glyphRecordChunkCount];
            SArena* GlyphRecordMapArenas[2];
            u8 GlyphRecordMapArenaIndex;
            u16* GlyphRecordMap;
            u32 GlyphRecordMapCapacity;
            u32 GlyphRecordCount;

            SArena* MetricsArenas[2];
            u8 MetricsArenaIndex;
            MetricsSlot* MetricsSlots;
            u32 MetricsCapacity;
            u32 MetricsCount;

            Page Pages[c_maxPages];
            u32 PageCount;
            u32 PageCountByFormat[2];

            Plot Plots[c_maxPlots];
            u32 PlotCount;

            TexelFormat MonochromeFormat;
            u32 FrameIndex;
            f32 DpiScale;
            u32 MetricsGeneration;
            u32 GlyphRecordGeneration;
            Phase CurrentPhase;

            bool NeedsEviction[2];
            u8 OversizeWarned : 1;
        };

        AtlasState* g_atlas = nullptr;

        void ReleasePages()
        {
            for (u32 i = 0; i < g_atlas->PageCount; ++i) Backend::DestroyPage(&g_atlas->Pages[i].Handle);
            g_atlas->PageCount = 0;
            g_atlas->PlotCount = 0;
            for (u32& count : g_atlas->PageCountByFormat) count = 0;
            for (bool& pending : g_atlas->NeedsEviction) pending = false;
        }

        u64 HashGlyphRecord(u64 fontId, u16 glyphIndex, u16 physicalSize64)
        {
            return Hash64Value(fontId ^ ((u64)physicalSize64 << 32) ^ glyphIndex);
        }

        GlyphRecord* GetGlyphRecord(GlyphRecordId recordId)
        {
            if (recordId == InvalidGlyphRecord || recordId > g_atlas->GlyphRecordCount) return nullptr;
            const u32 index = recordId - 1;
            GlyphRecord* chunk = g_atlas->GlyphRecordChunks[index / c_glyphRecordChunkSize];
            return chunk ? &chunk[index % c_glyphRecordChunkSize] : nullptr;
        }

        GlyphRecord* AllocateGlyphRecord()
        {
            if (g_atlas->GlyphRecordCount >= c_maxGlyphRecordCount) return nullptr;

            const u32 index = g_atlas->GlyphRecordCount;
            const u32 chunkIndex = index / c_glyphRecordChunkSize;
            if (!g_atlas->GlyphRecordChunks[chunkIndex])
            {
                g_atlas->GlyphRecordChunks[chunkIndex] =
                    SArena_PushArray<GlyphRecord>(g_atlas->PermanentArena, c_glyphRecordChunkSize);
            }
            g_atlas->GlyphRecordCount++;
            return &g_atlas->GlyphRecordChunks[chunkIndex][index % c_glyphRecordChunkSize];
        }

        u32 GlyphPhaseIndex(Placement placement) { return (u32)placement.PhaseY * c_subpixelPhaseCountX + placement.PhaseX; }

        u32 FormatIndex(TexelFormat format) { return format == TexelFormat::BGRA8 ? 1u : 0u; }

        template <typename T>
        T* AllocateTable(SArena** arenas, u8 arenaIndex, u32 capacity, u32 maximumCapacity)
        {
            SArena*& arena = arenas[arenaIndex];
            if (!arena)
            {
                arena = SArena_Create({ .Name = "glyph atlas",
                    .Reserve = (size_t)maximumCapacity * sizeof(T),
                    .Trim = SArenaTrim::Decommit });
            }
            else
            {
                SArena_Reset(arena);
            }

            return SArena_PushArray<T>(arena, capacity);
        }

        bool IsStale(const CachedRaster& value)
        {
            return value.State == SlotState::Resident && value.Placed.Width
                   && value.PlotGeneration != g_atlas->Plots[value.PlotIndex].Generation;
        }

        void RetireSlot(Slot* slot)
        {
            slot->Value.State = SlotState::Tombstone;
            g_atlas->LiveCount--;
            g_atlas->TombstoneCount++;
        }

        Slot* FindOrClaimSlot(const SlotKey& key)
        {
            const u32 mask = g_atlas->SlotCapacity - 1;
            u32 index = (u32)HashKey(key) & mask;
            Slot* available = nullptr;
            for (u32 probe = 0; probe < g_atlas->SlotCapacity; probe++)
            {
                Slot* slot = &g_atlas->Slots[index];
                if (slot->Value.State == SlotState::Empty)
                {
                    if (!available) available = slot;
                    break;
                }
                if (slot->Value.State == SlotState::Tombstone)
                {
                    if (!available) available = slot;
                }
                else if (slot->Key == key) return slot;
                index = (index + 1) & mask;
            }
            if (!available) return nullptr;
            if (available->Value.State == SlotState::Tombstone) --g_atlas->TombstoneCount;
            *available = { key, {} };
            ++g_atlas->LiveCount;
            return available;
        }

        void RehashSlots(u32 newCapacity)
        {
            S_FAIL_IF(g_atlas->CurrentPhase != Phase::Reclaim);

            Slot* oldSlots = g_atlas->Slots;
            u32 oldCapacity = g_atlas->SlotCapacity;

            const u8 oldArenaIndex = g_atlas->SlotArenaIndex;
            const u8 newArenaIndex = oldArenaIndex ^ 1;
            Slot* newSlots = AllocateTable<Slot>(g_atlas->SlotArenas, newArenaIndex, newCapacity, c_maxSlotCapacity);

            u32 mask = newCapacity - 1;
            u32 liveCount = 0;
            for (u32 i = 0; i < oldCapacity; i++)
            {
                Slot& old = oldSlots[i];
                if (old.Value.State != SlotState::Resident && old.Value.State != SlotState::Missing) continue;

                u32 index = (u32)HashKey(old.Key) & mask;
                while (newSlots[index].Value.State != SlotState::Empty) index = (index + 1) & mask;
                newSlots[index] = old;
                liveCount++;
            }

            g_atlas->Slots = newSlots;
            g_atlas->SlotCapacity = newCapacity;
            g_atlas->LiveCount = liveCount;
            g_atlas->TombstoneCount = 0;
            g_atlas->SlotArenaIndex = newArenaIndex;
            SArena_Reset(g_atlas->SlotArenas[oldArenaIndex]);
        }

        MetricsSlot* LookupMetrics(const SlotKey& key)
        {
            u32 mask = g_atlas->MetricsCapacity - 1;
            u32 index = (u32)HashKey(key) & mask;

            for (u32 probe = 0; probe < g_atlas->MetricsCapacity; probe++)
            {
                MetricsSlot* slot = &g_atlas->MetricsSlots[index];
                if (!slot->Occupied) return nullptr;
                if (slot->Key == key) return slot;
                index = (index + 1) & mask;
            }
            return nullptr;
        }

        bool MetricsUnderPressure()
        {
            return g_atlas->MetricsCount * 4 >= g_atlas->MetricsCapacity * 3;
        }

        void RehashMetrics(u32 newCapacity)
        {
            S_FAIL_IF(g_atlas->CurrentPhase != Phase::Reclaim);

            MetricsSlot* oldSlots = g_atlas->MetricsSlots;
            u32 oldCapacity = g_atlas->MetricsCapacity;

            const u8 oldArenaIndex = g_atlas->MetricsArenaIndex;
            const u8 newArenaIndex = oldArenaIndex ^ 1;
            MetricsSlot* newSlots =
                AllocateTable<MetricsSlot>(g_atlas->MetricsArenas, newArenaIndex, newCapacity, c_maxMetricsCapacity);

            u32 mask = newCapacity - 1;
            for (u32 i = 0; i < oldCapacity; i++)
            {
                const MetricsSlot& old = oldSlots[i];
                if (!old.Occupied) continue;

                u32 index = (u32)HashKey(old.Key) & mask;
                while (newSlots[index].Occupied) index = (index + 1) & mask;
                newSlots[index] = old;
            }

            g_atlas->MetricsSlots = newSlots;
            g_atlas->MetricsCapacity = newCapacity;
            g_atlas->MetricsArenaIndex = newArenaIndex;
            SArena_Reset(g_atlas->MetricsArenas[oldArenaIndex]);
        }

        void RehashGlyphRecordMap(u32 newCapacity)
        {
            u16* oldMap = g_atlas->GlyphRecordMap;
            const u32 oldCapacity = g_atlas->GlyphRecordMapCapacity;
            const u8 oldArenaIndex = g_atlas->GlyphRecordMapArenaIndex;
            const u8 newArenaIndex = oldCapacity == 0 ? oldArenaIndex : (oldArenaIndex ^ 1);
            u16* newMap = AllocateTable<u16>(
                g_atlas->GlyphRecordMapArenas, newArenaIndex, newCapacity, c_maxGlyphRecordMapCapacity);

            const u32 mask = newCapacity - 1;
            for (u32 i = 0; i < oldCapacity; i++)
            {
                const u16 recordId = oldMap[i];
                if (recordId == InvalidGlyphRecord) continue;

                const GlyphRecord* record = GetGlyphRecord(recordId);
                if (!record) continue;
                u32 index =
                    (u32)HashGlyphRecord(record->FontId, record->GlyphIndex, record->PhysicalSize64) & mask;
                while (newMap[index] != InvalidGlyphRecord) index = (index + 1) & mask;
                newMap[index] = recordId;
            }

            g_atlas->GlyphRecordMap = newMap;
            g_atlas->GlyphRecordMapCapacity = newCapacity;
            g_atlas->GlyphRecordMapArenaIndex = newArenaIndex;
            if (oldCapacity > 0) SArena_Reset(g_atlas->GlyphRecordMapArenas[oldArenaIndex]);
        }

        void EnsureGlyphRecordMap()
        {
            if (g_atlas->GlyphRecordMapCapacity > 0) return;
            RehashGlyphRecordMap(c_initialGlyphRecordMapCapacity);
        }

        void StoreMetrics(const SlotKey& key, const Metrics& metrics)
        {
            if (MetricsUnderPressure()) return;

            u32 mask = g_atlas->MetricsCapacity - 1;
            u32 index = (u32)HashKey(key) & mask;

            for (u32 probe = 0; probe < g_atlas->MetricsCapacity; probe++)
            {
                MetricsSlot* slot = &g_atlas->MetricsSlots[index];
                if (!slot->Occupied)
                {
                    slot->Key = key;
                    slot->Value = metrics;
                    slot->Occupied = true;
                    g_atlas->MetricsCount++;
                    return;
                }
                if (slot->Key == key) return;
                index = (index + 1) & mask;
            }
        }

        bool CreatePage(TexelFormat format, bool oversize)
        {
            u32 formatIndex = FormatIndex(format);
            if (g_atlas->PageCountByFormat[formatIndex] >= c_maxPagesPerFormat) return false;
            if (g_atlas->PageCount >= c_maxPages) return false;

            void* handle = Backend::CreatePage(format, c_pageDimension);
            if (!handle)
            {
                Log::Error("GlyphAtlas: page allocation failed (format %u)", (u32)formatIndex);
                return false;
            }

            u16 columns = oversize ? 1 : (u16)c_plotsPerRow;
            u16 plotSize = oversize ? c_pageDimension : c_plotDimension;

            u32 pageIndex = g_atlas->PageCount++;
            g_atlas->PageCountByFormat[formatIndex]++;

            Page* page = &g_atlas->Pages[pageIndex];
            page->Handle = handle;
            page->Format = format;

            for (u16 row = 0; row < columns; row++)
            {
                for (u16 column = 0; column < columns; column++)
                {
                    Plot* plot = &g_atlas->Plots[g_atlas->PlotCount++];
                    *plot = {};
                    plot->PageIndex = (u16)pageIndex;
                    plot->OriginX = (u16)(column * plotSize);
                    plot->OriginY = (u16)(row * plotSize);
                    plot->Size = plotSize;
                    plot->Generation = 1;
                }
            }
            return true;
        }

        Plot* FindPlot(TexelFormat format, u16 width, u16 height)
        {
            Plot* freePlot = nullptr;
            for (u32 i = 0; i < g_atlas->PlotCount; ++i)
            {
                Plot& plot = g_atlas->Plots[i];
                if (g_atlas->Pages[plot.PageIndex].Format != format || width > plot.Size || height > plot.Size) continue;
                if (!plot.InUse())
                {
                    if (!freePlot) freePlot = &plot;
                    continue;
                }
                const bool wrap = plot.CursorX + width > plot.Size;
                if (plot.CursorY + (wrap ? plot.RowHeight : 0) + height <= plot.Size) return &plot;
            }
            if (freePlot) return freePlot;
            const u32 first = g_atlas->PlotCount;
            if (!CreatePage(format, width > c_plotDimension || height > c_plotDimension))
            {
                g_atlas->NeedsEviction[FormatIndex(format)] = true;
                return nullptr;
            }
            return &g_atlas->Plots[first];
        }

        void EvictOldestPlots()
        {
            S_FAIL_IF(g_atlas->CurrentPhase != Phase::Reclaim);

            for (u32 evicted = 0; evicted < c_maxEvictionsPerFrame; evicted++)
            {
                Plot* oldest = nullptr;
                u32 oldestAge = 0;
                for (u32 i = 0; i < g_atlas->PlotCount; i++)
                {
                    Plot& plot = g_atlas->Plots[i];
                    if (!plot.InUse() || !g_atlas->NeedsEviction[FormatIndex(g_atlas->Pages[plot.PageIndex].Format)]) continue;
                    const u32 age = g_atlas->FrameIndex - plot.LastUsedFrame;
                    if (age < c_plotEvictionGraceFrames || age <= oldestAge) continue;
                    oldestAge = age;
                    oldest = &plot;
                }
                if (!oldest) break;
                oldest->Reset();
            }
            for (bool& pending : g_atlas->NeedsEviction) pending = false;
        }

        void SweepStaleSlots()
        {
            S_FAIL_IF(g_atlas->CurrentPhase != Phase::Reclaim);

            for (u32 i = 0; i < g_atlas->SlotCapacity; i++)
            {
                Slot* slot = &g_atlas->Slots[i];
                if (IsStale(slot->Value)) RetireSlot(slot);
            }
        }

        bool PlaceRaster(CachedRaster& value, const Raster& raster, TexelFormat format)
        {
            if (!raster.Width || !raster.Height) return true;
            if (raster.Width + c_rectGutter > c_pageDimension || raster.Height + c_rectGutter > c_pageDimension)
            {
                if (!g_atlas->OversizeWarned)
                {
                    Log::Warn("GlyphAtlas: glyph %ux%u exceeds a %u page and cannot be cached", (u32)raster.Width, (u32)raster.Height,
                        (u32)c_pageDimension);
                    g_atlas->OversizeWarned = true;
                }
                return false;
            }

            const u16 width = (u16)(raster.Width + c_rectGutter);
            const u16 height = (u16)(raster.Height + c_rectGutter);
            Plot* plot = FindPlot(format, width, height);
            if (!plot) return false;
            const bool wrap = plot->CursorX + width > plot->Size;
            const u16 x = wrap ? 0 : plot->CursorX;
            const u16 y = (u16)(plot->CursorY + (wrap ? plot->RowHeight : 0));
            const Page& page = g_atlas->Pages[plot->PageIndex];
            const u16 pageX = (u16)(plot->OriginX + x);
            const u16 pageY = (u16)(plot->OriginY + y);
            if (!Backend::UploadPage(page.Handle, pageX, pageY, raster.Width, raster.Height, raster.Pixels, raster.Width * TexelSize(format)))
            {
                Log::Error("GlyphAtlas: page upload failed; glyph dropped this frame");
                return false;
            }

            plot->CursorX = (u16)(x + width);
            plot->CursorY = y;
            plot->RowHeight = wrap ? height : max(plot->RowHeight, height);
            plot->LastUsedFrame = g_atlas->FrameIndex;
            value.PlotIndex = (u16)(plot - g_atlas->Plots);
            value.PlotGeneration = plot->Generation;
            value.Placed = { page.Handle, pageX, pageY, raster.Width, raster.Height, raster.OffsetX, raster.OffsetY, raster.IsColor };
            return true;
        }

        SArena* RasterScratchArena()
        {
            if (g_atlas->FrameArena) return g_atlas->FrameArena;
            if (!g_atlas->OutOfFrameArena)
            {
                g_atlas->OutOfFrameArena = SArena_Create({ .Name = "glyph atlas", .Reserve = 64ull << 20 });
            }
            return g_atlas->OutOfFrameArena;
        }

        const Entry* AcquireRaster(CachedRaster& value, TexelFormat format, auto rasterize)
        {
            if (value.State == SlotState::Missing) return nullptr;
            if (value.State == SlotState::Resident && !IsStale(value))
            {
                if (!value.Placed.Width) return nullptr;
                g_atlas->Plots[value.PlotIndex].LastUsedFrame = g_atlas->FrameIndex;
                return &value.Placed;
            }

            value = {};
            const SArenaTemp temp = SArena_BeginTemp(RasterScratchArena());
            Raster raster = {};
            Perf::Count(Perf::Counter::GlyphsRasterized);
            // Missing glyphs stay cached. Allocation and upload failures can be retried.
            if (!rasterize(temp.Arena, &raster)) value.State = SlotState::Missing;
            else if (PlaceRaster(value, raster, format)) value.State = SlotState::Resident;
            SArena_EndTemp(temp);
            return value.Placed.Width ? &value.Placed : nullptr;
        }

        const Entry* AcquireSlot(const SlotKey& key, TexelFormat format, auto rasterize)
        {
            Slot* slot = FindOrClaimSlot(key);
            if (!slot)
            {
                g_atlas->NeedsEviction[FormatIndex(format)] = true;
                return nullptr;
            }
            const Entry* entry = AcquireRaster(slot->Value, format, rasterize);
            if (slot->Value.State == SlotState::Empty) RetireSlot(slot);
            return entry;
        }

        SlotKey SymbolKey(const SChar* name, u16 physicalSize64)
        {
            return { 0, Hash64Chars(name, (u32)SStr_Length(name)), physicalSize64, 0, 0, EntryKind::Symbol };
        }

        u8 QuantizePhase(f32 physicalPosition, u32 phaseCount, i32* outAnchor)
        {
            f32 base = floorf(physicalPosition);
            f32 fraction = physicalPosition - base;
            i32 phase = (i32)floorf(fraction * (f32)phaseCount + 0.5f);
            if (phase >= (i32)phaseCount)
            {
                base += 1.0f;
                phase = 0;
            }
            *outAnchor = (i32)base;
            return (u8)phase;
        }
    }

    void Initialize(SArena* permanentArena)
    {
        S_FAIL_IF(!permanentArena);
        if (g_atlas) return;

        g_atlas = SArena_Push<AtlasState>(permanentArena);
        g_atlas->PermanentArena = permanentArena;

        g_atlas->SlotCapacity = c_initialSlotCapacity;
        g_atlas->Slots =
            AllocateTable<Slot>(g_atlas->SlotArenas, g_atlas->SlotArenaIndex, g_atlas->SlotCapacity, c_maxSlotCapacity);

        g_atlas->MetricsCapacity = c_initialMetricsCapacity;
        g_atlas->MetricsSlots = AllocateTable<MetricsSlot>(
            g_atlas->MetricsArenas, g_atlas->MetricsArenaIndex, g_atlas->MetricsCapacity, c_maxMetricsCapacity);

        g_atlas->MonochromeFormat = Backend::MonochromePageFormat();
        g_atlas->FrameIndex = 1;
        g_atlas->DpiScale = 1.0f;
        g_atlas->MetricsGeneration = 1;
        g_atlas->GlyphRecordGeneration = 1;
        g_atlas->CurrentPhase = Phase::Idle;
    }

    void Shutdown()
    {
        if (!g_atlas) return;
        ReleasePages();
        SArena_Release(g_atlas->OutOfFrameArena);
        for (u32 i = 0; i < 2; i++)
        {
            SArena_Release(g_atlas->SlotArenas[i]);
            SArena_Release(g_atlas->MetricsArenas[i]);
            SArena_Release(g_atlas->GlyphRecordMapArenas[i]);
        }
        g_atlas = nullptr;
    }

    void OnDeviceLost()
    {
        if (!g_atlas) return;

        ReleasePages();

        memset(g_atlas->Slots, 0, g_atlas->SlotCapacity * sizeof(Slot));
        g_atlas->LiveCount = 0;
        g_atlas->TombstoneCount = 0;
        for (u32 i = 0; i < g_atlas->GlyphRecordCount; i++)
        {
            GlyphRecord* record = GetGlyphRecord(i + 1);
            if (record) memset(record->Phases, 0, sizeof(record->Phases));
        }
    }

    void OnRasterizationParamsChanged()
    {
        if (!g_atlas) return;

        for (u32 i = 0; i < g_atlas->PlotCount; ++i) g_atlas->Plots[i].Reset();
    }

    void InvalidateMetrics()
    {
        if (g_atlas) g_atlas->MetricsGeneration++;
    }

    void BeginFrame(SArena* frameArena, f32 dpiScale)
    {
        if (!g_atlas) return;
        S_FAIL_IF(!frameArena);

        g_atlas->CurrentPhase = Phase::Reclaim;
        g_atlas->FrameArena = frameArena;
        g_atlas->FrameIndex++;

        if (g_atlas->DpiScale != dpiScale)
        {
            g_atlas->DpiScale = dpiScale;
            g_atlas->MetricsGeneration++;
            g_atlas->GlyphRecordGeneration++;
        }

        if (g_atlas->NeedsEviction[0] || g_atlas->NeedsEviction[1])
        {
            EvictOldestPlots();
            SweepStaleSlots();
        }
        const bool tableUnderPressure = (g_atlas->LiveCount + g_atlas->TombstoneCount) * 4 >= g_atlas->SlotCapacity * 3;
        if (g_atlas->LiveCount * 4 >= g_atlas->SlotCapacity * 3 && g_atlas->SlotCapacity < c_maxSlotCapacity)
        {
            RehashSlots(g_atlas->SlotCapacity * 2);
        }
        else if (g_atlas->TombstoneCount > g_atlas->SlotCapacity / 8 || (tableUnderPressure && g_atlas->TombstoneCount))
        {
            RehashSlots(g_atlas->SlotCapacity);
        }

        if (MetricsUnderPressure() && g_atlas->MetricsCapacity < c_maxMetricsCapacity)
        {
            RehashMetrics(g_atlas->MetricsCapacity * 2);
        }

        g_atlas->CurrentPhase = Phase::Recording;
    }

    void EndFrame()
    {
        if (!g_atlas) return;
        g_atlas->CurrentPhase = Phase::Idle;
        g_atlas->FrameArena = nullptr;
    }

    Placement ResolvePlacement(f32 physicalX, f32 physicalY)
    {
        Placement placement = {};
        ResolvePlacementX(physicalX, &placement);
        ResolvePlacementY(physicalY, &placement);
        return placement;
    }

    void ResolvePlacementX(f32 physicalX, Placement* placement)
    {
        if (!placement) return;
        placement->PhaseX = QuantizePhase(physicalX, c_subpixelPhaseCountX, &placement->BaselineX);
    }

    void ResolvePlacementY(f32 physicalY, Placement* placement)
    {
        if (!placement) return;
        placement->PhaseY = QuantizePhase(physicalY, c_subpixelPhaseCountY, &placement->BaselineY);
    }

    const Entry* AcquireGlyph(u64 fontId, const void* fontHandle, u16 glyphIndex, u16 physicalSize64, Placement placement)
    {
        if (!g_atlas) return nullptr;
        const GlyphRecordId recordId = ResolveGlyphRecord(fontId, glyphIndex, physicalSize64);
        if (recordId != InvalidGlyphRecord)
        {
            return AcquireGlyph(recordId, fontHandle, placement);
        }

        const SlotKey key = { fontId, glyphIndex, physicalSize64, placement.PhaseX, placement.PhaseY, EntryKind::Monochrome };
        return AcquireSlot(key, g_atlas->MonochromeFormat, [&](SArena* arena, Raster* raster)
        {
            return Backend::RasterizeGlyph({ fontId, fontHandle, glyphIndex, physicalSize64, placement.PhaseX, placement.PhaseY }, arena, raster);
        });
    }

    GlyphRecordId ResolveGlyphRecord(u64 fontId, u16 glyphIndex, u16 physicalSize64)
    {
        if (!g_atlas) return InvalidGlyphRecord;
        EnsureGlyphRecordMap();

        for (;;)
        {
            const u32 capacity = g_atlas->GlyphRecordMapCapacity;
            const u32 mask = capacity - 1;
            u32 index = (u32)HashGlyphRecord(fontId, glyphIndex, physicalSize64) & mask;
            for (u32 probe = 0; probe < capacity; probe++)
            {
                u16 recordId = g_atlas->GlyphRecordMap[index];
                if (recordId == InvalidGlyphRecord)
                {
                    const bool underPressure = (g_atlas->GlyphRecordCount + 1) * 4 >= capacity * 3;
                    if (underPressure && capacity < c_maxGlyphRecordMapCapacity)
                    {
                        RehashGlyphRecordMap(capacity * 2);
                        break;
                    }

                    GlyphRecord* record = AllocateGlyphRecord();
                    if (!record) return InvalidGlyphRecord;
                    recordId = (u16)g_atlas->GlyphRecordCount;
                    *record = {};
                    record->FontId = fontId;
                    record->GlyphIndex = glyphIndex;
                    record->PhysicalSize64 = physicalSize64;
                    g_atlas->GlyphRecordMap[index] = recordId;
                    return recordId;
                }

                GlyphRecord* record = GetGlyphRecord(recordId);
                if (record && record->FontId == fontId && record->GlyphIndex == glyphIndex
                    && record->PhysicalSize64 == physicalSize64)
                {
                    return recordId;
                }
                index = (index + 1) & mask;
            }
        }
    }

    const Entry* AcquireGlyph(GlyphRecordId recordId, const void* fontHandle, Placement placement)
    {
        if (!g_atlas) return nullptr;
        GlyphRecord* record = GetGlyphRecord(recordId);
        if (!record || placement.PhaseX >= c_subpixelPhaseCountX || placement.PhaseY >= c_subpixelPhaseCountY)
        {
            return nullptr;
        }

        return AcquireRaster(record->Phases[GlyphPhaseIndex(placement)], g_atlas->MonochromeFormat, [&](SArena* arena, Raster* raster)
        {
            return Backend::RasterizeGlyph({ record->FontId, fontHandle, record->GlyphIndex, record->PhysicalSize64,
                placement.PhaseX, placement.PhaseY }, arena, raster);
        });
    }

    const Entry* AcquireCluster(u64 fontId, const void* fontHandle, const SChar* units, u32 unitCount, u16 physicalSize64,
        Placement placement)
    {
        if (!g_atlas || !units || unitCount == 0) return nullptr;

        const SlotKey key = { fontId, Hash64Value(unitCount, Hash64Chars(units, unitCount)), physicalSize64,
            placement.PhaseX, placement.PhaseY, EntryKind::ColorCluster };
        return AcquireSlot(key, TexelFormat::BGRA8, [&](SArena* arena, Raster* raster)
        {
            return Backend::RasterizeCluster({ fontId, fontHandle, units, unitCount, physicalSize64,
                placement.PhaseX, placement.PhaseY }, arena, raster);
        });
    }

    const Entry* AcquireSymbol(const SChar* name, u16 physicalSize64)
    {
        if (!g_atlas || !name) return nullptr;

        const auto key = SymbolKey(name, physicalSize64);
        return AcquireSlot(key, g_atlas->MonochromeFormat, [&](SArena* arena, Raster* raster)
        {
            if (!Backend::RasterizeSymbol({ name, physicalSize64 }, arena, raster)) return false;
            StoreMetrics(key, { raster->Width, raster->Height });
            return true;
        });
    }

    bool GetSymbolMetrics(const SChar* name, u16 physicalSize64, Metrics* outMetrics)
    {
        if (!g_atlas || !name || !outMetrics) return false;

        const auto key = SymbolKey(name, physicalSize64);
        MetricsSlot* metrics = LookupMetrics(key);
        if (!metrics)
        {
            AcquireSymbol(name, physicalSize64);
            metrics = LookupMetrics(key);
        }

        if (!metrics) return false;
        *outMetrics = metrics->Value;
        return true;
    }

    u32 GetMetricsGeneration() { return g_atlas ? g_atlas->MetricsGeneration : 0; }

    u32 GetGlyphRecordGeneration() { return g_atlas ? g_atlas->GlyphRecordGeneration : 0; }

}
