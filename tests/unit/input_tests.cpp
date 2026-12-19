#include "tests/unit/support.h"
#include "loopui/runtime/event_queue_internal.h"
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"

namespace UnitTests
{
    namespace Queue = EventQueue;

    void Pointer_DuplicateMovesAndLeave_RespectTrackingTransitions()
    {
        SArena* arena = SArena_Create({ .Name = "pointer tracking" });
        u32 wakes = 0;
        auto onWake = [](void* user) { ++*(u32*)user; };
        Queue::Queue* queue = Queue::Create(arena, onWake, &wakes);

        Windowing::Internal::PointerTracker tracker = {};
        Queue::Event evt = {};

        Expect(tracker.PostMove(Queue::Sink(queue), 10, 20) && wakes == 1, "first pointer move posts and wakes once");
        Expect(Queue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::MouseMove && evt.Input.Position.X == 10 && evt.Input.Position.Y == 20,
            "first pointer move queues its coordinates");

        Expect(!tracker.PostMove(Queue::Sink(queue), 10, 20) && wakes == 1 && Queue::IsEmpty(queue),
            "same-coordinate pointer move is suppressed without waking");

        Expect(tracker.PostMove(Queue::Sink(queue), 11, 20) && wakes == 2 && Queue::Pop(queue, &evt) && evt.Input.Position.X == 11,
            "changed pointer coordinates post and wake");

        tracker.TrackingClientLeave = true;
        Expect(!tracker.PostLeave(Queue::Sink(queue), false, true) && !tracker.TrackingClientLeave && wakes == 2 && Queue::IsEmpty(queue),
            "leave while captured clears tracking without posting or waking");

        tracker.TrackingClientLeave = true;
        Expect(tracker.PostLeave(Queue::Sink(queue), false, false) && !tracker.TrackingClientLeave && wakes == 3,
            "first uncaptured leave posts outside and wakes once");
        Expect(Queue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::MouseMove
                && evt.Input.Position.X == Windowing::Internal::c_pointerOutside
                && evt.Input.Position.Y == Windowing::Internal::c_pointerOutside,
            "uncaptured leave queues c_pointerOutside");

        tracker.TrackingNonClientLeave = true;
        Expect(!tracker.PostLeave(Queue::Sink(queue), true, false) && !tracker.TrackingNonClientLeave && wakes == 3 && Queue::IsEmpty(queue),
            "duplicate leave while already outside clears tracking without posting or waking");

        Expect(tracker.PostMove(Queue::Sink(queue), 11, 20) && wakes == 4 && Queue::Pop(queue, &evt) && evt.Input.Position.X == 11,
            "re-entering at the prior coordinate after leave posts and wakes");

        tracker.Invalidate();
        Expect(tracker.PostMove(Queue::Sink(queue), 11, 20) && wakes == 5 && Queue::Pop(queue, &evt) && evt.Input.Position.X == 11,
            "invalidation (touch/DPI) lets the same coordinate post again");

        Queue::Destroy(queue);
        SArena_Release(arena);
    }

    static Input::Key TranslateKeypad(UINT virtualKey, u16 scanCode, bool extended)
    {
        return Input::Internal::TranslateKeyCode({ (u16)virtualKey, scanCode, extended });
    }

    void Keyboard_WindowsKeypad_PreservesPhysicalKeyIdentity()
    {
        Expect(TranslateKeypad(VK_NUMPAD4, 0x4B, false) == Input::Key::FromCode(Input::KeyCode::Numpad4), "NumLock on: keypad 4 is Numpad4");
        Expect(TranslateKeypad(VK_DECIMAL, 0x53, false) == Input::Key::FromCode(Input::KeyCode::NumpadDecimal), "NumLock on: keypad . is NumpadDecimal");
        Expect(TranslateKeypad(VK_LEFT, 0x4B, false) == Input::Keys::ArrowLeft, "NumLock off: keypad 4 is Left");
        Expect(TranslateKeypad(VK_HOME, 0x47, false) == Input::Keys::Home, "NumLock off: keypad 7 is Home");
        Expect(TranslateKeypad(VK_DELETE, 0x53, false) == Input::Keys::Delete, "NumLock off: keypad . is Delete");
        Expect(TranslateKeypad(VK_CLEAR, 0x4C, false) == Input::Key::FromCode(Input::KeyCode::Numpad5), "NumLock off: keypad 5 stays Numpad5");
        Expect(TranslateKeypad(VK_LEFT, 0x4B, true) == Input::Keys::ArrowLeft, "the dedicated Left key is Left");
        Expect(TranslateKeypad(VK_RETURN, 0x1C, true) == Input::Key::FromCode(Input::KeyCode::NumpadEnter), "keypad Enter is NumpadEnter");
    }
}
#elif S_PLATFORM_MACOS
#include "loopui/platform/input/macos/macos_input_internal.h"

namespace UnitTests
{
    void Scroll_AppKitDeltas_MatchNativeScrollOffsets()
    {
        using Input::GesturePhase;
        using Input::ScrollUnit;
        using Input::Internal::TranslateScrollDelta;

        const auto left = TranslateScrollDelta(40, 0, true, GesturePhase::Began);
        Expect(left.X == -40 && left.Y == 0 && left.Unit == ScrollUnit::Pixel && left.Phase == GesturePhase::Began,
            "positive AppKit X decreases the horizontal offset");
        const auto right = TranslateScrollDelta(-12.5, 0, true, GesturePhase::Changed);
        Expect(right.X == 12.5f && right.Y == 0, "negative AppKit X increases the offset without rounding");
        const auto vertical = TranslateScrollDelta(0, 40, true, GesturePhase::Changed);
        Expect(vertical.X == 0 && vertical.Y == -40, "vertical scrolling changes only the vertical offset");
        const auto diagonal = TranslateScrollDelta(40, -15, true, GesturePhase::Momentum);
        Expect(diagonal.X == -40 && diagonal.Y == 15 && diagonal.Unit == ScrollUnit::Pixel && diagonal.Phase == GesturePhase::Momentum,
            "diagonal momentum preserves both axes and the gesture phase");
        const auto wheel = TranslateScrollDelta(1, 0, false);
        Expect(wheel.X == -1 && wheel.Y == 0 && wheel.Unit == ScrollUnit::Line && wheel.Phase == GesturePhase::None,
            "horizontal wheel input uses the same direction in lines");
    }
}
#endif
