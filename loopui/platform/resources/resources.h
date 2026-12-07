#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Resources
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
        const u8* Data = nullptr;
        u64 Size = 0;
        void* BackendState = nullptr;
    };

    struct OpenResult
    {
        View Resource = {};
        Resources::Error Error = Resources::Error::None;

        bool Succeeded() const { return Error == Resources::Error::None; }
    };

    OpenResult Open(const SChar* relativePath);
    void Close(View* resource);
}
