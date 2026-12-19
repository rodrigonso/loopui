#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace Perf
{
    enum class Counter : u32
    {
        Frames,
        Requested,
        RequestedInput,
        RequestedAnimation,
        RequestedDecorative,
        RequestedLayout,
        RequestedWindow,
        ElementsBuilt,
        ElementsCreated,
        ElementsRetired,
        StatesCreated,
        StatesReleased,
        LayoutComputed,
        LayoutCached,
        TextRequests,
        TextShaped,
        TextCacheResets,
        TextIndexed,
        TextParagraphs,
        TextWidthProbes,
        TextWidthUnits,
        TextRunHits,
        TextRunMisses,
        TextRunEvictions,
        GlyphsRasterized,
        DrawCalls,
        DrawInstances,
        DrawPathTriangles,
        ShaderPasses,
        ShaderSnapshots,
        ShaderPixels,
        ShaderPipelineCreates,
        ShaderSurfaceCreates,
        ShaderSurfaceReuses,
        ShaderSurfaceReleases,
        Count,
    };

    enum class ElementCounter : u32
    {
        Built,
        Created,
        LayoutComputed,
        TextRequests,
        TextShaped,
        Count,
    };

    struct ElementCounts
    {
        u64 Key;
        const SChar* Id;
        u32 Counts[(u32)ElementCounter::Count];
    };

    struct ElementTable
    {
        const ElementCounts* Entries;
        u32 Count;
        bool Truncated;
    };

    constexpr u32 NoElement = 0xFFFFFFFFu;

    struct FrameTiming
    {
        f32 CpuMs;
        f32 BuildMs;
        f32 LayoutMs;
        f32 RenderMs;
        f32 GpuMs;
    };

    void Enable(bool enabled);
    bool IsEnabled();

    void Reset();

    void Count(Counter counter, u64 n = 1);
    void CountText(Counter counter);
    u64 Get(Counter counter);

    void ElementBuilt(u32* place, u64 key, const SChar* id, bool created);
    u32 EnterLayout(u32 place);
    u32 SetScope(u32 place);

    ElementTable GetElements();
    const ElementCounts* FindElement(u64 key);

    void RecordUiPhases(f32 layoutMs, f32 renderMs);
    void EndFrame(f32 cpuMs, f32 buildMs, f32 gpuMs, u64 frameArenaPeak);
    u64 GetFrameArenaPeak();
    u32 GetTimings(FrameTiming* out, u32 capacity);

    void ShaderSurfaceCreated(u64 bytes);
    void ShaderSurfaceReleased(u64 bytes);
    u64 GetShaderTextureBytes();
    u64 GetShaderTextureBytesPeak();

    u64 GetCommitted();
    u64 GetCommittedAtReset();
    void ExcludeArena(const SArena* arena);
    void IncludeArena(const SArena* arena);
}
