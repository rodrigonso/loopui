#include "loopui/pch.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/core/json.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/runtime/runtime.h"

namespace UI::Input
{
    namespace
    {
        struct PendingOverride
        {
            const SChar* Id = nullptr;
            SArray<::Input::KeyChord> Bindings = {};
            bool Malformed = false;
        };

        struct Action
        {
            const SChar* Id = nullptr;
            const SChar* Label = nullptr;
            const SChar* Description = nullptr;
            Binding* Defaults = nullptr;
            u32 DefaultCount = 0;
            SArray<Binding> Bindings = {};
            ActionScope Scope = ActionScope::Global;
            ActionSemantics Semantics = {};
            RepeatPolicy Repeat = RepeatPolicy::InitialPressOnly;
            KeyboardReservation Reservation = KeyboardReservation::Always;

            u32 LastUseFrame = 0;
            // Presses dispatch has seen but Use hasn't reported yet: one is reported a frame, starting
            // on PendingFrame, so presses within one frame aren't merged.
            u32 PendingFires = 0;
            u32 PendingFrame = 0;
            u32 FiringFrame = 0;
            bool Locked = false;
            bool Enabled = false;
            bool HasOverride = false;
        };

    }

    struct Internal::State
    {
        SArena* Arena = nullptr;
        SArray<Action> Actions = {};
        SArray<PendingOverride> PendingOverrides = {};
        PersistenceHooks Persistence = {};
        Builtins::Handles Builtins = {};
        u32 CurrentFrame = 0;
        bool CatalogClosed = false;

        CaptureResult Capture = {};
        u32 CaptureSlot = CaptureOptions::AllBindings;
    };

    namespace
    {
        Internal::State* g_state = nullptr;

        void PersistNow()
        {
            if (g_state->Persistence.Save) g_state->Persistence.Save();
        }

        void RequestRepairSave()
        {
            if (g_state->Persistence.RequestRepairSave) g_state->Persistence.RequestRepairSave();
        }

        bool operator==(const Binding& a, const Binding& b)
        {
            return a.Chord == b.Chord && a.OptionalModifiers == b.OptionalModifiers && a.ForbiddenModifiers == b.ForbiddenModifiers;
        }

        const SChar* CopyString(const SChar* value)
        {
            if (!value) return nullptr;
            const u32 length = (u32)SStr_Length(value);
            SChar* copy = (SChar*)SArena_Alloc(g_state->Arena, ((u64)length + 1) * sizeof(SChar), alignof(SChar));
            SStr_CopyRaw(copy, value, length);
            copy[length] = 0;
            return copy;
        }

        ActionHandle MakeHandle(u32 index) { return { index + 1 }; }

        Action* GetAction(ActionHandle handle)
        {
            if (!g_state || handle.Value == 0) return nullptr;
            const u32 index = handle.Value - 1;
            if (index >= g_state->Actions.Count) return nullptr;
            return &g_state->Actions.Data[index];
        }

        Action* FindActionById(const SChar* id)
        {
            if (!g_state || !id) return nullptr;
            for (u32 i = 0; i < g_state->Actions.Count; i++)
            {
                Action& action = g_state->Actions.Data[i];
                if (SStr_Compare(action.Id, id) == 0) return &action;
            }
            return nullptr;
        }

        KeyboardReservation DefaultReservation(ActionScope scope, Semantic semantic)
        {
            if (scope != ActionScope::ActiveElement) return KeyboardReservation::Always;
            if (semantic == Semantic::Cancel) return KeyboardReservation::Cancel;
            if (semantic == Semantic::Accept) return KeyboardReservation::Activate;
            return KeyboardReservation::None;
        }

        bool IsModifierKey(::Input::Key key)
        {
            switch (key.AsKeyCode())
            {
            case ::Input::KeyCode::ShiftLeft:
            case ::Input::KeyCode::ShiftRight:
            case ::Input::KeyCode::ControlLeft:
            case ::Input::KeyCode::ControlRight:
            case ::Input::KeyCode::AltLeft:
            case ::Input::KeyCode::AltRight:
            case ::Input::KeyCode::SuperLeft:
            case ::Input::KeyCode::SuperRight:
                return true;
            default:
                return false;
            }
        }

        bool IsUppercaseCharacter(::Input::Key key)
        {
            return key.IsCharacter() && ::Input::Internal::LowercaseCharacter(key.AsCharacter()) != key.AsCharacter();
        }

        bool IsValidChord(::Input::KeyChord chord)
        {
            constexpr u16 c_knownModifiers = ::Input::Modifier::Shift | ::Input::Modifier::Control | ::Input::Modifier::Alt
                                             | ::Input::Modifier::Super | ::Input::Modifier::Primary;
            const u16 primaryMask = ::Input::GetPrimaryModifier();
            const bool duplicatesPrimary =
                (chord.Modifiers & ::Input::Modifier::Primary)
                && (((primaryMask & ::Input::Modifier::Control) && (chord.Modifiers & ::Input::Modifier::Control))
                    || ((primaryMask & ::Input::Modifier::Super) && (chord.Modifiers & ::Input::Modifier::Super)));
            return ::Input::IsValidKey(chord.Key) && !IsModifierKey(chord.Key) && !IsUppercaseCharacter(chord.Key)
                   && (chord.Modifiers & ~c_knownModifiers) == 0 && !duplicatesPrimary;
        }

        bool IsValidBinding(const Binding& binding) { return IsValidChord(binding.Chord); }

        bool HasDuplicateBindings(const Binding* bindings, u32 count)
        {
            for (u32 i = 0; i < count; i++)
            {
                for (u32 j = i + 1; j < count; j++)
                {
                    if (bindings[i].Chord == bindings[j].Chord) return true;
                }
            }
            return false;
        }

        bool BindingListsEqual(const Binding* first, u32 firstCount, const Binding* second, u32 secondCount)
        {
            if (firstCount != secondCount) return false;
            for (u32 i = 0; i < firstCount; i++)
            {
                if (!(first[i] == second[i])) return false;
            }
            return true;
        }

        void ReplaceBindings(Action& action, const Binding* bindings, u32 bindingCount)
        {
            SArray_Clear(&action.Bindings);
            SArray_Reserve(&action.Bindings, max(1u, bindingCount));
            for (u32 i = 0; i < bindingCount; i++)
            {
                SArray_Push(&action.Bindings, bindings[i]);
            }
            action.HasOverride = !BindingListsEqual(action.Bindings.Data, action.Bindings.Count, action.Defaults, action.DefaultCount);
        }

        u16 ExpandPrimary(u16 portableModifiers)
        {
            if (!(portableModifiers & ::Input::Modifier::Primary)) return portableModifiers;
            const u16 physicalPrimary = ::Input::GetPrimaryModifier();
            return (u16)((portableModifiers & ~::Input::Modifier::Primary) | physicalPrimary);
        }

        u16 CollapsePrimary(u16 physicalModifiers)
        {
            const u16 primaryMask = ::Input::GetPrimaryModifier();
            if (primaryMask == 0 || (physicalModifiers & primaryMask) != primaryMask)
            {
                return physicalModifiers;
            }
            return (u16)((physicalModifiers & ~primaryMask) | ::Input::Modifier::Primary);
        }

        bool ChordsCollide(const Binding& a, const Binding& b)
        {
            return a.Chord.Key == b.Chord.Key && ExpandPrimary(a.Chord.Modifiers) == ExpandPrimary(b.Chord.Modifiers);
        }

        bool BindingsOverlap(const Binding& a, const Binding& b)
        {
            if (a.Chord.Key != b.Chord.Key) return false;

            const u16 requiredA = ExpandPrimary(a.Chord.Modifiers);
            const u16 requiredB = ExpandPrimary(b.Chord.Modifiers);
            const u16 candidate = (u16)(requiredA | requiredB);

            if (candidate & a.ForbiddenModifiers) return false;
            if (candidate & b.ForbiddenModifiers) return false;

            const u16 allowedA = (u16)(requiredA | ExpandPrimary(a.OptionalModifiers));
            const u16 allowedB = (u16)(requiredB | ExpandPrimary(b.OptionalModifiers));
            return (candidate & ~allowedA) == 0 && (candidate & ~allowedB) == 0;
        }

        bool Collides(const Binding& candidate, bool candidateLocked, const Binding& existing, bool existingLocked)
        {
            return (candidateLocked && existingLocked) ? ChordsCollide(candidate, existing) : BindingsOverlap(candidate, existing);
        }

        u32 PopCount16(u16 value)
        {
            u32 count = 0;
            while (value)
            {
                value &= (u16)(value - 1);
                count++;
            }
            return count;
        }

        BindingChangeResult ValidateChange(const Action& target, const Binding* bindings, u32 bindingCount)
        {
            for (u32 i = 0; i < bindingCount; i++)
            {
                if (!IsValidBinding(bindings[i]))
                {
                    return { BindingChangeStatus::InvalidBinding };
                }
            }
            if (HasDuplicateBindings(bindings, bindingCount))
            {
                return { BindingChangeStatus::DuplicateBinding };
            }

            for (u32 actionIndex = 0; actionIndex < g_state->Actions.Count; actionIndex++)
            {
                const Action& existing = g_state->Actions.Data[actionIndex];
                if (&existing == &target) continue;

                for (u32 i = 0; i < bindingCount; i++)
                {
                    for (u32 j = 0; j < existing.Bindings.Count; j++)
                    {
                        if (!Collides(bindings[i], target.Locked, existing.Bindings.Data[j], existing.Locked))
                        {
                            continue;
                        }
                        BindingChangeResult result = {};
                        result.Status = BindingChangeStatus::Conflict;
                        result.Conflict.ExistingHandle = MakeHandle(actionIndex);
                        result.Conflict.ExistingActionId = existing.Id;
                        result.Conflict.Chord = bindings[i].Chord;
                        return result;
                    }
                }
            }
            return { BindingChangeStatus::Applied };
        }

        const Action* DefaultsConflict(const Binding* bindings, u32 bindingCount, bool locked, u32* outBinding)
        {
            for (u32 actionIndex = 0; actionIndex < g_state->Actions.Count; actionIndex++)
            {
                const Action& existing = g_state->Actions.Data[actionIndex];
                for (u32 i = 0; i < bindingCount; i++)
                {
                    for (u32 j = 0; j < existing.DefaultCount; j++)
                    {
                        if (Collides(bindings[i], locked, existing.Defaults[j], existing.Locked))
                        {
                            *outBinding = i;
                            return &existing;
                        }
                    }
                }
            }
            return nullptr;
        }

        const SChar* ModifierStableName(u16 modifier)
        {
            switch (modifier)
            {
            case ::Input::Modifier::Shift:
                return S("shift");
            case ::Input::Modifier::Control:
                return S("control");
            case ::Input::Modifier::Alt:
                return S("alt");
            case ::Input::Modifier::Super:
                return S("super");
            case ::Input::Modifier::Primary:
                return S("primary");
            default:
                return nullptr;
            }
        }

        constexpr u16 c_chordModifiers[] = {
            ::Input::Modifier::Primary,
            ::Input::Modifier::Control,
            ::Input::Modifier::Alt,
            ::Input::Modifier::Shift,
            ::Input::Modifier::Super,
        };

        void DescribeChord(::Input::KeyChord chord, SChar* out, u32 capacity)
        {
            out[0] = 0;
            for (u16 modifier : c_chordModifiers)
            {
                if (!(chord.Modifiers & modifier)) continue;
                SStr_Append(out, capacity, ModifierStableName(modifier));
                SStr_Append(out, capacity, S("+"));
            }
            if (chord.Key.IsCharacter())
            {
                SChar text[3] = {};
                SChar_EncodeUtf16(chord.Key.AsCharacter(), text);
                SStr_Append(out, capacity, text);
            }
            else
            {
                SStr_Append(out, capacity, ::Input::GetKeyCodeStableName(chord.Key.AsKeyCode()));
            }
        }

        [[noreturn]] void FailRegistration(const SChar* id, const SChar* problem, const ::Input::KeyChord* chord = nullptr,
            const SChar* otherAction = nullptr)
        {
            static SChar s_message[384];
            SStr_Format(s_message, S("RegisterAction '%s': %s"), id && id[0] ? id : S("(no id)"), problem);
            if (chord)
            {
                SChar described[64];
                DescribeChord(*chord, described, 64);
                SStr_Append(s_message, S(": "));
                SStr_Append(s_message, described);
            }
            if (otherAction)
            {
                SStr_Append(s_message, S(" is already bound to '"));
                SStr_Append(s_message, otherAction);
                SStr_Append(s_message, S("'"));
            }
            S_FAIL(s_message);
        }

        bool ParseModifier(const SChar* name, u16* outModifier)
        {
            constexpr u16 c_modifiers[] = {
                ::Input::Modifier::Shift,
                ::Input::Modifier::Control,
                ::Input::Modifier::Alt,
                ::Input::Modifier::Super,
                ::Input::Modifier::Primary,
            };
            for (u16 modifier : c_modifiers)
            {
                if (SStr_Compare(name, ModifierStableName(modifier)) == 0)
                {
                    *outModifier = modifier;
                    return true;
                }
            }
            return false;
        }

        bool ParseCharacter(const Json::Value* value, u32* outScalar)
        {
            if (!value || !Json::IsString(value) || !outScalar) return false;
            const SChar* text = Json::AsString(value);
            const u32 length = value->StringValue.Length;
            if (length == 1 && !SChar_IsHighSurrogate(text[0]) && !SChar_IsLowSurrogate(text[0]))
            {
                *outScalar = text[0];
                return ::Input::IsUnicodeScalar(*outScalar);
            }
            if (length == 2 && SChar_IsHighSurrogate(text[0]) && SChar_IsLowSurrogate(text[1]))
            {
                *outScalar = SChar_DecodeSurrogatePair(text[0], text[1]);
                return true;
            }
            return false;
        }

        bool ParseBinding(const Json::Value* value, ::Input::KeyChord* out)
        {
            if (!value || !Json::IsObject(value) || !out) return false;

            ::Input::Key key = {};
            if (const Json::Value* character = Json::Get(value, S("character")))
            {
                u32 scalar = 0;
                if (!ParseCharacter(character, &scalar)) return false;
                key = ::Input::Key::Character(scalar);
            }
            else if (const Json::Value* code = Json::Get(value, S("code")); code && Json::IsString(code))
            {
                ::Input::KeyCode parsed = ::Input::KeyCode::None;
                if (!::Input::ParseKeyCodeStableName(Json::AsString(code), &parsed)) return false;
                key = ::Input::Key::FromCode(parsed);
            }
            else
            {
                return false;
            }

            u16 modifiers = 0;
            if (const Json::Value* array = Json::Get(value, S("modifiers")))
            {
                if (!Json::IsArray(array)) return false;
                for (u32 i = 0; i < array->ArrayValue.Count; i++)
                {
                    const Json::Value& item = array->ArrayValue.Items[i];
                    if (!Json::IsString(&item)) return false;
                    u16 modifier = 0;
                    if (!ParseModifier(Json::AsString(&item), &modifier)) return false;
                    if (modifiers & modifier) return false;
                    modifiers |= modifier;
                }
            }

            *out = { key, modifiers };
            return IsValidChord(*out);
        }

        Json::Value SaveBinding(SArena* arena, ::Input::KeyChord binding)
        {
            Json::Value result = Json::MakeObject(arena, 2);
            if (binding.Key.IsCharacter())
            {
                SChar text[3] = {};
                SChar_EncodeUtf16(binding.Key.AsCharacter(), text);
                Json::ObjectSet(arena, &result, S("character"), Json::MakeString(arena, text));
            }
            else
            {
                Json::ObjectSet(arena, &result, S("code"), Json::MakeString(arena, ::Input::GetKeyCodeStableName(binding.Key.AsKeyCode())));
            }

            Json::Value modifiers = Json::MakeArray(arena, 5);
            constexpr u16 c_modifiers[] = {
                ::Input::Modifier::Primary,
                ::Input::Modifier::Control,
                ::Input::Modifier::Alt,
                ::Input::Modifier::Shift,
                ::Input::Modifier::Super,
            };
            for (u16 modifier : c_modifiers)
            {
                if (!(binding.Modifiers & modifier)) continue;
                Json::ArrayPush(arena, &modifiers, Json::MakeString(arena, ModifierStableName(modifier)));
            }
            Json::ObjectSet(arena, &result, S("modifiers"), modifiers);
            return result;
        }

        PendingOverride* FindPending(const SChar* id)
        {
            for (u32 i = 0; i < g_state->PendingOverrides.Count; i++)
            {
                PendingOverride& pending = g_state->PendingOverrides.Data[i];
                if (SStr_Compare(pending.Id, id) == 0) return &pending;
            }
            return nullptr;
        }

        // The section maps each rebound action's id to its chords: { "notes.save": [ { "character": "s", ... } ] }.
        void LoadSettings(const Json::Value* section, void*)
        {
            if (!section) return;
            if (!Json::IsObject(section))
            {
                Log::Error(S("Input: invalid hotkeys section; using defaults"));
                RequestRepairSave();
                return;
            }
            const Json::Value* bindings = section;

            for (u32 memberIndex = 0; memberIndex < bindings->ObjectValue.Count; memberIndex++)
            {
                const Json::Member& member = bindings->ObjectValue.Members[memberIndex];
                PendingOverride pending = {};
                pending.Id = CopyString(member.Key);
                pending.Bindings = SArray_Make<::Input::KeyChord>(g_state->Arena, 2);

                if (!Json::IsArray(&member.Value))
                {
                    pending.Malformed = true;
                }
                else
                {
                    for (u32 i = 0; i < member.Value.ArrayValue.Count; i++)
                    {
                        ::Input::KeyChord binding = {};
                        if (!ParseBinding(&member.Value.ArrayValue.Items[i], &binding))
                        {
                            pending.Malformed = true;
                            break;
                        }
                        SArray_Push(&pending.Bindings, binding);
                    }
                    for (u32 i = 0; i < pending.Bindings.Count && !pending.Malformed; i++)
                    {
                        for (u32 j = i + 1; j < pending.Bindings.Count; j++)
                        {
                            if (pending.Bindings.Data[i] == pending.Bindings.Data[j])
                            {
                                pending.Malformed = true;
                                break;
                            }
                        }
                    }
                }
                if (pending.Malformed)
                {
                    RequestRepairSave();
                }
                SArray_Push(&g_state->PendingOverrides, pending);
            }
        }

        Json::Value SaveSettings(SArena* arena, void*)
        {
            u32 overrideCount = g_state->PendingOverrides.Count;
            for (u32 i = 0; i < g_state->Actions.Count; i++)
            {
                if (g_state->Actions.Data[i].HasOverride) overrideCount++;
            }

            Json::Value bindings = Json::MakeObject(arena, overrideCount);

            // Until registration closes, a saved rebind may belong to an action the app hasn't
            // registered yet, so it is kept; after that, one nothing registered is dropped.
            for (u32 i = 0; !g_state->CatalogClosed && i < g_state->PendingOverrides.Count; i++)
            {
                const PendingOverride& pending = g_state->PendingOverrides.Data[i];
                if (pending.Malformed || FindActionById(pending.Id)) continue;
                Json::Value list = Json::MakeArray(arena, max(1u, pending.Bindings.Count));
                for (u32 b = 0; b < pending.Bindings.Count; b++)
                {
                    Json::ArrayPush(arena, &list, SaveBinding(arena, pending.Bindings.Data[b]));
                }
                Json::ObjectSet(arena, &bindings, pending.Id, list);
            }

            for (u32 i = 0; i < g_state->Actions.Count; i++)
            {
                const Action& action = g_state->Actions.Data[i];
                if (!action.HasOverride) continue;
                Json::Value list = Json::MakeArray(arena, max(1u, action.Bindings.Count));
                for (u32 b = 0; b < action.Bindings.Count; b++)
                {
                    Json::ArrayPush(arena, &list, SaveBinding(arena, action.Bindings.Data[b].Chord));
                }
                Json::ObjectSet(arena, &bindings, action.Id, list);
            }

            return bindings;
        }

        // Applies the saved bindings for a newly registered action. False when there are none to
        // apply, or they can't be: saved data never stops the app, it falls back to the defaults.
        bool ApplyPendingOverride(Action& action)
        {
            PendingOverride* pending = FindPending(action.Id);
            if (!pending) return false;

            if (action.Locked)
            {
                Log::Error(S("Input: '%s' cannot be rebound; discarding persisted override"), action.Id);
                RequestRepairSave();
                return false;
            }

            if (pending->Malformed)
            {
                Log::Error(S("Input: discarded malformed bindings for '%s'"), action.Id);
                RequestRepairSave();
                return false;
            }

            SArray<Binding> converted = SArray_Make<Binding>(g_state->Arena, max(1u, pending->Bindings.Count));
            for (u32 i = 0; i < pending->Bindings.Count; i++)
            {
                SArray_Push(&converted, Binding{ pending->Bindings.Data[i] });
            }

            BindingChangeResult result = ValidateChange(action, converted.Data, converted.Count);
            if (!result.Applied())
            {
                Log::Error(S("Input: override for '%s' conflicts with '%s'; using defaults"), action.Id, result.Conflict.ExistingActionId);
                RequestRepairSave();
                return false;
            }
            ReplaceBindings(action, converted.Data, converted.Count);
            return true;
        }

        // Gives a newly registered action its defaults, less any another action holds. Defaults never
        // clash with each other (RegisterAction checks), so what holds one is a user's rebind, and the
        // user's choice wins. The action isn't marked as overridden, so the default returns at the next
        // launch once nothing holds it.
        void ApplyDefaults(Action& action)
        {
            SArray<Binding> kept = SArray_Make<Binding>(g_state->Arena, max(1u, action.DefaultCount));
            for (u32 i = 0; i < action.DefaultCount; i++)
            {
                const BindingChangeResult result = ValidateChange(action, &action.Defaults[i], 1);
                if (result.Applied())
                {
                    SArray_Push(&kept, action.Defaults[i]);
                    continue;
                }
                SChar described[64];
                DescribeChord(action.Defaults[i].Chord, described, 64);
                Log::Warn(S("Input: '%s' leaves its default %s unbound; '%s' was rebound to it"), action.Id, described,
                    result.Conflict.ExistingActionId);
            }
            ReplaceBindings(action, kept.Data, kept.Count);
            action.HasOverride = false;
        }

        constexpr u32 c_maxBindings = 8;

        BindingChangeResult ApplyBindings(Action* action, const Binding* bindings, u32 count)
        {
            BindingChangeResult result = ValidateChange(*action, bindings, count);
            if (!result.Applied()) return result;

            ReplaceBindings(*action, bindings, count);
            PersistNow();
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            return result;
        }

        BindingChangeResult ApplyChords(ActionHandle handle, ChordView bindings)
        {
            Action* action = GetAction(handle);
            if (!action) return { BindingChangeStatus::UnknownAction };
            if (action->Locked) return { BindingChangeStatus::Locked };
            if ((bindings.Count > 0 && !bindings.Items) || bindings.Count > c_maxBindings)
            {
                return { BindingChangeStatus::InvalidBinding };
            }

            Binding converted[c_maxBindings] = {};
            for (u32 i = 0; i < bindings.Count; i++)
            {
                converted[i] = Binding{ bindings.Items[i] };
            }
            return ApplyBindings(action, converted, bindings.Count);
        }

        // Puts a captured chord in the slot the capture asked for, keeping the action's other bindings.
        BindingChangeResult ApplyCapturedChord(ActionHandle handle, u32 slot, ::Input::KeyChord chord)
        {
            Action* action = GetAction(handle);
            if (!action || slot == CaptureOptions::AllBindings) return SetBinding(handle, chord);
            if (action->Locked) return { BindingChangeStatus::Locked };

            Binding bindings[c_maxBindings] = {};
            u32 count = min(action->Bindings.Count, c_maxBindings);
            for (u32 i = 0; i < count; i++) bindings[i] = action->Bindings.Data[i];
            if (slot < count) bindings[slot] = Binding{ chord };
            else if (count < c_maxBindings) bindings[count++] = Binding{ chord };
            else return { BindingChangeStatus::InvalidBinding };
            return ApplyBindings(action, bindings, count);
        }
    }

    ActionHandle RegisterAction(const SChar* id, const ActionOptions& options)
    {
        if (!g_state) FailRegistration(id, S("called before the UI exists; register actions in App::Initialize"));
        if (g_state->CatalogClosed) FailRegistration(id, S("called after App::Initialize; register every action there"));
        if (!id || id[0] == 0 || !options._Label || options._Label[0] == 0) FailRegistration(id, S("an action needs an id and a label"));
        if (FindActionById(id)) FailRegistration(id, S("an action with this id is already registered"));

        constexpr u32 c_maxDefaults = 8;
        Binding platformDefaults[c_maxDefaults] = {};
        const Binding* defaultItems = nullptr;
        u32 defaultCount = 0;

        if (options._PlatformDefaults)
        {
            const ::Input::Internal::PlatformBinding* platform = nullptr;
            const u32 platformCount = ::Input::Internal::GetPlatformBindings(&platform);
            for (u32 i = 0; i < platformCount; i++)
            {
                if (SStr_Compare(platform[i].ActionId, id) != 0) continue;
                if (defaultCount >= c_maxDefaults) FailRegistration(id, S("the platform defines more than 8 bindings for it"));
                platformDefaults[defaultCount++] = {
                    platform[i].Chord,
                    platform[i].OptionalModifiers,
                    platform[i].ForbiddenModifiers,
                };
            }
            if (defaultCount == 0) FailRegistration(id, S("it asks for platform defaults, but the platform defines none for it"));
            defaultItems = platformDefaults;
        }
        else if (options._HasInlineDefault)
        {
            defaultItems = &options._InlineDefault;
            defaultCount = 1;
        }
        else if (options._DefaultCount > 0)
        {
            defaultItems = options._DefaultItems;
            defaultCount = options._DefaultCount;
        }

        if (defaultCount > 0 && !defaultItems) FailRegistration(id, S("it has a default count but no default bindings"));
        for (u32 i = 0; i < defaultCount; i++)
        {
            if (IsUppercaseCharacter(defaultItems[i].Chord.Key))
                FailRegistration(id, S("a default binding uses an uppercase letter; bind the lowercase letter with Shift"), &defaultItems[i].Chord);
            if (!IsValidBinding(defaultItems[i])) FailRegistration(id, S("a default binding isn't a valid chord"), &defaultItems[i].Chord);
        }
        if (HasDuplicateBindings(defaultItems, defaultCount)) FailRegistration(id, S("it lists the same default binding twice"));
        u32 conflicting = 0;
        if (const Action* other = DefaultsConflict(defaultItems, defaultCount, options._Locked, &conflicting))
        {
            FailRegistration(id, S("its default shortcut conflicts"), &defaultItems[conflicting].Chord, other->Id);
        }

        Action action = {};
        action.Id = CopyString(id);
        action.Label = CopyString(options._Label);
        action.Description = CopyString(options._Description);
        action.Scope = options._Scope;
        action.Semantics = options._Semantics;
        action.Reservation = options._HasReservation ? options._Reservation : DefaultReservation(options._Scope, options._Semantics.Kind);
        action.Locked = options._Locked;
        action.Repeat = options._AllowRepeat ? RepeatPolicy::AllowRepeat : RepeatPolicy::InitialPressOnly;
        action.DefaultCount = defaultCount;
        if (action.DefaultCount > 0)
        {
            action.Defaults = (Binding*)SArena_Alloc(g_state->Arena, action.DefaultCount * sizeof(Binding), alignof(Binding));
            for (u32 i = 0; i < action.DefaultCount; i++)
            {
                action.Defaults[i] = defaultItems[i];
            }
        }
        action.Bindings = SArray_Make<Binding>(g_state->Arena, max(1u, action.DefaultCount));
        if (!ApplyPendingOverride(action)) ApplyDefaults(action);
        SArray_Push(&g_state->Actions, action);
        return MakeHandle(g_state->Actions.Count - 1);
    }

    bool Use(ActionHandle handle, const UseOptions& options)
    {
        Action* action = GetAction(handle);
        if (!action) return false;

        const u32 frame = g_state->CurrentFrame;
        if (action->LastUseFrame != frame)
        {
            action->LastUseFrame = frame;
            action->Enabled = options._Enabled;
            if (action->PendingFires > 0 && action->PendingFrame == frame)
            {
                action->FiringFrame = frame;
                action->PendingFrame = frame + 1;
                if (--action->PendingFires > 0) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }
            else if (action->PendingFrame < frame)
            {
                // A press is reported only on the frame it is due: one whose frame went by without a
                // Use is dropped rather than fired late.
                action->PendingFires = 0;
            }
        }
        else
        {
            action->Enabled = action->Enabled || options._Enabled;
        }
        return frame != 0 && action->FiringFrame == frame;
    }

    BindingChangeResult SetBindings(ActionHandle handle, ChordView bindings) { return ApplyChords(handle, bindings); }

    BindingChangeResult SetBinding(ActionHandle handle, ::Input::KeyChord chord) { return ApplyChords(handle, ChordView(&chord, 1)); }

    BindingChangeResult ClearBindings(ActionHandle handle) { return ApplyChords(handle, ChordView{}); }

    BindingChangeResult ResetBindings(ActionHandle handle)
    {
        Action* action = GetAction(handle);
        if (!action) return { BindingChangeStatus::UnknownAction };
        if (action->Locked) return { BindingChangeStatus::Locked };
        return ApplyBindings(action, action->Defaults, action->DefaultCount);
    }

    void ResetAllBindings()
    {
        for (u32 i = 0; i < g_state->Actions.Count; i++)
        {
            Action& action = g_state->Actions.Data[i];
            if (action.Locked) continue;
            ReplaceBindings(action, action.Defaults, action.DefaultCount);
        }
        PersistNow();
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    BindingView GetBindings(ActionHandle handle)
    {
        const Action* action = GetAction(handle);
        return action ? BindingView{ action->Bindings.Data, action->Bindings.Count } : BindingView{};
    }

    BindingView GetDefaultBindings(ActionHandle handle)
    {
        const Action* action = GetAction(handle);
        return action ? BindingView{ action->Defaults, action->DefaultCount } : BindingView{};
    }

    const SChar* GetBindingLabel(SArena* arena, ActionHandle handle, u32 bindingIndex)
    {
        const BindingView bindings = GetBindings(handle);
        return bindingIndex < bindings.Count ? ::Input::GetKeyChordDisplayName(arena, bindings.Items[bindingIndex].Chord) : nullptr;
    }

    ActionSemantics GetSemantics(ActionHandle handle)
    {
        const Action* action = GetAction(handle);
        return action ? action->Semantics : ActionSemantics{};
    }

    ActionScope GetScope(ActionHandle handle)
    {
        const Action* action = GetAction(handle);
        return action ? action->Scope : ActionScope::Global;
    }

    u32 GetActions(SArena* arena, ActionInfo** outActions)
    {
        if (!arena || !outActions) return 0;
        *outActions = nullptr;
        if (!g_state || g_state->Actions.Count == 0) return 0;

        ActionInfo* items = (ActionInfo*)SArena_Alloc(arena, g_state->Actions.Count * sizeof(ActionInfo), alignof(ActionInfo));
        const u32 frame = g_state->CurrentFrame;
        for (u32 i = 0; i < g_state->Actions.Count; i++)
        {
            const Action& action = g_state->Actions.Data[i];
            ActionInfo& item = items[i];
            item = {};
            item.Handle = MakeHandle(i);
            item.Id = action.Id;
            item.Label = action.Label;
            item.Description = action.Description;
            item.DefaultBindings = { action.Defaults, action.DefaultCount };
            item.Bindings = { action.Bindings.Data, action.Bindings.Count };
            item.Scope = action.Scope;
            item.Semantics = action.Semantics;
            item.Repeat = action.Repeat;
            item.Locked = action.Locked;
            item.Active = action.LastUseFrame == frame;
            item.Enabled = item.Active && action.Enabled;
        }
        *outActions = items;
        return g_state->Actions.Count;
    }

    bool BeginCapture(ActionHandle handle, const CaptureOptions& options)
    {
        const Action* action = GetAction(handle);
        if (!action) return false;
        if (action->Locked) return false;
        const u32 slot = options._Slot;
        if (slot != CaptureOptions::AllBindings && (slot > action->Bindings.Count || slot >= c_maxBindings)) return false;
        g_state->Capture = {};
        g_state->Capture.State = CaptureState::Waiting;
        g_state->Capture.Handle = handle;
        g_state->Capture.ActionId = action->Id;
        g_state->CaptureSlot = slot;
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        return true;
    }

    void CancelCapture()
    {
        if (!g_state || g_state->Capture.State != CaptureState::Waiting) return;
        g_state->Capture.State = CaptureState::Cancelled;
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    CaptureResult GetCaptureResult() { return g_state ? g_state->Capture : CaptureResult{}; }

    namespace Internal
    {
        bool IsReservedCaptureAction(ActionHandle action, KeyboardCapture capture)
        {
            const Action* entry = GetAction(action);
            if (!entry) return false;

            switch (entry->Reservation)
            {
            case KeyboardReservation::None:
                return false;
            case KeyboardReservation::FocusNav:
                return !HasKeyboardCapture(capture, KeyboardCapture::FocusNav);
            case KeyboardReservation::Cancel:
                return !HasKeyboardCapture(capture, KeyboardCapture::Cancel);
            case KeyboardReservation::Activate:
                return !HasKeyboardCapture(capture, KeyboardCapture::Activate);
            case KeyboardReservation::Always:
            default:
                return true;
            }
        }

        State* Create(SArena* permanentArena, const PersistenceHooks& hooks)
        {
            State* state = SArena_PushAndZeroStruct(permanentArena, State);
            state->Arena = permanentArena;
            state->Actions = SArray_Make<Action>(permanentArena, 64);
            state->PendingOverrides = SArray_Make<PendingOverride>(permanentArena, 8);
            state->Persistence = hooks;
            return state;
        }

        void Bind(State* state) { g_state = state; }

        Builtins::Handles& BuiltinHandles() { return g_state->Builtins; }

        void LoadBindings(const Json::Value* section, void* userData) { LoadSettings(section, userData); }

        Json::Value SaveBindings(SArena* arena, void* userData) { return SaveSettings(arena, userData); }

        void CompleteRegistration() { g_state->CatalogClosed = true; }

        void BeginFrame()
        {
            if (g_state) g_state->CurrentFrame++;
        }

        bool Matches(const Binding& binding, ::Input::Key key, u16 modifiers, u16 consumedModifiers)
        {
            if (binding.Chord.Key != key) return false;

            const u16 effective = (u16)(modifiers & ~consumedModifiers);
            if (effective & binding.ForbiddenModifiers) return false;

            const u16 requiredPhysical = ExpandPrimary(binding.Chord.Modifiers);
            const u16 optionalPhysical = ExpandPrimary(binding.OptionalModifiers);

            const u16 extra = (u16)(effective & ~requiredPhysical);
            return (effective & requiredPhysical) == requiredPhysical && (extra & ~optionalPhysical) == 0;
        }

        ActionHandle ResolveFiltered(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase, bool frameScopes,
            bool globalScope, bool requireEligible)
        {
            if (!g_state) return {};

            ActionHandle best = {};
            i32 bestSpecificity = -1;

            for (u32 i = 0; i < g_state->Actions.Count; i++)
            {
                Action& action = g_state->Actions.Data[i];
                const bool isGlobal = action.Scope == ActionScope::Global;
                if (isGlobal ? !globalScope : !frameScopes) continue;
                if (phase == ::Input::KeyPhase::Repeat && action.Repeat != RepeatPolicy::AllowRepeat)
                {
                    continue;
                }
                if (requireEligible && !(action.LastUseFrame == g_state->CurrentFrame && action.Enabled))
                {
                    continue;
                }
                for (u32 b = 0; b < action.Bindings.Count; b++)
                {
                    const Binding& binding = action.Bindings.Data[b];
                    if (!Matches(binding, key, modifiers, consumedModifiers)) continue;

                    const i32 specificity = (i32)PopCount16(ExpandPrimary(binding.Chord.Modifiers));
                    if (specificity > bestSpecificity)
                    {
                        bestSpecificity = specificity;
                        best = MakeHandle(i);
                    }
                }
            }
            return best;
        }

        ActionHandle ResolveFrameAction(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase)
        {
            return ResolveFiltered(key, modifiers, consumedModifiers, phase, true, false, false);
        }

        ActionHandle ResolveEligibleGlobal(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase)
        {
            return ResolveFiltered(key, modifiers, consumedModifiers, phase, false, true, true);
        }

        ActionHandle ResolveAnyGlobal(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase)
        {
            return ResolveFiltered(key, modifiers, consumedModifiers, phase, false, true, false);
        }

        bool IsCapturing() { return g_state && g_state->Capture.State == CaptureState::Waiting; }

        bool ApplyCapture(::Input::Key key, u16 modifiers, u16 consumedModifiers, ::Input::KeyPhase phase)
        {
            if (!IsCapturing()) return false;
            if (phase != ::Input::KeyPhase::Press) return false;
            if (!::Input::IsValidKey(key)) return false;

            if (key == ::Input::Keys::Escape)
            {
                g_state->Capture.State = CaptureState::Cancelled;
                return true;
            }
            if (IsModifierKey(key)) return false;

            const ::Input::KeyChord chord = {
                key,
                CollapsePrimary((u16)(modifiers & ~consumedModifiers)),
            };
            const BindingChangeResult change = ApplyCapturedChord(g_state->Capture.Handle, g_state->CaptureSlot, chord);
            g_state->Capture.Chord = chord;
            g_state->Capture.Change = change;
            g_state->Capture.State = change.Applied() ? CaptureState::Applied : CaptureState::Rejected;
            return true;
        }

        void MarkFired(ActionHandle handle)
        {
            Action* action = GetAction(handle);
            if (!action) return;
            // Dispatch runs after Build, so a press reported due this frame that Use didn't take is stale.
            if (action->PendingFires == 0 || action->PendingFrame <= g_state->CurrentFrame)
            {
                action->PendingFires = 0;
                action->PendingFrame = g_state->CurrentFrame + 1;
            }
            action->PendingFires++;
        }
    }
}
