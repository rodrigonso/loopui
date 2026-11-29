#include "loopui/pch.h"
#include "loopui/runtime/app.h"
#include "loopui/ui/components/text/text.h"
#include "hot_config.h"
#include "helper.h"

int HotReloadExtraValue();
#if S_PLATFORM_WINDOWS
bool HotReloadReadExeResources(char* versionOut, char* extraOut, unsigned int extraCap);
#endif

namespace App
{
    void Configure(Runtime::Config& config) { config.AppName = S("HotReloadApp"); }
    void Initialize(SArena*, SArena*, const SChar*) {}
    void Begin() {}
    void End() {}
    void Shutdown() {}

    static SString AsciiToSString(SArena* arena, const char* ascii)
    {
        u32 length = 0;
        while (ascii[length]) ++length;
        SChar buffer[128];
        const u32 written = SStr_FromUtf8(ascii, length, buffer, 128);
        buffer[written < 128 ? written : 127] = 0;
        return SString_FromCStr(arena, buffer);
    }

    void Build()
    {
        SArena* arena = UI::GetArena();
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
    }
}
