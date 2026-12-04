#pragma once
#include "loopui/ui/input/actions.h"

struct SArena;
namespace Json { struct Value; }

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

    void LoadBindings(const Json::Value* section, void* userData);
    Json::Value SaveBindings(SArena* arena, void* userData);

    void RegisterBuiltins();
    void CompleteRegistration();
    void BeginFrame();

    ActionHandle ResolveAction(::Input::Key key, u16 modifiers, ::Input::KeyPhase phase);
    bool IsCapturing();
    bool ApplyCapture(::Input::Key key, u16 modifiers, ::Input::KeyPhase phase);
}
