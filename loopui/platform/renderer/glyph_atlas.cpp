#include "loopui/platform/renderer/glyph_atlas.h"

#include "loopui/core/perf.h"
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

        constexpr u32 c_clusterTextCapacity = 32768;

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
            u8 Kind;
        };

        u64 HashKey(const SlotKey& key)
        {
            const u64 packed = (u64)key.PhysicalSize64 | ((u64)key.PhaseX << 16) | ((u64)key.PhaseY << 24) | ((u64)key.Kind << 32);
            u64 hash = Hash64Value(key.FontId ^ packed);
            return Hash64Value(key.ContentId, hash);
        }

        bool KeysEqual(const SlotKey& a, const SlotKey& b)
        {
            return a.FontId == b.FontId && a.ContentId == b.ContentId && a.PhysicalSize64 == b.PhysicalSize64 && a.PhaseX == b.PhaseX
                   && a.PhaseY == b.PhaseY && a.Kind == b.Kind;
        }

        enum class SlotState : u8
        {
            Empty = 0,
            Resident,
            Missing,
            Tombstone,
        };

        struct Slot
        {
            SlotKey Key;
            Entry Placed;
            u32 LastUsedFrame;
            u32 ClusterTextOffset;
            u16 PlotIndex;
            u16 PlotGeneration;
            u8 ClusterTextLength;
            SlotState State;
        };

        enum class GlyphPhaseState : u8
        {
            Empty,
            Resident,
            Missing,
        };

        struct GlyphPhase
        {
            Entry Placed;
            u32 LastUsedFrame;
            u16 PlotIndex;
            u16 PlotGeneration;
            GlyphPhaseState State;
        };

        struct GlyphRecord
        {
            u64 FontId;
            u16 GlyphIndex;
            u16 PhysicalSize64;
            GlyphPhase Phases[c_subpixelPhaseCountX * c_subpixelPhaseCountY];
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
            u16 Width, Height;
            u16 CursorX, CursorY, RowHeight;
            u16 Generation;
            u32 LastUsedFrame;
            u8 InUse : 1;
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

            SArena OutOfFrameArena;

            SArena SlotArenas[2];
            u8 SlotArenaIndex;
            Slot* Slots;
            u32 SlotCapacity;
            u32 LiveCount;
            u32 TombstoneCount;
            GlyphRecord* GlyphRecordChunks[c_glyphRecordChunkCount];
            SArena GlyphRecordMapArenas[2];
            u8 GlyphRecordMapArenaIndex;
            u16* GlyphRecordMap;
            u32 GlyphRecordMapCapacity;
            u32 GlyphRecordCount;

            SArena MetricsArenas[2];
            u8 MetricsArenaIndex;
            MetricsSlot* MetricsSlots;
            u32 MetricsCapacity;
            u32 MetricsCount;

            SChar* ClusterText;
            u32 ClusterTextUsed;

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

            u8 AllocFailedLastFrame : 1;
            u8 OversizeWarned : 1;
            u8 Initialized : 1;
        };

        AtlasState* g_atlas = nullptr;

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
                GlyphRecord* chunk =
                    (GlyphRecord*)SArena_Alloc(g_atlas->PermanentArena, c_glyphRecordChunkSize * sizeof(GlyphRecord), alignof(GlyphRecord));
                memset(chunk, 0, c_glyphRecordChunkSize * sizeof(GlyphRecord));
                g_atlas->GlyphRecordChunks[chunkIndex] = chunk;
            }
            g_atlas->GlyphRecordCount++;
            return &g_atlas->GlyphRecordChunks[chunkIndex][index % c_glyphRecordChunkSize];
        }

        u32 GlyphPhaseIndex(Placement placement) { return (u32)placement.PhaseY * c_subpixelPhaseCountX + placement.PhaseX; }

        u32 FormatIndex(TexelFormat format) { return format == TexelFormat::BGRA8 ? 1u : 0u; }

        template <typename T>
        T* AllocateTable(SArena* arenas, u8 arenaIndex, u32 capacity, u32 maximumCapacity)
        {
            SArena* arena = &arenas[arenaIndex];
            if (!arena->Base)
            {
                *arena = SArena_MakeWithReserve((size_t)maximumCapacity * sizeof(T));
            }
            else
            {
                SArena_ResetAndDecommit(arena);
            }

            T* table = (T*)SArena_Alloc(arena, (size_t)capacity * sizeof(T), alignof(T));
            memset(table, 0, (size_t)capacity * sizeof(T));
            return table;
        }

        bool ClusterTextMatches(const Slot& slot, const SChar* units, u32 unitCount)
        {
            if (slot.ClusterTextLength != unitCount) return false;
            const SChar* stored = g_atlas->ClusterText + slot.ClusterTextOffset;
            for (u32 i = 0; i < unitCount; i++)
            {
                if (stored[i] != units[i]) return false;
            }
            return true;
        }

        bool SlotIsStale(const Slot& slot)
        {
            if (slot.State != SlotState::Resident) return false;
            if (slot.Placed.Width == 0) return false;
            return slot.PlotGeneration != g_atlas->Plots[slot.PlotIndex].Generation;
        }

        void RetireSlot(Slot* slot)
        {
            slot->State = SlotState::Tombstone;
            g_atlas->LiveCount--;
            g_atlas->TombstoneCount++;
        }

        Slot* LookupSlot(const SlotKey& key, const SChar* units, u32 unitCount, u64 hash)
        {
            u32 mask = g_atlas->SlotCapacity - 1;
            u32 index = (u32)hash & mask;

            for (u32 probe = 0; probe < g_atlas->SlotCapacity; probe++)
            {
                Slot* slot = &g_atlas->Slots[index];
                if (slot->State == SlotState::Empty) return nullptr;

                if (slot->State != SlotState::Tombstone && KeysEqual(slot->Key, key))
                {
                    bool matches = key.Kind != (u8)EntryKind::ColorCluster || ClusterTextMatches(*slot, units, unitCount);
                    if (matches)
                    {
                        if (SlotIsStale(*slot))
                        {
                            RetireSlot(slot);
                            return nullptr;
                        }
                        return slot;
                    }
                }

                index = (index + 1) & mask;
            }
            return nullptr;
        }

        Slot* ClaimSlot(const SlotKey& key, u64 hash)
        {
            u32 mask = g_atlas->SlotCapacity - 1;
            u32 index = (u32)hash & mask;

            for (u32 probe = 0; probe < g_atlas->SlotCapacity; probe++)
            {
                Slot* slot = &g_atlas->Slots[index];
                if (slot->State == SlotState::Empty || slot->State == SlotState::Tombstone)
                {
                    if (slot->State == SlotState::Tombstone) g_atlas->TombstoneCount--;
                    *slot = {};
                    slot->Key = key;
                    g_atlas->LiveCount++;
                    return slot;
                }
                index = (index + 1) & mask;
            }
            return nullptr;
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
                if (old.State != SlotState::Resident && old.State != SlotState::Missing) continue;

                u32 index = (u32)HashKey(old.Key) & mask;
                while (newSlots[index].State != SlotState::Empty) index = (index + 1) & mask;
                newSlots[index] = old;
                liveCount++;
            }

            g_atlas->Slots = newSlots;
            g_atlas->SlotCapacity = newCapacity;
            g_atlas->LiveCount = liveCount;
            g_atlas->TombstoneCount = 0;
            g_atlas->SlotArenaIndex = newArenaIndex;
            SArena_ResetAndDecommit(&g_atlas->SlotArenas[oldArenaIndex]);
        }

        MetricsSlot* LookupMetrics(const SlotKey& key)
        {
            u32 mask = g_atlas->MetricsCapacity - 1;
            u32 index = (u32)HashKey(key) & mask;

            for (u32 probe = 0; probe < g_atlas->MetricsCapacity; probe++)
            {
                MetricsSlot* slot = &g_atlas->MetricsSlots[index];
                if (!slot->Occupied) return nullptr;
                if (KeysEqual(slot->Key, key)) return slot;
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
            SArena_ResetAndDecommit(&g_atlas->MetricsArenas[oldArenaIndex]);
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
            if (oldCapacity > 0) SArena_ResetAndDecommit(&g_atlas->GlyphRecordMapArenas[oldArenaIndex]);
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
                if (KeysEqual(slot->Key, key)) return;
                index = (index + 1) & mask;
            }
        }

        bool AppendClusterText(const SChar* units, u32 unitCount, u32* outOffset)
        {
            if (g_atlas->ClusterTextUsed + unitCount > c_clusterTextCapacity) return false;
            *outOffset = g_atlas->ClusterTextUsed;
            memcpy(g_atlas->ClusterText + g_atlas->ClusterTextUsed, units, unitCount * sizeof(SChar));
            g_atlas->ClusterTextUsed += unitCount;
            return true;
        }

        bool PlotFits(const Plot& plot, u16 width, u16 height)
        {
            if (plot.CursorX + width <= plot.Width && plot.CursorY + height <= plot.Height)
            {
                return true;
            }
            return plot.CursorY + plot.RowHeight + height <= plot.Height && width <= plot.Width;
        }

        void PlotPlace(Plot* plot, u16 width, u16 height, u16* outX, u16* outY)
        {
            if (plot->CursorX + width > plot->Width)
            {
                plot->CursorY = (u16)(plot->CursorY + plot->RowHeight);
                plot->CursorX = 0;
                plot->RowHeight = 0;
            }

            *outX = (u16)(plot->OriginX + plot->CursorX);
            *outY = (u16)(plot->OriginY + plot->CursorY);

            plot->CursorX = (u16)(plot->CursorX + width);
            plot->RowHeight = max(plot->RowHeight, height);
        }

        void ResetPlot(Plot* plot)
        {
            plot->CursorX = 0;
            plot->CursorY = 0;
            plot->RowHeight = 0;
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
                    plot->Width = plotSize;
                    plot->Height = plotSize;
                    plot->Generation = 1;
                }
            }
            return true;
        }

        bool AllocateRect(TexelFormat format, u16 width, u16 height, u16* outPlotIndex, u16* outX, u16* outY)
        {
            u16 paddedWidth = (u16)(width + c_rectGutter);
            u16 paddedHeight = (u16)(height + c_rectGutter);

            if (paddedWidth > c_pageDimension || paddedHeight > c_pageDimension)
            {
                if (!g_atlas->OversizeWarned)
                {
                    Log::Warn("GlyphAtlas: glyph %ux%u exceeds a %u page and cannot be cached", (u32)width, (u32)height,
                        (u32)c_pageDimension);
                    g_atlas->OversizeWarned = true;
                }
                return false;
            }

            bool oversize = paddedWidth > c_plotDimension || paddedHeight > c_plotDimension;

            for (u32 attempt = 0; attempt < 2; attempt++)
            {
                for (u32 i = 0; i < g_atlas->PlotCount; i++)
                {
                    Plot* plot = &g_atlas->Plots[i];
                    if (g_atlas->Pages[plot->PageIndex].Format != format) continue;
                    if (plot->Width < paddedWidth || plot->Height < paddedHeight) continue;
                    if (attempt == 0 && !plot->InUse) continue;
                    if (!PlotFits(*plot, paddedWidth, paddedHeight)) continue;

                    plot->InUse = true;
                    PlotPlace(plot, paddedWidth, paddedHeight, outX, outY);
                    *outPlotIndex = (u16)i;
                    return true;
                }

                bool freePlotExists = false;
                for (u32 i = 0; i < g_atlas->PlotCount && !freePlotExists; i++)
                {
                    const Plot& plot = g_atlas->Plots[i];
                    freePlotExists = !plot.InUse && g_atlas->Pages[plot.PageIndex].Format == format && plot.Width >= paddedWidth
                                     && plot.Height >= paddedHeight;
                }

                if (!freePlotExists && !CreatePage(format, oversize)) return false;
            }

            return false;
        }

        void EvictOldestPlots()
        {
            S_FAIL_IF(g_atlas->CurrentPhase != Phase::Reclaim);

            for (u32 evicted = 0; evicted < c_maxEvictionsPerFrame; evicted++)
            {
                u32 oldestIndex = c_maxPlots;
                u32 oldestFrame = 0xFFFFFFFFu;

                for (u32 i = 0; i < g_atlas->PlotCount; i++)
                {
                    Plot& plot = g_atlas->Plots[i];
                    if (!plot.InUse) continue;
                    if (plot.LastUsedFrame + c_plotEvictionGraceFrames > g_atlas->FrameIndex) continue;

                    if (plot.LastUsedFrame < oldestFrame)
                    {
                        oldestFrame = plot.LastUsedFrame;
                        oldestIndex = i;
                    }
                }

                if (oldestIndex == c_maxPlots) return;

                Plot& plot = g_atlas->Plots[oldestIndex];
                plot.Generation++;
                ResetPlot(&plot);
                plot.InUse = false;
            }
        }

        void SweepStaleSlots()
        {
            S_FAIL_IF(g_atlas->CurrentPhase != Phase::Reclaim);

            for (u32 i = 0; i < g_atlas->SlotCapacity; i++)
            {
                Slot* slot = &g_atlas->Slots[i];
                if (slot->State != SlotState::Resident) continue;
                if (SlotIsStale(*slot)) RetireSlot(slot);
            }
        }

        bool PlaceRaster(Slot* slot, const Raster& raster, TexelFormat format)
        {
            slot->Placed = {};
            slot->Placed.OffsetX = raster.OffsetX;
            slot->Placed.OffsetY = raster.OffsetY;
            slot->Placed.IsColor = raster.IsColor;
            slot->State = SlotState::Resident;
            slot->LastUsedFrame = g_atlas->FrameIndex;

            if (raster.Width == 0 || raster.Height == 0) return true;

            u16 plotIndex = 0;
            u16 x = 0;
            u16 y = 0;
            if (!AllocateRect(format, raster.Width, raster.Height, &plotIndex, &x, &y))
            {
                g_atlas->AllocFailedLastFrame = true;
                RetireSlot(slot);
                return false;
            }

            Plot& plot = g_atlas->Plots[plotIndex];
            Page& page = g_atlas->Pages[plot.PageIndex];

            if (!Backend::BeginUploads())
            {
                Log::Error("GlyphAtlas: upload scope refused; glyph dropped this frame");
                RetireSlot(slot);
                return false;
            }

            bool uploaded =
                Backend::UploadPage(page.Handle, x, y, raster.Width, raster.Height, raster.Pixels, (u32)raster.Width * TexelSize(format));
            Backend::EndUploads();

            if (!uploaded)
            {
                RetireSlot(slot);
                return false;
            }

            slot->PlotIndex = plotIndex;
            slot->PlotGeneration = plot.Generation;
            slot->Placed.PageHandle = page.Handle;
            slot->Placed.X = x;
            slot->Placed.Y = y;
            slot->Placed.Width = raster.Width;
            slot->Placed.Height = raster.Height;

            plot.LastUsedFrame = g_atlas->FrameIndex;
            return true;
        }

        void TouchSlot(Slot* slot)
        {
            if (slot->LastUsedFrame == g_atlas->FrameIndex) return;
            slot->LastUsedFrame = g_atlas->FrameIndex;
            if (slot->Placed.Width != 0)
            {
                Plot& plot = g_atlas->Plots[slot->PlotIndex];
                if (plot.LastUsedFrame < g_atlas->FrameIndex) plot.LastUsedFrame = g_atlas->FrameIndex;
            }
        }

        bool GlyphPhaseIsStale(const GlyphPhase& phase)
        {
            if (phase.State != GlyphPhaseState::Resident || phase.Placed.Width == 0)
            {
                return false;
            }
            return phase.PlotGeneration != g_atlas->Plots[phase.PlotIndex].Generation;
        }

        void TouchGlyphPhase(GlyphPhase* phase)
        {
            if (phase->LastUsedFrame == g_atlas->FrameIndex) return;
            phase->LastUsedFrame = g_atlas->FrameIndex;
            if (phase->Placed.Width != 0)
            {
                Plot& plot = g_atlas->Plots[phase->PlotIndex];
                if (plot.LastUsedFrame < g_atlas->FrameIndex) plot.LastUsedFrame = g_atlas->FrameIndex;
            }
        }

        bool PlaceGlyphPhase(GlyphPhase* phase, const Raster& raster)
        {
            *phase = {};
            phase->Placed.Width = raster.Width;
            phase->Placed.Height = raster.Height;
            phase->Placed.OffsetX = raster.OffsetX;
            phase->Placed.OffsetY = raster.OffsetY;
            phase->State = GlyphPhaseState::Resident;
            phase->LastUsedFrame = g_atlas->FrameIndex;

            if (raster.Width == 0 || raster.Height == 0) return true;

            u16 plotIndex = 0;
            u16 x = 0;
            u16 y = 0;
            if (!AllocateRect(g_atlas->MonochromeFormat, raster.Width, raster.Height, &plotIndex, &x, &y))
            {
                phase->State = GlyphPhaseState::Empty;
                g_atlas->AllocFailedLastFrame = true;
                return false;
            }

            Plot& plot = g_atlas->Plots[plotIndex];
            Page& page = g_atlas->Pages[plot.PageIndex];
            if (!Backend::BeginUploads())
            {
                Log::Error("GlyphAtlas: upload scope refused; glyph dropped this frame");
                phase->State = GlyphPhaseState::Empty;
                return false;
            }

            bool uploaded = Backend::UploadPage(page.Handle, x, y, raster.Width, raster.Height, raster.Pixels,
                (u32)raster.Width * TexelSize(g_atlas->MonochromeFormat));
            Backend::EndUploads();
            if (!uploaded)
            {
                phase->State = GlyphPhaseState::Empty;
                return false;
            }

            phase->Placed.PageHandle = page.Handle;
            phase->Placed.X = x;
            phase->Placed.Y = y;
            phase->PlotIndex = plotIndex;
            phase->PlotGeneration = plot.Generation;
            plot.LastUsedFrame = g_atlas->FrameIndex;
            return true;
        }

        Metrics MetricsFromRaster(const Raster& raster)
        {
            Metrics metrics = {};
            metrics.Width = raster.Width;
            metrics.Height = raster.Height;
            return metrics;
        }

        SArena* RasterScratchArena()
        {
            if (g_atlas->FrameArena) return g_atlas->FrameArena;
            if (!g_atlas->OutOfFrameArena.Base)
            {
                g_atlas->OutOfFrameArena = SArena_MakeSmall();
            }
            return &g_atlas->OutOfFrameArena;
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
        if (g_atlas && g_atlas->Initialized) return;

        g_atlas = SArena_PushAndZeroStruct(permanentArena, AtlasState);
        g_atlas->PermanentArena = permanentArena;

        g_atlas->SlotCapacity = c_initialSlotCapacity;
        g_atlas->Slots =
            AllocateTable<Slot>(g_atlas->SlotArenas, g_atlas->SlotArenaIndex, g_atlas->SlotCapacity, c_maxSlotCapacity);

        g_atlas->MetricsCapacity = c_initialMetricsCapacity;
        g_atlas->MetricsSlots = AllocateTable<MetricsSlot>(
            g_atlas->MetricsArenas, g_atlas->MetricsArenaIndex, g_atlas->MetricsCapacity, c_maxMetricsCapacity);

        g_atlas->ClusterText = (SChar*)SArena_Alloc(permanentArena, c_clusterTextCapacity * sizeof(SChar), alignof(SChar));

        g_atlas->MonochromeFormat = Backend::MonochromePageFormat();
        g_atlas->FrameIndex = 1;
        g_atlas->DpiScale = 1.0f;
        g_atlas->MetricsGeneration = 1;
        g_atlas->GlyphRecordGeneration = 1;
        g_atlas->CurrentPhase = Phase::Idle;
        g_atlas->Initialized = true;
    }

    void Shutdown()
    {
        if (!g_atlas) return;
        for (u32 i = 0; i < g_atlas->PageCount; i++)
        {
            Backend::DestroyPage(&g_atlas->Pages[i].Handle);
        }
        g_atlas->PageCount = 0;
        g_atlas->PlotCount = 0;
        if (g_atlas->OutOfFrameArena.Base) SArena_Release(&g_atlas->OutOfFrameArena);
        for (u32 i = 0; i < 2; i++)
        {
            if (g_atlas->SlotArenas[i].Base) SArena_Release(&g_atlas->SlotArenas[i]);
            if (g_atlas->MetricsArenas[i].Base) SArena_Release(&g_atlas->MetricsArenas[i]);
            if (g_atlas->GlyphRecordMapArenas[i].Base) SArena_Release(&g_atlas->GlyphRecordMapArenas[i]);
        }
        g_atlas->Initialized = false;
        g_atlas = nullptr;
    }

    void OnDeviceLost()
    {
        if (!g_atlas) return;

        for (u32 i = 0; i < g_atlas->PageCount; i++)
        {
            Backend::DestroyPage(&g_atlas->Pages[i].Handle);
        }
        memset(g_atlas->Pages, 0, sizeof(g_atlas->Pages));
        memset(g_atlas->Plots, 0, sizeof(g_atlas->Plots));
        memset(g_atlas->PageCountByFormat, 0, sizeof(g_atlas->PageCountByFormat));
        g_atlas->PageCount = 0;
        g_atlas->PlotCount = 0;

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

        for (u32 i = 0; i < g_atlas->PlotCount; i++)
        {
            g_atlas->Plots[i].Generation++;
            ResetPlot(&g_atlas->Plots[i]);
            g_atlas->Plots[i].InUse = false;
        }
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

        bool tableUnderPressure = (g_atlas->LiveCount + g_atlas->TombstoneCount) * 4 >= g_atlas->SlotCapacity * 3;
        bool tombstoneHeavy = g_atlas->TombstoneCount > g_atlas->SlotCapacity / 8;

        if (tableUnderPressure && g_atlas->SlotCapacity < c_maxSlotCapacity)
        {
            RehashSlots(g_atlas->SlotCapacity * 2);
        }
        else if (tombstoneHeavy)
        {
            RehashSlots(g_atlas->SlotCapacity);
        }

        if (MetricsUnderPressure() && g_atlas->MetricsCapacity < c_maxMetricsCapacity)
        {
            RehashMetrics(g_atlas->MetricsCapacity * 2);
        }

        if (g_atlas->AllocFailedLastFrame)
        {
            SweepStaleSlots();
            EvictOldestPlots();
            g_atlas->AllocFailedLastFrame = false;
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

        SlotKey key = {};
        key.FontId = fontId;
        key.ContentId = (u64)glyphIndex;
        key.PhysicalSize64 = physicalSize64;
        key.PhaseX = placement.PhaseX;
        key.PhaseY = placement.PhaseY;
        key.Kind = (u8)EntryKind::Monochrome;

        u64 hash = HashKey(key);
        Slot* slot = LookupSlot(key, nullptr, 0, hash);
        if (slot)
        {
            if (slot->State == SlotState::Missing) return nullptr;
            TouchSlot(slot);
            return slot->Placed.Width != 0 ? &slot->Placed : nullptr;
        }

        SArena* arena = RasterScratchArena();
        size_t mark = arena->Used;

        GlyphRequest request = {};
        request.FontId = fontId;
        request.FontHandle = fontHandle;
        request.GlyphIndex = glyphIndex;
        request.PhysicalSize64 = physicalSize64;
        request.PhaseX = placement.PhaseX;
        request.PhaseY = placement.PhaseY;

        Raster raster = {};
        Perf::Count(Perf::Counter::GlyphsRasterized);
        bool rasterized = Backend::RasterizeGlyph(request, arena, &raster);

        slot = ClaimSlot(key, hash);
        if (!slot)
        {
            SArena_Restore(arena, mark);
            g_atlas->AllocFailedLastFrame = true;
            return nullptr;
        }

        if (!rasterized)
        {
            slot->State = SlotState::Missing;
            SArena_Restore(arena, mark);
            return nullptr;
        }

        bool placed = PlaceRaster(slot, raster, g_atlas->MonochromeFormat);
        SArena_Restore(arena, mark);

        if (!placed || slot->Placed.Width == 0) return nullptr;
        return &slot->Placed;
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

        GlyphPhase* phase = &record->Phases[GlyphPhaseIndex(placement)];
        if (phase->State == GlyphPhaseState::Resident)
        {
            if (phase->LastUsedFrame == g_atlas->FrameIndex)
            {
                return phase->Placed.Width != 0 && phase->Placed.Height != 0 ? &phase->Placed : nullptr;
            }
            if (GlyphPhaseIsStale(*phase))
            {
                phase->State = GlyphPhaseState::Empty;
            }
            else
            {
                TouchGlyphPhase(phase);
                return phase->Placed.Width != 0 && phase->Placed.Height != 0 ? &phase->Placed : nullptr;
            }
        }
        if (phase->State == GlyphPhaseState::Missing) return nullptr;

        SArena* arena = RasterScratchArena();
        size_t mark = arena->Used;
        GlyphRequest request = {};
        request.FontId = record->FontId;
        request.FontHandle = fontHandle;
        request.GlyphIndex = record->GlyphIndex;
        request.PhysicalSize64 = record->PhysicalSize64;
        request.PhaseX = placement.PhaseX;
        request.PhaseY = placement.PhaseY;

        Raster raster = {};
        Perf::Count(Perf::Counter::GlyphsRasterized);
        bool rasterized = Backend::RasterizeGlyph(request, arena, &raster);
        if (!rasterized)
        {
            phase->State = GlyphPhaseState::Missing;
            SArena_Restore(arena, mark);
            return nullptr;
        }

        bool placed = PlaceGlyphPhase(phase, raster);
        SArena_Restore(arena, mark);
        if (!placed || phase->Placed.Width == 0 || phase->Placed.Height == 0)
        {
            return nullptr;
        }
        return &phase->Placed;
    }

    const Entry* AcquireCluster(u64 fontId, const void* fontHandle, const SChar* units, u32 unitCount, u16 physicalSize64,
        Placement placement)
    {
        if (!g_atlas || !units || unitCount == 0) return nullptr;

        SlotKey key = {};
        key.FontId = fontId;
        key.ContentId = Hash64Chars(units, unitCount);
        key.PhysicalSize64 = physicalSize64;
        key.PhaseX = placement.PhaseX;
        key.PhaseY = placement.PhaseY;
        key.Kind = (u8)EntryKind::ColorCluster;

        u64 hash = HashKey(key);
        Slot* slot = LookupSlot(key, units, unitCount, hash);
        if (slot)
        {
            if (slot->State == SlotState::Missing) return nullptr;
            TouchSlot(slot);
            return slot->Placed.Width != 0 ? &slot->Placed : nullptr;
        }

        u32 textOffset = 0;
        if (!AppendClusterText(units, unitCount, &textOffset)) return nullptr;

        SArena* arena = RasterScratchArena();
        size_t mark = arena->Used;

        ClusterRequest request = {};
        request.FontId = fontId;
        request.FontHandle = fontHandle;
        request.Units = units;
        request.UnitCount = unitCount;
        request.PhysicalSize64 = physicalSize64;
        request.PhaseX = placement.PhaseX;
        request.PhaseY = placement.PhaseY;

        Raster raster = {};
        Perf::Count(Perf::Counter::GlyphsRasterized);
        bool rasterized = Backend::RasterizeCluster(request, arena, &raster);

        slot = ClaimSlot(key, hash);
        if (!slot)
        {
            SArena_Restore(arena, mark);
            g_atlas->AllocFailedLastFrame = true;
            return nullptr;
        }

        slot->ClusterTextOffset = textOffset;
        slot->ClusterTextLength = (u8)unitCount;

        if (!rasterized)
        {
            slot->State = SlotState::Missing;
            SArena_Restore(arena, mark);
            return nullptr;
        }

        bool placed = PlaceRaster(slot, raster, TexelFormat::BGRA8);
        SArena_Restore(arena, mark);

        if (!placed || slot->Placed.Width == 0) return nullptr;
        return &slot->Placed;
    }

    const Entry* AcquireSymbol(const SChar* name, u16 physicalSize64)
    {
        if (!g_atlas || !name) return nullptr;

        SlotKey key = {};
        key.ContentId = Hash64Chars(name, (u32)SStr_Length(name));
        key.PhysicalSize64 = physicalSize64;
        key.Kind = (u8)EntryKind::Symbol;

        u64 hash = HashKey(key);
        Slot* slot = LookupSlot(key, nullptr, 0, hash);
        if (slot)
        {
            if (slot->State == SlotState::Missing) return nullptr;
            TouchSlot(slot);
            return slot->Placed.Width != 0 ? &slot->Placed : nullptr;
        }

        SArena* arena = RasterScratchArena();
        size_t mark = arena->Used;

        SymbolRequest request = {};
        request.Name = name;
        request.PhysicalSize64 = physicalSize64;

        Raster raster = {};
        Perf::Count(Perf::Counter::GlyphsRasterized);
        bool rasterized = Backend::RasterizeSymbol(request, arena, &raster);

        slot = ClaimSlot(key, hash);
        if (!slot)
        {
            SArena_Restore(arena, mark);
            g_atlas->AllocFailedLastFrame = true;
            return nullptr;
        }

        if (!rasterized)
        {
            slot->State = SlotState::Missing;
            SArena_Restore(arena, mark);
            return nullptr;
        }

        StoreMetrics(key, MetricsFromRaster(raster));
        bool placed = PlaceRaster(slot, raster, g_atlas->MonochromeFormat);
        SArena_Restore(arena, mark);

        if (!placed || slot->Placed.Width == 0) return nullptr;
        return &slot->Placed;
    }

    bool GetSymbolMetrics(const SChar* name, u16 physicalSize64, Metrics* outMetrics)
    {
        if (!g_atlas || !name || !outMetrics) return false;

        SlotKey key = {};
        key.ContentId = Hash64Chars(name, (u32)SStr_Length(name));
        key.PhysicalSize64 = physicalSize64;
        key.Kind = (u8)EntryKind::Symbol;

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
