#include "tests/unit/support.h"
#include "loopui/runtime/desktop_internal.h"

namespace UnitTests
{
    void Desktop_OversizedInputsAndFullQueue_RejectRequestsWithinBudget()
    {
        namespace Service = Desktop::Internal;
        Runtime::Context runtime = {};
        auto& context = runtime.Desktop;
        Runtime::Bind(&runtime);
        const auto scratch = SArena_BeginScratch();
        const u32 length = Service::MaxInputBytes / sizeof(SChar);
        auto* large = SArena_PushArray<SChar>(scratch.Arena, length + 1);
        for (u32 i = 0; i < length; ++i) large[i] = 'x';
        Expect(!Desktop::ShowMessage({ .Message = large }).IsValid(), "oversized message rejected");
        large[length / 2] = 0;
        Expect(!Desktop::SaveFile({ .Title = large, .SuggestedName = large }, nullptr).IsValid(), "aggregate input bound");
        const SChar* extensions[] = { large, large };
        const Desktop::FileFilter filter = { S("filter"), extensions, 2 };
        Expect(!Desktop::OpenFile({ .Filters = &filter, .FilterCount = 1 }, nullptr).IsValid(), "nested input bound");
        SArena_EndScratch(scratch);
        Expect(!context.Count, "rejections do not consume slots");
        for (u32 i = 0; i < 16; ++i)
        {
            const bool multiple = i % 2 != 0;
            const auto id = Desktop::OpenFile({ .Multiple = multiple }, nullptr);
            Expect(id.IsValid(), "queue capacity");
            auto* arena = context.Last->Arena;
            Expect(arena->Reserved == (multiple ? Service::MultipleReserve : Service::RequestReserve), "bounded desktop arena");
            Expect(!Service::AllocatePath(arena, arena->Reserved / sizeof(SChar)), "result cannot overrun the request arena");
        }
        Expect(!Desktop::OpenFile({}, nullptr).IsValid(), "full queue rejects a request");
        Service::Shutdown();
        Runtime::Bind(nullptr);
    }

    void Desktop_CancellationPostFails_AllowsRetryWithoutLeakingReferences()
    {
        namespace Service = Desktop::Internal;
        Runtime::Context runtime = {};
        auto& context = runtime.Desktop;
        Windowing::NativeWork* pending = nullptr;
        runtime.Window = { &pending };
        context.Post = [](Windowing::Handle owner, Windowing::NativeWork* work)
        {
            auto** slot = (Windowing::NativeWork**)owner.Value;
            if (*slot) return false;
            *slot = work;
            return true;
        };
        Runtime::Bind(&runtime);
        Desktop::Status outcome = Desktop::Status::Failed;
        auto id = Desktop::OpenFile({}, [](const Desktop::Result& r) { *(Desktop::Status*)r.UserData = r.Outcome; }, &outcome);
        Service::PresentNext();
        auto* show = pending;
        Expect(!Desktop::Cancel(id), "a failed post does not report cancellation");
        Expect(!context.First->Cancelled && context.First->References == 2, "failed cancellation retains no ownership");
        pending = nullptr;
        Expect(Desktop::Cancel(id), "failed native dismissal can be retried");
        show->Run(show->Data);
        Service::Dispatch();
        Expect(outcome == Desktop::Status::Cancelled, "cancelled callback delivered");
        pending->Run(pending->Data);
        Service::Shutdown();
        Runtime::Bind(nullptr);
    }
}
