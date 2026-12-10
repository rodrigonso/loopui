#include "loopui/pch.h"
#include "harness/live_frame.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"
#include "loopui/host/host_internal.h"
#include <atomic>
#include <string.h>

namespace Harness::LiveFrame
{
    namespace
    {
        constexpr u32 c_magic = 0x4C554652u;
        constexpr u32 c_version = 1u;
        constexpr u64 c_viewerTimeoutUs = 1500000ull;
        constexpr u64 c_minIntervalUs = 16666ull;
        constexpr u64 c_minSlotCapacity = 4ull * 1024ull * 1024ull;

        struct SlotMeta
        {
            u32 Generation;
            u32 Width;
            u32 Height;
            u32 Stride;
            f32 Scale;
            u32 Frame;
            u32 Dark;
            u32 Padding;
            u64 Pid;
            u64 SlotCapacity;
        };

        struct ControlBlock
        {
            u32 Magic;
            u32 Version;
            std::atomic<u64> ViewerHeartbeatUs;
            std::atomic<u32> Seq;
            std::atomic<u32> ActiveSlot;
            std::atomic<u32> NextGeneration;
            u32 Reserved;
            SlotMeta Slots[2];
        };

        static_assert(std::atomic<u64>::is_always_lock_free, "LiveFrame requires lock-free 64-bit atomics");
        static_assert(std::atomic<u32>::is_always_lock_free, "LiveFrame requires lock-free 32-bit atomics");

        bool FormatControlPath(const SChar* prefix, SChar* out, u32 capacity)
        {
            return prefix && prefix[0] && SStr_Format(out, capacity, S("%s.live"), prefix) < capacity;
        }

        bool FormatPixelPath(const SChar* prefix, u32 generation, SChar* out, u32 capacity)
        {
            return prefix && prefix[0] && SStr_Format(out, capacity, S("%s.%u.frame"), prefix, generation) < capacity;
        }

        void EnsureInitialized(ControlBlock* ctrl)
        {
            if (ctrl->Magic == c_magic && ctrl->Version == c_version) return;
            memset(ctrl, 0, sizeof(ControlBlock));
            ctrl->NextGeneration.store(1u, std::memory_order_relaxed);
            ctrl->Version = c_version;
            std::atomic_thread_fence(std::memory_order_release);
            ctrl->Magic = c_magic;
        }

        bool IsControlValid(const ControlBlock* ctrl)
        {
            return ctrl && ctrl->Magic == c_magic && ctrl->Version == c_version;
        }

        u64 GrowCapacity(u64 required)
        {
            u64 cap = required + (required >> 1);
            if (cap < c_minSlotCapacity) cap = c_minSlotCapacity;
            constexpr u64 c_align = 1024ull * 1024ull;
            return (cap + c_align - 1ull) & ~(c_align - 1ull);
        }

        bool ParentAndStem(const SChar* prefix, SChar* directory, u32 dirCap, SChar* stem, u32 stemCap)
        {
            const SChar* last = prefix;
            for (const SChar* c = prefix; *c; ++c)
                if (*c == u'\\' || *c == u'/') last = c + 1;
            const u32 dirLen = (u32)(last - prefix);
            if (dirLen < 2 || dirLen >= dirCap) return false;
            SStr_CopyCounted(directory, dirCap, prefix, dirLen - 1);
            const u32 stemLen = SStr_Length(last);
            if (!stemLen || stemLen >= stemCap) return false;
            SStr_CopyCounted(stem, stemCap, last, stemLen);
            return true;
        }
    }

    bool Publisher::Open(const SChar* prefix)
    {
        Close();
        if (!prefix || !prefix[0] || SStr_Copy(Prefix, FileSystem::MaxPathLength, prefix) >= FileSystem::MaxPathLength)
            return false;
        SChar controlPath[FileSystem::MaxPathLength];
        if (!FormatControlPath(Prefix, controlPath, FileSystem::MaxPathLength)) return false;
        if (!Platform::OpenMappedFile(controlPath, sizeof(ControlBlock), true, true, &Control)) return false;
        EnsureInitialized(static_cast<ControlBlock*>(Control.View));
        Scratch = SArena_Create({ .Name = "live_frame_pub" });
        Perf::ExcludeArena(Scratch);
        Pid = Platform::CurrentProcessID();
        CleanupStaleFiles();
        return true;
    }

    void Publisher::CleanupStaleFiles()
    {
        SChar directory[FileSystem::MaxPathLength];
        SChar stem[256];
        if (!ParentAndStem(Prefix, directory, FileSystem::MaxPathLength, stem, 256)) return;
        SChar matchPrefix[300];
        if (SStr_Format(matchPrefix, 300, S("%s."), stem) >= 300) return;
        const u32 matchLen = SStr_Length(matchPrefix);

        const SArenaTemp scratch = SArena_BeginScratch();
        const SChar** files = nullptr;
        u32 count = 0;
        if (Platform::ListFiles(directory, S(".frame"), false, scratch.Arena, &files, &count))
        {
            for (u32 i = 0; i < count; ++i)
            {
                const SChar* name = files[i];
                for (const SChar* c = files[i]; *c; ++c)
                    if (*c == u'\\' || *c == u'/') name = c + 1;
                bool matches = true;
                for (u32 j = 0; j < matchLen; ++j)
                {
                    if (SChar_ToLowerAscii(name[j]) != SChar_ToLowerAscii(matchPrefix[j]))
                    {
                        matches = false;
                        break;
                    }
                }
                if (matches) FileSystem::RemoveFile(files[i]);
            }
        }
        SArena_EndScratch(scratch);
    }

    void Publisher::Close()
    {
        Platform::CloseMappedFile(&Pixels);
        if (PixelPath[0])
        {
            FileSystem::RemoveFile(PixelPath);
            PixelPath[0] = 0;
        }
        Platform::CloseMappedFile(&Control);
        if (Scratch)
        {
            Perf::IncludeArena(Scratch);
            SArena_Release(Scratch);
            Scratch = nullptr;
        }
        Prefix[0] = 0;
        CurrentGeneration = 0;
        CurrentSlotCapacity = 0;
        LastPublishUs = 0;
        PublishedFrame = 0;
        Pid = 0;
    }

    bool Publisher::ViewerActive(u64 nowUs) const
    {
        const auto* ctrl = static_cast<const ControlBlock*>(Control.View);
        if (!IsControlValid(ctrl)) return false;
        const u64 hb = ctrl->ViewerHeartbeatUs.load(std::memory_order_relaxed);
        if (!hb) return false;
        return nowUs <= hb || (nowUs - hb) < c_viewerTimeoutUs;
    }

    bool Publisher::ShouldPublish(u64 nowUs, bool force) const
    {
        if (!ViewerActive(nowUs)) return false;
        if (force || !LastPublishUs) return true;
        return nowUs >= LastPublishUs && (nowUs - LastPublishUs) >= c_minIntervalUs;
    }

    bool Publisher::EnsurePixelMapping(u64 requiredSlotBytes)
    {
        if (Pixels.View && CurrentSlotCapacity >= requiredSlotBytes) return true;
        auto* ctrl = static_cast<ControlBlock*>(Control.View);
        const u64 newCapacity = GrowCapacity(requiredSlotBytes);
        const u32 newGeneration = ctrl->NextGeneration.fetch_add(1u, std::memory_order_acq_rel);
        SChar newPath[FileSystem::MaxPathLength];
        if (!FormatPixelPath(Prefix, newGeneration, newPath, FileSystem::MaxPathLength)) return false;

        Platform::MappedFile nextPixels = {};
        if (!Platform::OpenMappedFile(newPath, newCapacity * 2ull, true, true, &nextPixels)) return false;

        Platform::CloseMappedFile(&Pixels);
        if (PixelPath[0]) FileSystem::RemoveFile(PixelPath);
        Pixels = nextPixels;
        SStr_Copy(PixelPath, FileSystem::MaxPathLength, newPath);
        CurrentGeneration = newGeneration;
        CurrentSlotCapacity = newCapacity;
        return true;
    }

    bool Publisher::Publish(Host::Offscreen::Instance* host, bool force)
    {
        if (!host || !Control.View) return false;
        const Host::FrameOutput& output = Host::Offscreen::GetLastOutput(host);
        if (!output.Frame) return false;
        const u64 nowUs = Time::GetTickCountUs();
        if (!ShouldPublish(nowUs, force)) return false;

        const Size32 viewport = Host::Offscreen::GetEnvironment(host).Viewport;
        if (!viewport.Width || !viewport.Height) return false;

        SArena_Reset(Scratch);
        const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(
            host, { 0, 0, (i32)viewport.Width, (i32)viewport.Height }, Scratch);
        if (!frame.Pixels || !frame.Width || !frame.Height || !frame.Stride) return false;

        const u64 byteCount = (u64)frame.Stride * (u64)frame.Height;
        if (!EnsurePixelMapping(byteCount)) return false;

        auto* ctrl = static_cast<ControlBlock*>(Control.View);
        const u32 curSlot = ctrl->ActiveSlot.load(std::memory_order_relaxed) & 1u;
        const u32 nextSlot = curSlot ^ 1u;

        u8* dst = static_cast<u8*>(Pixels.View) + (size_t)nextSlot * (size_t)CurrentSlotCapacity;
        memcpy(dst, frame.Pixels, (size_t)byteCount);

        const f32 scale = Host::Offscreen::GetScale(host);
        SlotMeta& meta = ctrl->Slots[nextSlot];
        meta.Generation = CurrentGeneration;
        meta.Width = frame.Width;
        meta.Height = frame.Height;
        meta.Stride = frame.Stride;
        meta.Scale = scale > 0.0f ? scale : 1.0f;
        meta.Frame = output.Frame;
        meta.Dark = output.Dark ? 1u : 0u;
        meta.Pid = Pid;
        meta.SlotCapacity = CurrentSlotCapacity;

        ctrl->ActiveSlot.store(nextSlot, std::memory_order_release);
        ctrl->Seq.fetch_add(1u, std::memory_order_release);
        LastPublishUs = nowUs;
        PublishedFrame = output.Frame;
        return true;
    }

    bool Subscriber::Open(const SChar* prefix)
    {
        Close();
        if (!prefix || !prefix[0] || SStr_Copy(Prefix, FileSystem::MaxPathLength, prefix) >= FileSystem::MaxPathLength)
            return false;
        SChar controlPath[FileSystem::MaxPathLength];
        if (!FormatControlPath(Prefix, controlPath, FileSystem::MaxPathLength)) return false;
        if (!Platform::OpenMappedFile(controlPath, sizeof(ControlBlock), true, true, &Control)) return false;
        EnsureInitialized(static_cast<ControlBlock*>(Control.View));
        TouchHeartbeat(Time::GetTickCountUs());
        return true;
    }

    void Subscriber::Close()
    {
        Platform::CloseMappedFile(&Pixels);
        Platform::CloseMappedFile(&Control);
        Prefix[0] = 0;
        MappedGeneration = 0;
        MappedSlotCapacity = 0;
        LastSeq = 0;
    }

    void Subscriber::TouchHeartbeat(u64 nowUs)
    {
        auto* ctrl = static_cast<ControlBlock*>(Control.View);
        if (!IsControlValid(ctrl)) return;
        ctrl->ViewerHeartbeatUs.store(nowUs, std::memory_order_relaxed);
    }

    u32 Subscriber::LatestSeq() const
    {
        const auto* ctrl = static_cast<const ControlBlock*>(Control.View);
        if (!IsControlValid(ctrl)) return 0;
        return ctrl->Seq.load(std::memory_order_acquire);
    }

    bool Subscriber::EnsurePixelMapping(u32 generation, u64 slotCapacity)
    {
        if (Pixels.View && MappedGeneration == generation && MappedSlotCapacity == slotCapacity) return true;
        if (!generation || !slotCapacity) return false;
        SChar path[FileSystem::MaxPathLength];
        if (!FormatPixelPath(Prefix, generation, path, FileSystem::MaxPathLength)) return false;

        Platform::MappedFile next = {};
        if (!Platform::OpenMappedFile(path, slotCapacity * 2ull, false, false, &next)) return false;
        Platform::CloseMappedFile(&Pixels);
        Pixels = next;
        MappedGeneration = generation;
        MappedSlotCapacity = slotCapacity;
        return true;
    }

    bool Subscriber::Read(Frame* out, SArena* arena)
    {
        if (!out || !arena || !Control.View) return false;
        const auto* ctrl = static_cast<const ControlBlock*>(Control.View);
        if (!IsControlValid(ctrl)) return false;

        for (u32 attempt = 0; attempt < 3; ++attempt)
        {
            const u32 seq1 = ctrl->Seq.load(std::memory_order_acquire);
            if (!seq1 || seq1 == LastSeq) return false;

            const u32 slot = ctrl->ActiveSlot.load(std::memory_order_acquire) & 1u;
            const SlotMeta meta = ctrl->Slots[slot];
            const u64 byteCount = (u64)meta.Stride * (u64)meta.Height;
            if (!meta.Width || !meta.Height || !meta.Stride || !byteCount || byteCount > meta.SlotCapacity)
                continue;
            if (!EnsurePixelMapping(meta.Generation, meta.SlotCapacity)) continue;

            u8* copy = (u8*)SArena_AllocRaw(arena, (size_t)byteCount, 16);
            const u8* src = static_cast<const u8*>(Pixels.View) + (size_t)slot * (size_t)meta.SlotCapacity;
            memcpy(copy, src, (size_t)byteCount);

            std::atomic_thread_fence(std::memory_order_acquire);
            const u32 seq2 = ctrl->Seq.load(std::memory_order_acquire);
            if (seq2 - seq1 >= 2u) continue;

            out->Seq = seq1;
            out->FrameNumber = meta.Frame;
            out->Width = meta.Width;
            out->Height = meta.Height;
            out->Stride = meta.Stride;
            out->Scale = meta.Scale > 0.0f ? meta.Scale : 1.0f;
            out->Dark = meta.Dark != 0;
            out->Pid = meta.Pid;
            out->Pixels = copy;
            LastSeq = seq1;
            return true;
        }
        return false;
    }
}
