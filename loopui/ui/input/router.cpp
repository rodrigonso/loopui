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

            evt->IsGlobalChord = !!ResolveAnyGlobal(evt->Key, evt->Modifiers, evt->ConsumedModifiers, ::Input::KeyPhase::Press);
        }

        if (captureChanged) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    void DispatchGlobal()
    {
        bool fired = false;

        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (!IsResolvableKeyEvent(*evt)) continue;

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
