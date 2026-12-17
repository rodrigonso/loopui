#include "loopui/pch.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/frame.h"
#include "loopui/core/json.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"

namespace UI::Input
{
    namespace
    {
        constexpr u32 c_maxBindings = 8;
        constexpr u16 c_chordModifiers[] = {
            ::Input::Modifier::Primary,
            ::Input::Modifier::Control,
            ::Input::Modifier::Alt,
            ::Input::Modifier::Shift,
            ::Input::Modifier::Super,
        };

        struct PendingOverride
        {
            const SChar* Id = nullptr;
            BindingView Bindings = {};
            bool Malformed = false;
        };

        namespace Mod = ::Input::Modifier;
        namespace Keys = ::Input::Keys;
        constexpr u16 c_navOpt = Mod::Shift | Mod::Primary;
        constexpr u16 c_wordMod = S_PLATFORM_WINDOWS ? Mod::Primary : Mod::Alt;
        constexpr Binding chord(::Input::Key key, u16 mods, u16 optional = 0) { return { { key, mods }, optional }; }
        constexpr Internal::Command nav(Unit unit, i8 x, i8 y) { return { .Navigate = { true, unit, x, y } }; }
        constexpr Internal::Command edit(EditOp op, Unit unit = Unit::Char, i8 x = 0) { return { .Edit = { true, op, unit, x } }; }

        struct CommandDefinition
        {
            ActionHandle Handle;
            const SChar* Id;
            const SChar* Label;
            Binding Keys[2];
            Internal::Command Operation = {};
            ActionScope Scope = ActionScope::ActiveElement;
        };
        constexpr CommandDefinition SelectTab(u32 i, const SChar* id, const SChar* label)
        {
            return { Builtins::SelectTab[i], id, label, { chord(Keys::Character(u'1' + i), Mod::Primary),
                chord(::Input::Key::FromCode((::Input::KeyCode)((u16)::Input::KeyCode::Numpad1 + i)), Mod::Primary) }, {}, ActionScope::NavRoot };
        }
        constexpr CommandDefinition c_commands[] = {
            { Builtins::MoveCharacterPrevious, S("edit.moveCharacterPrevious"), S("Move left"), { chord(Keys::ArrowLeft, 0, c_navOpt) }, nav(Unit::Char, -1, 0) },
            { Builtins::MoveCharacterNext, S("edit.moveCharacterNext"), S("Move right"), { chord(Keys::ArrowRight, 0, c_navOpt) }, nav(Unit::Char, 1, 0) },
            { Builtins::MoveUp, S("edit.moveUp"), S("Move up"), { chord(Keys::ArrowUp, 0, c_navOpt) }, nav(Unit::Char, 0, -1) },
            { Builtins::MoveDown, S("edit.moveDown"), S("Move down"), { chord(Keys::ArrowDown, 0, c_navOpt) }, nav(Unit::Char, 0, 1) },
            { Builtins::MovePageUp, S("edit.movePageUp"), S("Move up one page"), { chord(Keys::PageUp, 0, c_navOpt) }, nav(Unit::Page, 0, -1) },
            { Builtins::MovePageDown, S("edit.movePageDown"), S("Move down one page"), { chord(Keys::PageDown, 0, c_navOpt) }, nav(Unit::Page, 0, 1) },
            { Builtins::MoveWordPrevious, S("edit.moveWordPrevious"), S("Move to previous word"), { chord(Keys::ArrowLeft, c_wordMod, Mod::Shift) }, nav(Unit::Word, -1, 0) },
            { Builtins::MoveWordNext, S("edit.moveWordNext"), S("Move to next word"), { chord(Keys::ArrowRight, c_wordMod, Mod::Shift) }, nav(Unit::Word, 1, 0) },
#if S_PLATFORM_WINDOWS
            { Builtins::MoveLineStart, S("edit.moveLineStart"), S("Move to line start"), { chord(Keys::Home, 0, Mod::Shift) }, nav(Unit::Line, -1, 0) },
            { Builtins::MoveLineEnd, S("edit.moveLineEnd"), S("Move to line end"), { chord(Keys::End, 0, Mod::Shift) }, nav(Unit::Line, 1, 0) },
            { Builtins::MoveDocumentStart, S("edit.moveDocumentStart"), S("Move to start"), { chord(Keys::Home, Mod::Primary, Mod::Shift) }, nav(Unit::Document, -1, 0) },
            { Builtins::MoveDocumentEnd, S("edit.moveDocumentEnd"), S("Move to end"), { chord(Keys::End, Mod::Primary, Mod::Shift) }, nav(Unit::Document, 1, 0) },
#else
            { Builtins::MoveLineStart, S("edit.moveLineStart"), S("Move to line start"), { chord(Keys::ArrowLeft, Mod::Primary, Mod::Shift) }, nav(Unit::Line, -1, 0) },
            { Builtins::MoveLineEnd, S("edit.moveLineEnd"), S("Move to line end"), { chord(Keys::ArrowRight, Mod::Primary, Mod::Shift) }, nav(Unit::Line, 1, 0) },
            { Builtins::MoveDocumentStart, S("edit.moveDocumentStart"), S("Move to start"), { chord(Keys::ArrowUp, Mod::Primary, Mod::Shift), chord(Keys::Home, 0, Mod::Shift) }, nav(Unit::Document, -1, 0) },
            { Builtins::MoveDocumentEnd, S("edit.moveDocumentEnd"), S("Move to end"), { chord(Keys::ArrowDown, Mod::Primary, Mod::Shift), chord(Keys::End, 0, Mod::Shift) }, nav(Unit::Document, 1, 0) },
#endif
            { Builtins::DeleteCharacterPrevious, S("edit.deleteCharacterPrevious"), S("Delete backwards"), { chord(Keys::Backspace, 0, Mod::Shift) }, edit(EditOp::Delete, Unit::Char, -1) },
            { Builtins::DeleteCharacterNext, S("edit.deleteCharacterNext"), S("Delete forwards"), { chord(Keys::Delete, 0, Mod::Shift) }, edit(EditOp::Delete, Unit::Char, 1) },
            { Builtins::DeleteWordPrevious, S("edit.deleteWordPrevious"), S("Delete previous word"), { chord(Keys::Backspace, c_wordMod) }, edit(EditOp::Delete, Unit::Word, -1) },
            { Builtins::DeleteWordNext, S("edit.deleteWordNext"), S("Delete next word"), { chord(Keys::Delete, c_wordMod) }, edit(EditOp::Delete, Unit::Word, 1) },
            { Builtins::Copy, S("edit.copy"), S("Copy"), { chord(Keys::Character(u'c'), Mod::Primary) }, edit(EditOp::Copy) },
            { Builtins::Cut, S("edit.cut"), S("Cut"), { chord(Keys::Character(u'x'), Mod::Primary) }, edit(EditOp::Cut) },
            { Builtins::Paste, S("edit.paste"), S("Paste"), { chord(Keys::Character(u'v'), Mod::Primary) }, edit(EditOp::Paste) },
            { Builtins::SelectAll, S("edit.selectAll"), S("Select all"), { chord(Keys::Character(u'a'), Mod::Primary) }, edit(EditOp::SelectAll) },
            { Builtins::Undo, S("edit.undo"), S("Undo"), { chord(Keys::Character(u'z'), Mod::Primary) }, edit(EditOp::Undo) },
#if S_PLATFORM_WINDOWS
            { Builtins::Redo, S("edit.redo"), S("Redo"), { chord(Keys::Character(u'y'), Mod::Primary), chord(Keys::Character(u'z'), Mod::Primary | Mod::Shift) }, edit(EditOp::Redo) },
#else
            { Builtins::Redo, S("edit.redo"), S("Redo"), { chord(Keys::Character(u'z'), Mod::Primary | Mod::Shift) }, edit(EditOp::Redo) },
#endif
            { Builtins::Accept, S("edit.accept"), S("Confirm"), { chord(Keys::Enter, 0, c_navOpt), chord(::Input::Key::FromCode(::Input::KeyCode::NumpadEnter), 0, c_navOpt) } },
            { Builtins::Cancel, S("edit.cancel"), S("Cancel"), { chord(Keys::Escape, 0) } },
            { Builtins::FocusNext, S("nav.focusNext"), S("Focus next"), { chord(Keys::Tab, 0) }, {}, ActionScope::NavRoot },
            { Builtins::FocusPrevious, S("nav.focusPrevious"), S("Focus previous"), { chord(Keys::Tab, Mod::Shift) }, {}, ActionScope::NavRoot },
            { Builtins::Activate, S("nav.activate"), S("Activate"), { chord(Keys::Space, 0) }, {}, ActionScope::NavRoot },
            { Builtins::ReleaseKeyboardCapture, S("nav.releaseKeyboardCapture"), S("Release keyboard capture"), { chord(::Input::Key::FromCode(::Input::KeyCode::F6), 0) }, {}, ActionScope::NavRoot },
            { Builtins::ReorderPrevious, S("item.reorderPrevious"), S("Move item up"), { chord(Keys::ArrowUp, Mod::Alt) } },
            { Builtins::ReorderNext, S("item.reorderNext"), S("Move item down"), { chord(Keys::ArrowDown, Mod::Alt) } },
            { Builtins::FocusMenuBar, S("nav.focusMenuBar"), S("Focus the menu bar"), { S_PLATFORM_WINDOWS ? chord(::Input::Key::FromCode(::Input::KeyCode::F10), 0) : chord(::Input::Key::FromCode(::Input::KeyCode::F2), Mod::Control) }, {}, ActionScope::Global },
            { Builtins::NewTab, S("tabs.new"), S("New tab"), { chord(Keys::Character(u't'), Mod::Primary) }, {}, ActionScope::NavRoot },
            { Builtins::CloseTab, S("tabs.close"), S("Close tab"), { chord(Keys::Character(u'w'), Mod::Primary) }, {}, ActionScope::NavRoot },
            { Builtins::NextTab, S("tabs.next"), S("Next tab"), { S_PLATFORM_WINDOWS ? chord(Keys::Tab, Mod::Primary) : chord(Keys::Character(u']'), Mod::Primary | Mod::Shift) }, {}, ActionScope::NavRoot },
            { Builtins::PreviousTab, S("tabs.previous"), S("Previous tab"), { S_PLATFORM_WINDOWS ? chord(Keys::Tab, Mod::Primary | Mod::Shift) : chord(Keys::Character(u'['), Mod::Primary | Mod::Shift) }, {}, ActionScope::NavRoot },
            SelectTab(0, S("tabs.select1"), S("Select tab 1")),
            SelectTab(1, S("tabs.select2"), S("Select tab 2")),
            SelectTab(2, S("tabs.select3"), S("Select tab 3")),
            SelectTab(3, S("tabs.select4"), S("Select tab 4")),
            SelectTab(4, S("tabs.select5"), S("Select tab 5")),
            SelectTab(5, S("tabs.select6"), S("Select tab 6")),
            SelectTab(6, S("tabs.select7"), S("Select tab 7")),
            SelectTab(7, S("tabs.select8"), S("Select tab 8")),
            SelectTab(8, S("tabs.select9"), S("Select last tab")),
            { Builtins::ContextMenu, S("nav.contextMenu"), S("Open context menu"),
                { chord(::Input::Key::FromCode(::Input::KeyCode::F10), Mod::Shift), chord(::Input::Key::FromCode(::Input::KeyCode::Menu), 0) } },
        };
        constexpr u32 c_builtinCount = sizeof(c_commands) / sizeof(*c_commands);
        static_assert([] { for (u32 i = 0; i < c_builtinCount; ++i) if (c_commands[i].Handle.Value != i + 1) return false; return true; }());

        struct Action : ActionInfo
        {
            Binding* OverrideStorage = nullptr;
            u32 LastUseFrame = 0;
            bool HasOverride = false;
        };
    }

    struct Internal::State
    {
        SArena* Arena = nullptr;
        SArray<Action> Actions = {};
        SArray<PendingOverride> PendingOverrides = {};
        Internal::Hooks Hooks = {};
        u32 CurrentFrame = 0;
        bool CatalogClosed = false;
        CaptureResult Capture = {};
        u32 CaptureSlot = CaptureAllSlots;
        ::Input::Key CapturedKey = {};
    };

    namespace
    {
        Internal::State* g_state = nullptr;

        void PersistNow() { if (g_state->Hooks.Save) g_state->Hooks.Save(); }
        void RequestRepairSave() { if (g_state->Hooks.RequestRepairSave) g_state->Hooks.RequestRepairSave(); }

        const SChar* CopyString(const SChar* value)
        {
            if (!value) return nullptr;
            const u32 len = (u32)SStr_Length(value);
            SChar* copy = SArena_PushArrayRaw<SChar>(g_state->Arena, (size_t)len + 1);
            SStr_CopyRaw(copy, value, len);
            copy[len] = 0;
            return copy;
        }

        Action* GetAction(ActionHandle handle)
        {
            if (!g_state || handle.Value == 0 || handle.Value > g_state->Actions.Count) return nullptr;
            return &g_state->Actions.Data[handle.Value - 1];
        }

        Action* FindActionById(const SChar* id)
        {
            if (!g_state || !id) return nullptr;
            for (u32 i = 0; i < g_state->Actions.Count; i++)
                if (SStr_Compare(g_state->Actions.Data[i].Id, id) == 0) return &g_state->Actions.Data[i];
            return nullptr;
        }

        bool IsModifierKey(::Input::Key key)
        {
            const u16 code = (u16)key.AsKeyCode();
            return code >= (u16)::Input::KeyCode::ShiftLeft && code <= (u16)::Input::KeyCode::SuperRight;
        }

        bool IsUppercaseCharacter(::Input::Key key)
        {
            return key.IsCharacter() && ::Input::LowercaseChar(key.AsCharacter()) != key.AsCharacter();
        }

        bool IsValidChord(::Input::KeyChord chord)
        {
            constexpr u16 c_known = ::Input::Modifier::Shift | ::Input::Modifier::Control | ::Input::Modifier::Alt
                                  | ::Input::Modifier::Super | ::Input::Modifier::Primary;
            const u16 primary = ::Input::GetPrimaryModifier();
            const bool dupPrimary = (chord.Modifiers & ::Input::Modifier::Primary) && (chord.Modifiers & primary);
            return ::Input::IsValidKey(chord.Key) && !IsModifierKey(chord.Key) && !IsUppercaseCharacter(chord.Key)
                   && (chord.Modifiers & ~c_known) == 0 && !dupPrimary;
        }

        bool HasDuplicateBindings(const Binding* bindings, u32 count)
        {
            for (u32 i = 0; i < count; i++)
                for (u32 j = i + 1; j < count; j++)
                    if (bindings[i].Chord == bindings[j].Chord) return true;
            return false;
        }

        void ReplaceBindings(Action& action, const Binding* bindings, u32 count)
        {
            bool same = count == action.DefaultBindings.Count;
            for (u32 i = 0; same && i < count; i++) same = bindings[i] == action.DefaultBindings.Items[i];
            action.HasOverride = !same;
            if (same) { action.Bindings = action.DefaultBindings; return; }
            S_FAIL_IF(count > c_maxBindings);
            if (count && !action.OverrideStorage) action.OverrideStorage = SArena_PushArrayRaw<Binding>(g_state->Arena, c_maxBindings);
            for (u32 i = 0; i < count; i++) action.OverrideStorage[i] = bindings[i];
            action.Bindings = { action.OverrideStorage, count };
        }

        u16 ExpandPrimary(u16 mods)
        {
            if (!(mods & ::Input::Modifier::Primary)) return mods;
            return (u16)((mods & ~::Input::Modifier::Primary) | ::Input::GetPrimaryModifier());
        }

        u16 CollapsePrimary(u16 mods)
        {
            const u16 primary = ::Input::GetPrimaryModifier();
            if (!primary || (mods & primary) != primary) return mods;
            return (u16)((mods & ~primary) | ::Input::Modifier::Primary);
        }

        bool MatchesModifiers(const Binding& binding, u16 mods)
        {
            const u16 required = ExpandPrimary(binding.Chord.Modifiers);
            const u16 allowed = required | ExpandPrimary(binding.OptionalModifiers);
            return (mods & required) == required && !(mods & ~allowed);
        }

        bool BindingsCollide(const Binding& a, bool lockedA, const Binding& b, bool lockedB)
        {
            if (a.Chord.Key != b.Chord.Key) return false;
            const u16 reqA = ExpandPrimary(a.Chord.Modifiers), reqB = ExpandPrimary(b.Chord.Modifiers);
            if (lockedA && lockedB) return reqA == reqB;
            const u16 cand = (u16)(reqA | reqB);
            return MatchesModifiers(a, cand) && MatchesModifiers(b, cand);
        }

        BindingChangeResult FindConflict(const Action* skip, const Binding* bindings, u32 count, bool locked, bool againstDefaults, u32* outIndex = nullptr)
        {
            for (u32 a = 0; a < g_state->Actions.Count; a++)
            {
                const Action& existing = g_state->Actions.Data[a];
                if (&existing == skip) continue;
                const BindingView list = againstDefaults ? existing.DefaultBindings : existing.Bindings;
                for (u32 i = 0; i < count; i++)
                {
                    for (u32 j = 0; j < list.Count; j++)
                    {
                        if (!BindingsCollide(bindings[i], locked, list.Items[j], existing.Locked)) continue;
                        if (outIndex) *outIndex = i;
                        return { BindingChangeStatus::Conflict, { existing.Handle, existing.Id, bindings[i].Chord } };
                    }
                }
            }
            return { BindingChangeStatus::Applied };
        }

        BindingChangeResult ValidateChange(const Action& target, const Binding* bindings, u32 count)
        {
            for (u32 i = 0; i < count; i++)
                if (!IsValidChord(bindings[i].Chord)) return { BindingChangeStatus::InvalidBinding };
            if (HasDuplicateBindings(bindings, count)) return { BindingChangeStatus::DuplicateBinding };
            return FindConflict(&target, bindings, count, target.Locked, false);
        }

        const SChar* ModifierStableName(u16 mod)
        {
            switch (mod)
            {
            case ::Input::Modifier::Shift:   return S("shift");
            case ::Input::Modifier::Control: return S("control");
            case ::Input::Modifier::Alt:     return S("alt");
            case ::Input::Modifier::Super:   return S("super");
            case ::Input::Modifier::Primary: return S("primary");
            default: return nullptr;
            }
        }

        void DescribeChord(::Input::KeyChord chord, SChar* out, u32 cap)
        {
            out[0] = 0;
            for (u16 mod : c_chordModifiers)
            {
                if (!(chord.Modifiers & mod)) continue;
                SStr_Append(out, cap, ModifierStableName(mod));
                SStr_Append(out, cap, S("+"));
            }
            if (chord.Key.IsCharacter())
            {
                SChar text[3] = {};
                SChar_EncodeUtf16(chord.Key.AsCharacter(), text);
                SStr_Append(out, cap, text);
            }
            else
            {
                SStr_Append(out, cap, ::Input::GetKeyCodeStableName(chord.Key.AsKeyCode()));
            }
        }

        [[noreturn]] void FailRegistration(const SChar* id, const SChar* problem, const ::Input::KeyChord* chord = nullptr, const BindingConflict* conflict = nullptr)
        {
            static SChar s_msg[512];
            SStr_Format(s_msg, S("RegisterAction '%s': %s"), id && id[0] ? id : S("(no id)"), problem);
            if (chord)
            {
                SChar described[64];
                DescribeChord(*chord, described, 64);
                SStr_Append(s_msg, S(": "));
                SStr_Append(s_msg, described);
            }
            if (conflict && conflict->ExistingActionId)
            {
                const Action* existing = GetAction(conflict->ExistingHandle);
                const bool isBuiltin = existing && conflict->ExistingHandle.Value <= c_builtinCount;
                SStr_Append(s_msg, isBuiltin ? (existing->Locked ? S(" is already bound to locked built-in '") : S(" is already bound to built-in '"))
                                             : S(" is already bound to '"));
                SStr_Append(s_msg, conflict->ExistingActionId);
                SStr_Append(s_msg, isBuiltin ? (existing->Locked ? S("' (reuse via UI::Input::Use(UI::Input::Builtins::...))")
                                                                 : S("' (reuse via UI::Input::Use(UI::Input::Builtins::...) or call UI::Input::ClearDefaultBindings(...) first)"))
                                             : S("'"));
            }
            S_FAIL(s_msg);
        }

        [[noreturn]] void FailClearDefaults(const SChar* id, const SChar* problem)
        {
            static SChar s_msg[384];
            if (id && id[0]) SStr_Format(s_msg, S("ClearDefaultBindings '%s': %s"), id, problem);
            else SStr_Format(s_msg, S("ClearDefaultBindings: %s"), problem);
            S_FAIL(s_msg);
        }

        bool ParseBinding(const Json::Value* value, ::Input::KeyChord* out)
        {
            if (!value || !Json::IsObject(value) || !out) return false;
            ::Input::Key key = {};
            if (const Json::Value* ch = Json::Get(value, S("character")))
            {
                if (!Json::IsString(ch)) return false;
                const SChar* s = Json::AsString(ch);
                const u32 len = ch->StringValue.Length;
                u32 scalar = 0;
                if (len == 1 && !SChar_IsHighSurrogate(s[0]) && !SChar_IsLowSurrogate(s[0])) scalar = s[0];
                else if (len == 2 && SChar_IsHighSurrogate(s[0]) && SChar_IsLowSurrogate(s[1])) scalar = SChar_DecodeSurrogatePair(s[0], s[1]);
                else return false;
                if (!::Input::IsUnicodeScalar(scalar)) return false;
                key = ::Input::Key::Character(scalar);
            }
            else if (const Json::Value* code = Json::Get(value, S("code")); code && Json::IsString(code))
            {
                ::Input::KeyCode parsed = ::Input::KeyCode::None;
                if (!::Input::ParseKeyCodeStableName(Json::AsString(code), &parsed)) return false;
                key = ::Input::Key::FromCode(parsed);
            }
            else return false;

            u16 mods = 0;
            if (const Json::Value* arr = Json::Get(value, S("modifiers")))
            {
                if (!Json::IsArray(arr)) return false;
                for (u32 i = 0; i < arr->ArrayValue.Count; i++)
                {
                    const Json::Value& item = arr->ArrayValue.Items[i];
                    if (!Json::IsString(&item)) return false;
                    u16 found = 0;
                    for (u16 m : c_chordModifiers)
                        if (SStr_Compare(Json::AsString(&item), ModifierStableName(m)) == 0) { found = m; break; }
                    if (!found || (mods & found)) return false;
                    mods |= found;
                }
            }
            *out = { key, mods };
            return IsValidChord(*out);
        }

        Json::Value SaveBinding(SArena* arena, ::Input::KeyChord chord)
        {
            Json::Value obj = Json::MakeObject(arena, 2);
            if (chord.Key.IsCharacter())
            {
                SChar text[3] = {};
                SChar_EncodeUtf16(chord.Key.AsCharacter(), text);
                Json::ObjectSet(arena, &obj, S("character"), Json::MakeString(arena, text));
            }
            else
            {
                Json::ObjectSet(arena, &obj, S("code"), Json::MakeString(arena, ::Input::GetKeyCodeStableName(chord.Key.AsKeyCode())));
            }
            Json::Value mods = Json::MakeArray(arena, 5);
            for (u16 m : c_chordModifiers)
                if (chord.Modifiers & m) Json::ArrayPush(arena, &mods, Json::MakeString(arena, ModifierStableName(m)));
            Json::ObjectSet(arena, &obj, S("modifiers"), mods);
            return obj;
        }

        PendingOverride* FindPending(const SChar* id)
        {
            for (u32 i = 0; i < g_state->PendingOverrides.Count; i++)
                if (SStr_Compare(g_state->PendingOverrides.Data[i].Id, id) == 0) return &g_state->PendingOverrides.Data[i];
            return nullptr;
        }

        void LoadSettings(const Json::Value* section, void*)
        {
            if (!section) return;
            if (!Json::IsObject(section))
            {
                Log::Error(S("Input: invalid hotkeys section; using defaults"));
                RequestRepairSave();
                return;
            }
            for (u32 m = 0; m < section->ObjectValue.Count; m++)
            {
                const Json::Member& member = section->ObjectValue.Members[m];
                PendingOverride pending = { CopyString(member.Key) };
                if (!Json::IsArray(&member.Value) || member.Value.ArrayValue.Count > c_maxBindings) pending.Malformed = true;
                else if (const u32 count = member.Value.ArrayValue.Count)
                {
                    auto* bindings = SArena_PushArray<Binding>(g_state->Arena, count);
                    for (u32 i = 0; i < count; i++)
                        if (!ParseBinding(&member.Value.ArrayValue.Items[i], &bindings[i].Chord)) { pending.Malformed = true; break; }
                    pending.Malformed |= HasDuplicateBindings(bindings, count);
                    pending.Bindings = { bindings, count };
                }
                if (pending.Malformed) RequestRepairSave();
                SArray_Push(&g_state->PendingOverrides, pending);
            }
        }

        Json::Value SaveSettings(SArena* arena, void*)
        {
            u32 cap = g_state->PendingOverrides.Count;
            for (u32 i = 0; i < g_state->Actions.Count; i++)
                if (g_state->Actions.Data[i].HasOverride) cap++;
            Json::Value out = Json::MakeObject(arena, cap);
            auto write = [&](const SChar* id, BindingView bindings)
            {
                Json::Value list = Json::MakeArray(arena, max(1u, bindings.Count));
                for (u32 b = 0; b < bindings.Count; b++) Json::ArrayPush(arena, &list, SaveBinding(arena, bindings.Items[b].Chord));
                Json::ObjectSet(arena, &out, id, list);
            };

            for (u32 i = 0; !g_state->CatalogClosed && i < g_state->PendingOverrides.Count; i++)
            {
                const PendingOverride& p = g_state->PendingOverrides.Data[i];
                if (!p.Malformed && !FindActionById(p.Id)) write(p.Id, p.Bindings);
            }
            for (u32 i = 0; i < g_state->Actions.Count; i++)
            {
                const Action& a = g_state->Actions.Data[i];
                if (a.HasOverride) write(a.Id, a.Bindings);
            }
            return out;
        }

        bool ApplyPendingOverride(Action& action)
        {
            PendingOverride* pending = FindPending(action.Id);
            if (!pending) return false;
            if (action.Locked || pending->Malformed)
            {
                Log::Error(action.Locked ? S("Input: '%s' cannot be rebound; discarding persisted override")
                                         : S("Input: discarded malformed bindings for '%s'"), action.Id);
                RequestRepairSave();
                return false;
            }
            const auto bindings = pending->Bindings;
            const BindingChangeResult res = ValidateChange(action, bindings.Items, bindings.Count);
            if (!res.Applied())
            {
                Log::Error(S("Input: override for '%s' conflicts with '%s'; using defaults"), action.Id, res.Conflict.ExistingActionId);
                RequestRepairSave();
                return false;
            }
            ReplaceBindings(action, bindings.Items, bindings.Count);
            return true;
        }

        void ApplyDefaults(Action& action)
        {
            Binding kept[c_maxBindings] = {};
            u32 keptCount = 0;
            for (u32 i = 0; i < action.DefaultBindings.Count; i++)
            {
                const BindingChangeResult res = ValidateChange(action, &action.DefaultBindings.Items[i], 1);
                if (res.Applied()) { kept[keptCount++] = action.DefaultBindings.Items[i]; continue; }
                SChar described[64];
                DescribeChord(action.DefaultBindings.Items[i].Chord, described, 64);
                Log::Warn(S("Input: '%s' leaves its default %s unbound; '%s' was rebound to it"), action.Id, described, res.Conflict.ExistingActionId);
            }
            ReplaceBindings(action, kept, keptCount);
            action.HasOverride = false;
        }

        BindingChangeResult ApplyBindings(Action* action, const Binding* bindings, u32 count)
        {
            const BindingChangeResult res = ValidateChange(*action, bindings, count);
            if (!res.Applied()) return res;
            ReplaceBindings(*action, bindings, count);
            PersistNow();
            UI::RequestNextFrame(UI::FrameReason::Input);
            return res;
        }

        BindingChangeResult ApplyChords(ActionHandle handle, ChordView bindings)
        {
            Action* action = GetAction(handle);
            if (!action) return { BindingChangeStatus::UnknownAction };
            if (action->Locked) return { BindingChangeStatus::Locked };
            if ((bindings.Count > 0 && !bindings.Items) || bindings.Count > c_maxBindings) return { BindingChangeStatus::InvalidBinding };
            Binding converted[c_maxBindings] = {};
            for (u32 i = 0; i < bindings.Count; i++) converted[i] = Binding{ bindings.Items[i] };
            return ApplyBindings(action, converted, bindings.Count);
        }

        u32 PopCount16(u16 v)
        {
            u32 n = 0;
            while (v) { v &= (u16)(v - 1); n++; }
            return n;
        }
    }

    ActionHandle RegisterAction(const SChar* id, const ActionOptions& options)
    {
        if (!g_state) FailRegistration(id, S("called before the UI exists; register actions in App::Initialize"));
        if (g_state->CatalogClosed) FailRegistration(id, S("called after App::Initialize; register every action there"));
        if (!id || !id[0] || !options._Label || !options._Label[0]) FailRegistration(id, S("an action needs an id and a label"));
        if (FindActionById(id)) FailRegistration(id, S("an action with this id is already registered"));

        const Binding* defaultItems = options._HasInlineDefault ? &options._InlineDefault : options._Defaults.Items;
        const u32 defaultCount = options._HasInlineDefault ? 1u : options._Defaults.Count;
        if (defaultCount > c_maxBindings) FailRegistration(id, S("too many default bindings"));
        if (defaultCount > 0 && !defaultItems) FailRegistration(id, S("it has a default count but no default bindings"));
        for (u32 i = 0; i < defaultCount; i++)
        {
            if (IsUppercaseCharacter(defaultItems[i].Chord.Key))
                FailRegistration(id, S("a default binding uses an uppercase letter; bind the lowercase letter with Shift"), &defaultItems[i].Chord);
            if (!IsValidChord(defaultItems[i].Chord))
                FailRegistration(id, S("a default binding isn't a valid chord"), &defaultItems[i].Chord);
        }
        if (HasDuplicateBindings(defaultItems, defaultCount)) FailRegistration(id, S("it lists the same default binding twice"));
        u32 conflictIdx = 0;
        if (const BindingChangeResult conflict = FindConflict(nullptr, defaultItems, defaultCount, options._Locked, true, &conflictIdx);
            !conflict.Applied())
        {
            FailRegistration(id, S("its default shortcut conflicts"), &defaultItems[conflictIdx].Chord, &conflict.Conflict);
        }

        Action action = {};
        action.Handle = { g_state->Actions.Count + 1 };
        action.Id = CopyString(id);
        action.Label = CopyString(options._Label);
        action.Description = CopyString(options._Description);
        action.Scope = options._Scope;
        action.Locked = options._Locked;
        action.AllowRepeat = options._AllowRepeat;
        if (defaultCount) action.DefaultBindings = { SArena_PushCopy<Binding>(g_state->Arena, defaultItems, defaultCount), defaultCount };
        if (!ApplyPendingOverride(action)) ApplyDefaults(action);
        SArray_Push(&g_state->Actions, action);
        return action.Handle;
    }

    void ClearDefaultBindings(ActionHandle handle)
    {
        if (!g_state) FailClearDefaults(nullptr, S("called before the UI exists; clear defaults in App::Initialize"));
        if (g_state->CatalogClosed) FailClearDefaults(nullptr, S("called after App::Initialize; clear defaults there"));
        Action* action = GetAction(handle);
        if (!action) FailClearDefaults(nullptr, S("unknown action handle"));
        if (action->Locked) FailClearDefaults(action->Id, S("locked action defaults cannot be cleared"));

        action->DefaultBindings = {};
        if (!action->HasOverride) action->Bindings = {};
        else action->HasOverride = action->Bindings.Count != 0;
    }

    void ClearDefaultBindings(SpanView<ActionHandle> handles)
    {
        if (!g_state) FailClearDefaults(nullptr, S("called before the UI exists; clear defaults in App::Initialize"));
        if (g_state->CatalogClosed) FailClearDefaults(nullptr, S("called after App::Initialize; clear defaults there"));
        if (handles.Count > 0 && !handles.Items) FailClearDefaults(nullptr, S("null handle list"));
        for (u32 i = 0; i < handles.Count; i++) ClearDefaultBindings(handles.Items[i]);
    }

    bool Use(ActionHandle handle, bool enabled)
    {
        Action* action = GetAction(handle);
        if (!action) return false;

        const u32 frame = g_state->CurrentFrame;
        action->Enabled = (action->LastUseFrame == frame) ? (action->Enabled || enabled) : enabled;
        action->LastUseFrame = frame;
        if (!enabled || !g_state->Hooks.ConsumeActionEvent) return false;
        return g_state->Hooks.ConsumeActionEvent(handle);
    }

    BindingChangeResult SetBindings(ActionHandle handle, ChordView bindings) { return ApplyChords(handle, bindings); }
    BindingChangeResult SetBinding(ActionHandle handle, ::Input::KeyChord chord) { return ApplyChords(handle, ChordView(&chord, 1)); }
    BindingChangeResult ClearBindings(ActionHandle handle) { return ApplyChords(handle, ChordView{}); }

    BindingChangeResult ResetBindings(ActionHandle handle)
    {
        Action* action = GetAction(handle);
        if (!action) return { BindingChangeStatus::UnknownAction };
        if (action->Locked) return { BindingChangeStatus::Locked };
        return ApplyBindings(action, action->DefaultBindings.Items, action->DefaultBindings.Count);
    }

    void ResetAllBindings()
    {
        for (u32 i = 0; i < g_state->Actions.Count; i++)
        {
            Action& a = g_state->Actions.Data[i];
            a.Bindings = a.DefaultBindings;
            a.HasOverride = false;
        }
        PersistNow();
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    BindingView GetBindings(ActionHandle handle)
    {
        const Action* a = GetAction(handle);
        return a ? a->Bindings : BindingView{};
    }

    BindingView GetDefaultBindings(ActionHandle handle)
    {
        const Action* a = GetAction(handle);
        return a ? a->DefaultBindings : BindingView{};
    }

    const SChar* GetBindingLabel(SArena* arena, ActionHandle handle, u32 index)
    {
        const BindingView b = GetBindings(handle);
        return index < b.Count ? ::Input::GetKeyChordDisplayName(arena, b.Items[index].Chord) : nullptr;
    }

    ActionScope GetScope(ActionHandle handle) { const Action* a = GetAction(handle); return a ? a->Scope : ActionScope::Global; }

    u32 GetActions(SArena* arena, ActionInfo** outActions)
    {
        if (!arena || !outActions) return 0;
        *outActions = nullptr;
        if (!g_state || g_state->Actions.Count == 0) return 0;

        ActionInfo* items = SArena_PushArrayRaw<ActionInfo>(arena, g_state->Actions.Count);
        const u32 frame = g_state->CurrentFrame;
        for (u32 i = 0; i < g_state->Actions.Count; i++)
        {
            const Action& a = g_state->Actions.Data[i];
            items[i] = a;
            items[i].Active = a.LastUseFrame == frame;
            items[i].Enabled = items[i].Active && a.Enabled;
        }
        *outActions = items;
        return g_state->Actions.Count;
    }

    bool BeginCapture(ActionHandle handle, u32 slot)
    {
        const Action* a = GetAction(handle);
        if (!a || a->Locked) return false;
        if (slot != CaptureAllSlots && (slot > a->Bindings.Count || slot >= c_maxBindings)) return false;
        g_state->Capture = { CaptureState::Waiting, handle, a->Id, {}, {} };
        g_state->CaptureSlot = slot;
        UI::RequestNextFrame(UI::FrameReason::Input);
        return true;
    }

    void CancelCapture()
    {
        if (!g_state || g_state->Capture.State != CaptureState::Waiting) return;
        g_state->Capture.State = CaptureState::Cancelled;
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    CaptureResult GetCaptureResult() { return g_state ? g_state->Capture : CaptureResult{}; }

    namespace Internal
    {
        State* Create(SArena* permanentArena, const Hooks& hooks)
        {
            State* s = SArena_Push<State>(permanentArena);
            s->Arena = permanentArena;
            s->Actions = SArray_Make<Action>(permanentArena, 64);
            s->PendingOverrides = SArray_Make<PendingOverride>(permanentArena, 8);
            s->Hooks = hooks;
            return s;
        }

        void Bind(State* state) { g_state = state; }
        void LoadBindings(const Json::Value* section, void* ud) { LoadSettings(section, ud); }
        Json::Value SaveBindings(SArena* arena, void* ud) { return SaveSettings(arena, ud); }
        void CompleteRegistration() { g_state->CatalogClosed = true; }
        void BeginFrame() { if (g_state) g_state->CurrentFrame++; }

        ActionHandle ResolveAction(::Input::Key key, u16 modifiers, ::Input::KeyPhase phase)
        {
            if (!g_state) return {};
            ActionHandle best = {};
            i32 bestSpec = -1;
            for (u32 i = 0; i < g_state->Actions.Count; i++)
            {
                const Action& a = g_state->Actions.Data[i];
                if (phase == ::Input::KeyPhase::Repeat && !a.AllowRepeat) continue;
                for (u32 b = 0; b < a.Bindings.Count; b++)
                {
                    const Binding& binding = a.Bindings.Items[b];
                    if (binding.Chord.Key != key || !MatchesModifiers(binding, modifiers)) continue;
                    const i32 spec = (i32)PopCount16(ExpandPrimary(binding.Chord.Modifiers));
                    if (spec > bestSpec) { bestSpec = spec; best = a.Handle; }
                }
            }
            return best;
        }

        bool CaptureEvent(const ::Input::Event& event)
        {
            if (!g_state) return false;
            using ::Input::EventKind;
            using ::Input::KeyPhase;
            auto& held = g_state->CapturedKey;
            const bool waiting = g_state->Capture.State == CaptureState::Waiting;
            if (event.Kind == EventKind::InputReset) held = {};
            if (event.Kind == EventKind::Text) return waiting || held.Value != 0;
            if (event.Kind != EventKind::Key) return false;
            const auto key = event.Key;
            if (event.KeyPhase != KeyPhase::Press)
            {
                if (!held.Value || key != held) return waiting;
                if (event.KeyPhase == KeyPhase::Release) held = {};
                return true;
            }
            held = {};
            if (!waiting || !::Input::IsValidKey(key) || IsModifierKey(key)) return waiting;
            held = key;
            if (key == ::Input::Keys::Escape) { g_state->Capture.State = CaptureState::Cancelled; return true; }
            const ::Input::KeyChord chord = { key, CollapsePrimary(event.Modifiers) };
            const u32 slot = g_state->CaptureSlot;
            Action* a = GetAction(g_state->Capture.Handle);
            BindingChangeResult change = { BindingChangeStatus::UnknownAction };
            if (!a || slot == CaptureAllSlots) change = SetBinding(g_state->Capture.Handle, chord);
            else if (a->Locked) change = { BindingChangeStatus::Locked };
            else
            {
                Binding list[c_maxBindings] = {};
                u32 count = min(a->Bindings.Count, c_maxBindings);
                for (u32 i = 0; i < count; i++) list[i] = a->Bindings.Items[i];
                if (slot < count) { list[slot] = Binding{ chord }; change = ApplyBindings(a, list, count); }
                else if (count < c_maxBindings) { list[count++] = Binding{ chord }; change = ApplyBindings(a, list, count); }
                else change = { BindingChangeStatus::InvalidBinding };
            }
            g_state->Capture.Chord = chord;
            g_state->Capture.Change = change;
            g_state->Capture.State = change.Applied() ? CaptureState::Applied : CaptureState::Rejected;
            return true;
        }

        Command GetCommand(ActionHandle handle)
        {
            return handle && handle.Value <= c_builtinCount ? c_commands[handle.Value - 1].Operation : Command{};
        }

        void RegisterBuiltins()
        {
            for (const auto& def : c_commands)
            {
                Action action = {};
                action.Handle = def.Handle;
                action.Id = def.Id;
                action.Label = def.Label;
                action.DefaultBindings = { def.Keys, def.Keys[1].Chord.Key.Value ? 2u : 1u };
                action.Scope = def.Scope;
                action.AllowRepeat = true;
                action.Locked = def.Handle.Value <= Builtins::Activate.Value;
                if (action.Locked)
                {
                    action.Bindings = action.DefaultBindings;
                    if (FindPending(action.Id)) RequestRepairSave();
                }
                else if (!ApplyPendingOverride(action)) ApplyDefaults(action);
                SArray_Push(&g_state->Actions, action);
            }
        }
    }
}
