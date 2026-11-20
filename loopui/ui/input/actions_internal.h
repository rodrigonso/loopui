#pragma once
#include "loopui/ui/input/actions.h"
#include "loopui/ui/input/builtin_actions.h"

struct SArena;
namespace Json
{
    struct Value;
}

namespace UI::Input::Internal
{
    struct PersistenceHooks
    {
        void (*Save)() = nullptr;
        void (*RequestRepairSave)() = nullptr;
    };

    struct State;
    State* Create(SArena* permanentArena, const PersistenceHooks& hooks);
    void Bind(State* state);

    Builtins::Handles& BuiltinHandles();

    void LoadBindings(const Json::Value* section, void* userData);
    Json::Value SaveBindings(SArena* arena, void* userData);

    void RegisterBuiltins();

    void CompleteRegistration();

    void BeginFrame();

    bool Matches(const Binding& binding, ::Input::Key key, u16 modifiers, u16 consumedModifiers);

    ActionHandle Resolve(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    ActionHandle ResolveFrameAction(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    ActionHandle ResolveEligibleGlobal(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    ActionHandle ResolveAnyGlobal(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    bool IsCapturing();
    bool ApplyCapture(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    bool IsReservedCaptureAction(ActionHandle action, KeyboardCapture capture);

    void MarkFired(ActionHandle handle);
}
