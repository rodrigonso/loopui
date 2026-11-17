#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace AppResources
{
    enum class Error : u8
    {
        None,
        InvalidArgument,
        InvalidPath,
        NotFound,
        Empty,
        OpenFailed,
    };

    struct View
    {
        const byte* Data = nullptr;
        u64 Size = 0;
        void* BackendState = nullptr;
    };

    struct OpenResult
    {
        View Resource = {};
        AppResources::Error Error = AppResources::Error::None;

        bool Succeeded() const { return Error == AppResources::Error::None; }
    };

    OpenResult Open(const SChar* relativePath);
    void Close(View* resource);
}
