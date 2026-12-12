#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "hot_config.h"

bool HotReloadReadExeResources(char* versionOut, char* extraOut, unsigned int extraCap)
{
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return false;

    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path, &handle);
    if (!size || size > 16384) return false;

    unsigned char buffer[16384];
    if (!GetFileVersionInfoW(path, 0, size, buffer)) return false;

    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoLen = 0;
    if (!VerQueryValueW(buffer, L"\\", reinterpret_cast<void**>(&info), &infoLen) || !info) return false;

    wsprintfA(versionOut, "%u.%u.%u.%u",
        HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
        HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS));

    return LoadStringA(GetModuleHandleW(nullptr), HOT_RELOAD_RC_STRING_ID, extraOut, static_cast<int>(extraCap)) > 0;
}
