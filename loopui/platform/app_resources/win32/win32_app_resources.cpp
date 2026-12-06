#include "loopui/pch_platform.h"
#include "loopui/platform/app_resources/app_resources_internal.h"
#include "loopui/platform/app_resources/win32/win32_app_resources_internal.h"
#include "loopui/win32.h"

namespace AppResources::Internal
{
    namespace
    {
        WindowsResourceResolverFn g_windowsResourceResolver = nullptr;
    }

    void RegisterWindowsResourceResolver(WindowsResourceResolverFn resolver)
    {
        g_windowsResourceResolver = resolver;
    }

    Error OpenCanonical(const SChar* relativePath, View* outResource)
    {
        if (!outResource) return Error::InvalidArgument;
        *outResource = {};

        HMODULE module = ::GetModuleHandleW(nullptr);
        if (!module) return Error::OpenFailed;

        u16 resourceId = g_windowsResourceResolver ? g_windowsResourceResolver(relativePath) : 0;
        if (resourceId == 0) return Error::NotFound;

        HRSRC resource = ::FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
        if (!resource)
        {
            DWORD error = ::GetLastError();
            return error == ERROR_RESOURCE_TYPE_NOT_FOUND || error == ERROR_RESOURCE_NAME_NOT_FOUND
                           || error == ERROR_RESOURCE_LANG_NOT_FOUND
                       ? Error::NotFound
                       : Error::OpenFailed;
        }

        DWORD size = ::SizeofResource(module, resource);
        if (size == 0) return Error::Empty;

        HGLOBAL loaded = ::LoadResource(module, resource);
        const byte* data = loaded ? (const byte*)::LockResource(loaded) : nullptr;
        if (!data) return Error::OpenFailed;

        outResource->Data = data;
        outResource->Size = size;
        return Error::None;
    }

    void CloseBackend(View*)
    {
    }
}
