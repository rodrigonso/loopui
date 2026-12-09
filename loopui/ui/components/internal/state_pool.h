#pragma once
#include "loopui/ui/ui_internal.h"
#include <new>

namespace UI::Internal
{
    template <typename T, void (*DestroyFn)(T*) = nullptr>
    class StatePool
    {
    public:
        explicit constexpr StatePool(const char* name)
            : m_desc{ name, (u32)sizeof(T), (u32)alignof(T), &Destroy }
        {}

        T* Alloc()
        {
            void* slot = AllocState(m_desc);
            return new (slot) T{};
        }

        void Free(T* state) { FreeState(m_desc, state); }

    private:
        static void Destroy(void* ptr)
        {
            T* state = static_cast<T*>(ptr);
            if constexpr (DestroyFn != nullptr) DestroyFn(state);
            state->~T();
        }

        StatePoolDesc m_desc;
    };
}
