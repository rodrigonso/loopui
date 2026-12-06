#include "loopui/pch.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/host/app.h"
#include "loopui/platform/event_queue/event_queue.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/primitives/text.h"
#include "hot_config.h"
#include "helper.h"

int HotReloadExtraValue();
#if S_PLATFORM_WINDOWS
bool HotReloadReadExeResources(char* versionOut, char* extraOut, unsigned int extraCap);
#endif

namespace App
{
    namespace
    {
        struct State
        {
            SArena* TaskArena = nullptr;
            u32* TaskCounter = nullptr;
            Image::Handle AutoImage = {};
            bool LeakArena = false;
            bool DanglingCall = false;
        };

        State* g = nullptr;
        SEvent g_never = {};

        Icons::Symbol ResolveTestIcon(u32 value)
        {
            return Icons::GlyphSymbol(S("Segoe UI"), value ? 0x2605u : 0x2606u);
        }

        void TaskWorker(void* context)
        {
            auto* counter = (u32*)context;
            while (!Tasks::IsCanceled())
            {
                SAtomicFetchAdd(counter, 1);
                SEventWaitFor(&g_never, 1);
            }
        }

        void DanglingCallback(void*) {}

        SString AsciiToSString(SArena* arena, const char* ascii)
        {
            u32 length = 0;
            while (ascii[length]) ++length;
            SChar buffer[128];
            const u32 written = SStr_FromUtf8(ascii, length, buffer, 128);
            buffer[written < 128 ? written : 127] = 0;
            return SString_FromCStr(arena, buffer);
        }
    }

    void Configure(Host::Config& config) { config.AppName = S("HotReloadApp"); }

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        g = SArena_PushAndZeroStruct(permanentArena, State);
        Icons::RegisterCatalog(Icons::FirstAppCatalog, ResolveTestIcon);

        const u32 pixels[4] = { 0xFFFFFFFFu, 0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u };
        g->AutoImage = Image::LoadFromPixels(2, 2, 8, pixels, Image::PixelFormat::BGRA8Premultiplied).Image;

        g->TaskArena = SArena_Create({ .Name = "hot_task_arena" });
        g->TaskCounter = SArena_PushAndZeroStruct(g->TaskArena, u32);
        Tasks::Submit(TaskWorker, nullptr, g->TaskCounter);
    }

    void Begin() {}
    void End() {}

    void Shutdown()
    {
        if (!g) return;
        if (g->TaskArena)
        {
            SArena_Release(g->TaskArena);
            g->TaskArena = nullptr;
        }
        if (g->LeakArena) (void)SArena_Create({ .Name = "leaked_hot_arena" });
        if (g->DanglingCall) EventQueue::Call(EventQueue::Current(), DanglingCallback, nullptr);
    }

    void Build()
    {
        SArena* arena = UI::GetArena();
        UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8.0f).Padding(16.0f));
        {
            const int total = HotReloadHelperValue() + HOT_RELOAD_TEST_DEFINE + HotReloadExtraValue();
            SChar summary[64];
            SStr_Format(summary, S("%s:%d"), SString_Cstr(AsciiToSString(arena, HOT_RELOAD_HEADER_TAG)), total);
            UI::Text(S("summary"), SString_FromCStr(arena, summary));

#if S_PLATFORM_WINDOWS
            char versionAscii[64] = "missing";
            char extraAscii[64] = "missing";
            HotReloadReadExeResources(versionAscii, extraAscii, sizeof(extraAscii));
            UI::Text(S("exe_version"), AsciiToSString(arena, versionAscii));
            UI::Text(S("exe_extra_rc"), AsciiToSString(arena, extraAscii));
#else
            UI::Text(S("exe_version"), SString_Literal(arena, S("n/a")));
            UI::Text(S("exe_extra_rc"), SString_Literal(arena, S("n/a")));
#endif

            UI::Icon(S("custom_icon"), Icons::InCatalog(Icons::FirstAppCatalog, 1));
            UI::Image(S("auto_image"), g->AutoImage, UI::ImageOptions{}.Width(UI::SizePixels(16)).Height(UI::SizePixels(16)));

            if (UI::Button(S("leak_arena"), SString_Literal(arena, S("Leak Arena"))).Activated()) g->LeakArena = true;
            if (UI::Button(S("dangling_call"), SString_Literal(arena, S("Dangling Call"))).Activated()) g->DanglingCall = true;
        }
        UI::EndContainer();
    }
}
