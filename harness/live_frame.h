#pragma once
#include "harness/platform.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/filesystem/filesystem.h"

namespace Host::Offscreen
{
    struct Instance;
}

namespace Harness::LiveFrame
{
    struct Frame
    {
        u32 Seq = 0;
        u32 FrameNumber = 0;
        u32 Width = 0;
        u32 Height = 0;
        u32 Stride = 0;
        f32 Scale = 1.0f;
        bool Dark = true;
        u64 Pid = 0;
        u8* Pixels = nullptr;
    };

    class Publisher
    {
    public:
        bool Open(const SChar* prefix);
        void Close();

        bool IsOpen() const { return Control.View != nullptr; }
        bool ViewerActive(u64 nowUs) const;
        bool ShouldPublish(u64 nowUs, bool force) const;

        bool Publish(Host::Offscreen::Instance* host, bool force);

        u32 LastPublishedFrame() const { return PublishedFrame; }

    private:
        bool EnsurePixelMapping(u64 requiredSlotBytes);
        void CleanupStaleFiles();

        SChar Prefix[FileSystem::MaxPathLength] = {};
        SChar PixelPath[FileSystem::MaxPathLength] = {};
        Platform::MappedFile Control = {};
        Platform::MappedFile Pixels = {};
        SArena* Scratch = nullptr;
        u32 CurrentGeneration = 0;
        u64 CurrentSlotCapacity = 0;
        u64 LastPublishUs = 0;
        u32 PublishedFrame = 0;
        u64 Pid = 0;
    };

    class Subscriber
    {
    public:
        bool Open(const SChar* prefix);
        void Close();

        bool IsOpen() const { return Control.View != nullptr; }
        void TouchHeartbeat(u64 nowUs);
        u32 LatestSeq() const;
        bool Read(Frame* out, SArena* arena);

    private:
        bool EnsurePixelMapping(u32 generation, u64 slotCapacity);

        SChar Prefix[FileSystem::MaxPathLength] = {};
        Platform::MappedFile Control = {};
        Platform::MappedFile Pixels = {};
        u32 MappedGeneration = 0;
        u64 MappedSlotCapacity = 0;
        u32 LastSeq = 0;
    };
}
