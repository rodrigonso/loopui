#include "loopui/pch.h"
#include "loopui/ui/input/router.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/ui.h"
#include "loopui/runtime/runtime.h"

namespace UI::Input::Internal
{
    namespace
    {
        bool IsResolvableKeyEvent(const Event& event)
        {
            return event.Kind == EventKind::Key && event.KeyPhase != ::Input::KeyPhase::Release && ::Input::IsValidKey(event.Key);
        }

        void ResolveAsAction(Event* event, ActionHandle handle)
        {
            event->Kind = EventKind::Action;
            event->Action = handle;
            event->ActionScope = GetScope(handle);
            event->Semantics = GetSemantics(handle);
            event->Key = {};
            event->IsText = false;
            event->IsGlobalChord = false;
        }
    }

    void ResolveEvents()
    {
        bool captureChanged = false;

        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (!IsResolvableKeyEvent(*evt)) continue;

            // Rebinding capture takes the chord ahead of the catalog, so the key being bound
            // cannot also fire whatever it is currently bound to.
            if (IsCapturing())
            {
                if (ApplyCapture(evt->Key, evt->Modifiers, evt->ConsumedModifiers, evt->KeyPhase))
                {
                    ConsumeEvent(evt);
                    captureChanged = true;
                }
                continue;
            }

            const ActionHandle handle = ResolveFrameAction(evt->Key, evt->Modifiers, evt->ConsumedModifiers, evt->KeyPhase);
            if (handle)
            {
                ResolveAsAction(evt, handle);
                continue;
            }

            // Global chords stay raw for DispatchGlobal, but record that they are spoken for.
            // Matched as a press so a held hotkey does not leak its repeats to a capture
            // surface, and ignoring eligibility keeps chord ownership from depending on the
            // build order in which Use() happens to be declared.
            evt->IsGlobalChord = !!ResolveAnyGlobal(evt->Key, evt->Modifiers, evt->ConsumedModifiers, ::Input::KeyPhase::Press);
        }

        if (captureChanged) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    void DispatchGlobal()
    {
        bool fired = false;

        // Global actions match here, at the end of the frame, against the key events nothing
        // else claimed. Matching them earlier would rewrite the event and strip its key, which
        // would break editors and navigation even in frames where no global action is eligible.
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (!IsResolvableKeyEvent(*evt)) continue;

            // Eligibility is declared by Use() during the build. An action the frame never
            // reached simply cannot fire, which is what keeps shortcuts scoped to context.
            const ActionHandle handle = ResolveEligibleGlobal(evt->Key, evt->Modifiers, evt->ConsumedModifiers, evt->KeyPhase);
            if (!handle) continue;

            ResolveAsAction(evt, handle);

            MarkFired(handle);
            ConsumeEvent(evt);
            fired = true;
        }

        if (fired) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }
}
