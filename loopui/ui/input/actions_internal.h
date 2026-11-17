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
        // Schedule a corrected save: something in the stored bindings was unusable, so the file
        // should be rewritten once initialization finishes.
        void (*RequestRepairSave)() = nullptr;
    };

    // A context owns its action catalog and binds it while current.
    struct State;
    State* Create(SArena* permanentArena, const PersistenceHooks& hooks);
    void Bind(State* state);

    // The current catalog's handles for the framework's own actions.
    Builtins::Handles& BuiltinHandles();

    // Serialization of the binding overrides. Signatures match Runtime::Settings::Section so
    // the owner can register them directly; the catalog does not do so itself.
    void LoadBindings(const Json::Value* section, void* userData);
    Json::Value SaveBindings(SArena* arena, void* userData);

    // Registers the framework's own actions. Runs before application registration so an app
    // shortcut that collides with a platform convention is rejected, rather than the platform
    // convention being displaced by whichever registered last.
    void RegisterBuiltins();

    void CompleteRegistration();

    void BeginFrame();

    bool Matches(const Binding& binding, ::Input::Key key, u16 modifiers, u16 consumedModifiers);

    ActionHandle Resolve(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    // Leave Global keys available to earlier frame stages.
    ActionHandle ResolveFrameAction(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    // Resolve eligible Global actions after earlier stages have consumed their keys.
    ActionHandle ResolveEligibleGlobal(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    // Any Global-scope binding for this chord, eligible this frame or not. Backs
    // Event::IsGlobalChord.
    ActionHandle ResolveAnyGlobal(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    bool IsCapturing();
    bool ApplyCapture(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase);

    // True when a surface capturing this mask must still let the action reach its normal owner.
    // Lives with the catalog so the rule is decided without an element tree.
    bool IsReservedCaptureAction(ActionHandle action, KeyboardCapture capture);

    void MarkFired(ActionHandle handle);
}
