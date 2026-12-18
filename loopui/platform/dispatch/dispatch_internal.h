#pragma once

namespace Dispatch
{
    struct Target
    {
        void* User = nullptr;
        void (*Post)(void* user, void (*fn)(void*), void* data) = nullptr;
        void (*Signal)(void* user) = nullptr;

        void Call(void (*fn)(void*), void* data) const { Post(User, fn, data); }
        void Wake() const { if (Signal) Signal(User); }
    };
}
