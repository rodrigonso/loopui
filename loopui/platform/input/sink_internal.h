#pragma once
#include "loopui/platform/input/input.h"
#include "loopui/platform/dispatch/dispatch_internal.h"

namespace Input
{
    struct Sink
    {
        Dispatch::Target Target = {};
        bool (*Post)(void* user, const Event& event, bool wake) = nullptr;

        explicit operator bool() const { return Post != nullptr; }
        bool Send(const Event& event, bool wake = true) const { return Post(Target.User, event, wake); }
        bool PointerMove(i32 x, i32 y, bool wake = true) const;
        void PointerButton(Input::PointerButton button, bool isDown, u16 modifiers) const;
        void Scroll(const Input::ScrollDelta& delta, u16 modifiers) const;
        void Magnify(const Input::MagnifyDelta& delta, u16 modifiers) const;
        void Touch(Input::EventKind kind, u32 touchId, i32 x, i32 y, u16 modifiers) const;
        void Key(Input::Key key, Input::KeyPhase phase, u16 modifiers) const;
        void Text(u32 codePoint) const;
        void InputReset() const;

        bool DropEnter(i32 x, i32 y, const Input::DropSummary& summary) const;
        bool DropMove(i32 x, i32 y) const;
        bool DropLeave() const;
        bool Drop(i32 x, i32 y, Input::DropPayload* payload) const;
    };
}
