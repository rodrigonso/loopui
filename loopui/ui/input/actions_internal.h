#pragma once
#include "loopui/ui/input/actions.h"

struct SArena;
namespace Json { struct Value; }

namespace UI::Input::Internal
{
    struct Hooks
    {
        void (*Save)() = nullptr;
        void (*RequestRepairSave)() = nullptr;
        bool (*ConsumeActionEvent)(ActionHandle handle) = nullptr;
    };

    struct State;
    State* Create(SArena* permanentArena, const Hooks& hooks);
    void Bind(State* state);

    void LoadBindings(const Json::Value* section, void* userData);
    Json::Value SaveBindings(SArena* arena, void* userData);

    struct Command
    {
        NavigateInfo Navigate = {};
        EditInfo Edit = {};
        bool IsEditing() const { return Navigate.Valid || Edit.Valid; }
    };
    Command GetCommand(ActionHandle handle);
    void RegisterBuiltins();
    void CompleteRegistration();
    void BeginFrame();

    ActionHandle ResolveAction(::Input::Key key, u16 modifiers, ::Input::KeyPhase phase);
    bool CaptureEvent(const ::Input::Event& event);
}
