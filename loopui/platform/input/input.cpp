#include "loopui/pch_platform.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/input/sink_internal.h"

namespace Input
{
    bool IsTextKey(Key key, u16 modifiers)
    {
        if ((modifiers & ~Modifier::Shift) != 0) return false;
        return key.IsCharacter() || Internal::KeyCodeCharacter(key.AsKeyCode()) != 0;
    }

    bool Sink::PointerMove(i32 x, i32 y, bool wake) const
    {
        return Send({ .Kind = Input::EventKind::MouseMove, .Position = { x, y } }, wake);
    }

    void Sink::PointerButton(Input::PointerButton button, bool isDown, u16 modifiers) const
    {
        Send({
            .Kind = isDown ? Input::EventKind::PointerDown : Input::EventKind::PointerUp,
            .Modifiers = modifiers,
            .PointerButton = button,
        });
    }

    void Sink::Scroll(const Input::ScrollDelta& delta, u16 modifiers) const
    {
        Send(Input::Internal::ScrollEvent(delta, modifiers));
    }

    void Sink::Magnify(const Input::MagnifyDelta& delta, u16 modifiers) const
    {
        Send(Input::Internal::MagnifyEvent(delta, modifiers));
    }

    void Sink::Touch(Input::EventKind kind, u32 touchId, i32 x, i32 y, u16 modifiers) const
    {
        Send({
            .Kind = kind,
            .Modifiers = modifiers,
            .Position = { x, y },
            .TouchId = touchId,
        });
    }

    void Sink::Key(Input::Key key, Input::KeyPhase phase, u16 modifiers) const
    {
        Send(Input::Internal::KeyEvent(key, phase, modifiers));
    }

    void Sink::Text(u32 codePoint) const
    {
        if (!Input::IsUnicodeScalar(codePoint)) return;
        Send(Input::Internal::TextEvent(codePoint));
    }

    void Sink::InputReset() const { Send({ .Kind = Input::EventKind::InputReset }); }

    bool Sink::DropEnter(i32 x, i32 y, const Input::DropSummary& summary) const
    {
        return Send({
            .Kind = Input::EventKind::DropEnter,
            .Position = { x, y },
            .DropSummary = summary,
        });
    }

    bool Sink::DropMove(i32 x, i32 y) const
    {
        return Send({ .Kind = Input::EventKind::DropMove, .Position = { x, y } });
    }

    bool Sink::DropLeave() const { return Send({ .Kind = Input::EventKind::DropLeave }); }

    bool Sink::Drop(i32 x, i32 y, Input::DropPayload* payload) const
    {
        return Send({
            .Kind = Input::EventKind::Drop,
            .Position = { x, y },
            .DropSummary = Input::Internal::Drop::Summarize(payload),
            .DropPayload = payload,
        });
    }
}
