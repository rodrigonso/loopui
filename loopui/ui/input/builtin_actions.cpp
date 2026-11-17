#include "loopui/pch.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/platform/input/input_internal.h"

namespace UI::Input::Builtins
{
    namespace
    {
        namespace Ids = ::Input::Internal::ActionIds;

        // Bare navigation and editing keys tolerate Shift and the platform's primary
        // modifier. Other window-system modifiers must not fall through to the bare action.
        constexpr u16 c_plainOptional = ::Input::Modifier::Shift | ::Input::Modifier::Primary;
        constexpr u16 c_plainForbidden = ::Input::Modifier::Alt | (S_PLATFORM_WINDOWS ? ::Input::Modifier::Super : 0);

        constexpr Binding Plain(::Input::Key key) { return { { key, 0 }, c_plainOptional, c_plainForbidden }; }

        constexpr ActionSemantics Navigate(Unit unit, i8 dx, i8 dy) { return { Semantic::Navigate, EditOp::None, unit, dx, dy }; }

        constexpr ActionSemantics Edit(EditOp op, Unit unit = Unit::Char, i8 dx = 0) { return { Semantic::Edit, op, unit, dx, 0 }; }

        // Focus activation rejects repeats by key phase; other consumers receive them.
        ActionOptions Builtin(const SChar* label, ActionScope scope, ActionSemantics semantics)
        {
            return ActionOptions{}.Label(label).Scope(scope).Semantics(semantics).AllowRepeat().Locked();
        }

        ActionHandle Platform(const SChar* id, const SChar* label, ActionSemantics semantics)
        {
            return RegisterAction(id, Builtin(label, ActionScope::ActiveElement, semantics).PlatformDefaults());
        }

        ActionHandle PlatformNavRoot(const SChar* id, const SChar* label)
        {
            return RegisterAction(id, Builtin(label, ActionScope::NavRoot, {}).PlatformDefaults());
        }

        ActionHandle Portable(const SChar* id, const SChar* label, ::Input::Key key, ActionSemantics semantics)
        {
            return RegisterAction(id, Builtin(label, ActionScope::ActiveElement, semantics).Default(Plain(key)));
        }
    } // namespace

    const Handles& Get() { return Internal::BuiltinHandles(); }

    void RegisterAll()
    {
        Handles& h = Internal::BuiltinHandles();

        // -- Caret movement -------------------------------------------------------------
        // Bare arrows also drive focus navigation when no element owns keyboard input, so
        // they are registered once here rather than duplicated as separate nav actions.
        h.MoveCharacterPrevious = Portable(Ids::MoveCharacterPrevious, S("Move left"), ::Input::Keys::ArrowLeft, Navigate(Unit::Char, -1, 0));
        h.MoveCharacterNext = Portable(Ids::MoveCharacterNext, S("Move right"), ::Input::Keys::ArrowRight, Navigate(Unit::Char, 1, 0));
        h.MoveUp = Portable(Ids::MoveUp, S("Move up"), ::Input::Keys::ArrowUp, Navigate(Unit::Char, 0, -1));
        h.MoveDown = Portable(Ids::MoveDown, S("Move down"), ::Input::Keys::ArrowDown, Navigate(Unit::Char, 0, 1));
        h.MovePageUp = Portable(Ids::MovePageUp, S("Move up one page"), ::Input::Keys::PageUp, Navigate(Unit::Page, 0, -1));
        h.MovePageDown = Portable(Ids::MovePageDown, S("Move down one page"), ::Input::Keys::PageDown, Navigate(Unit::Page, 0, 1));

        h.MoveWordPrevious = Platform(Ids::MoveWordPrevious, S("Move to previous word"), Navigate(Unit::Word, -1, 0));
        h.MoveWordNext = Platform(Ids::MoveWordNext, S("Move to next word"), Navigate(Unit::Word, 1, 0));
        h.MoveLineStart = Platform(Ids::MoveLineStart, S("Move to line start"), Navigate(Unit::Line, -1, 0));
        h.MoveLineEnd = Platform(Ids::MoveLineEnd, S("Move to line end"), Navigate(Unit::Line, 1, 0));
        h.MoveDocumentStart = Platform(Ids::MoveDocumentStart, S("Move to start"), Navigate(Unit::Document, -1, 0));
        h.MoveDocumentEnd = Platform(Ids::MoveDocumentEnd, S("Move to end"), Navigate(Unit::Document, 1, 0));

        // -- Text mutation --------------------------------------------------------------
        h.DeleteCharacterPrevious = Portable(Ids::DeleteCharacterPrevious, S("Delete backwards"), ::Input::Keys::Backspace, Edit(EditOp::Delete, Unit::Char, -1));
        h.DeleteCharacterNext = Portable(Ids::DeleteCharacterNext, S("Delete forwards"), ::Input::Keys::Delete, Edit(EditOp::Delete, Unit::Char, 1));
        h.DeleteWordPrevious = Platform(Ids::DeleteWordPrevious, S("Delete previous word"), Edit(EditOp::Delete, Unit::Word, -1));
        h.DeleteWordNext = Platform(Ids::DeleteWordNext, S("Delete next word"), Edit(EditOp::Delete, Unit::Word, 1));

        h.Copy = Platform(Ids::Copy, S("Copy"), Edit(EditOp::Copy));
        h.Cut = Platform(Ids::Cut, S("Cut"), Edit(EditOp::Cut));
        h.Paste = Platform(Ids::Paste, S("Paste"), Edit(EditOp::Paste));
        h.SelectAll = Platform(Ids::SelectAll, S("Select all"), Edit(EditOp::SelectAll));
        h.Undo = Platform(Ids::Undo, S("Undo"), Edit(EditOp::Undo));
        h.Redo = Platform(Ids::Redo, S("Redo"), Edit(EditOp::Redo));

        // -- Confirmation and dismissal -------------------------------------------------
        // Both straddle the focused element and focus navigation: an active editor submits on
        // Enter, while navigation reads the same press as activation when nothing is active.
        h.Accept = Portable(Ids::Accept, S("Confirm"), ::Input::Keys::Enter, { Semantic::Accept });
        h.Cancel = Portable(Ids::Cancel, S("Cancel"), ::Input::Keys::Escape, { Semantic::Cancel });

        // -- Focus navigation -----------------------------------------------------------
        // Tab is gated against the primary and window modifiers so the platform's own window
        // and application switching never reads as focus movement.
        constexpr u16 c_tabForbidden = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;

        h.FocusNext = RegisterAction(S("nav.focusNext"), Builtin(S("Focus next"), ActionScope::NavRoot, {})
                                                             .Reservation(KeyboardReservation::FocusNav)
                                                             .Default(Binding{ { ::Input::Keys::Tab, 0 }, 0, c_tabForbidden }));
        h.FocusPrevious = RegisterAction(S("nav.focusPrevious"),
            Builtin(S("Focus previous"), ActionScope::NavRoot, {})
                .Reservation(KeyboardReservation::FocusNav)
                .Default(Binding{ { ::Input::Keys::Tab, ::Input::Modifier::Shift }, 0, c_tabForbidden }));
        h.Activate = RegisterAction(S("nav.activate"), Builtin(S("Activate"), ActionScope::NavRoot, {})
                                                           .Reservation(KeyboardReservation::Activate)
                                                           .Default(Plain(::Input::Keys::Space)));
        h.ReleaseKeyboardCapture = RegisterAction(S("nav.releaseKeyboardCapture"), Builtin(S("Release keyboard capture"), ActionScope::NavRoot, {})
                                                                .Reservation(KeyboardReservation::Always)
                                                                .Locked(false)
                                                                .Default(Binding{ { ::Input::Key::FromCode(::Input::KeyCode::F6), 0 } }));

        h.ReorderPrevious = RegisterAction(S("item.reorderPrevious"), Builtin(S("Move item up"), ActionScope::ActiveElement, {}).Locked(false).Default(::Input::KeyChord{ ::Input::Keys::ArrowUp, ::Input::Modifier::Alt }));
        h.ReorderNext = RegisterAction(S("item.reorderNext"), Builtin(S("Move item down"), ActionScope::ActiveElement, {}).Locked(false).Default(::Input::KeyChord{ ::Input::Keys::ArrowDown, ::Input::Modifier::Alt }));

        // -- Tab management -------------------------------------------------------------
        h.NewTab = PlatformNavRoot(Ids::NewTab, S("New tab"));
        h.CloseTab = PlatformNavRoot(Ids::CloseTab, S("Close tab"));
        h.NextTab = PlatformNavRoot(Ids::NextTab, S("Next tab"));
        h.PreviousTab = PlatformNavRoot(Ids::PreviousTab, S("Previous tab"));

        constexpr const SChar* c_selectTabIds[] = {
            Ids::SelectTab1,
            Ids::SelectTab2,
            Ids::SelectTab3,
            Ids::SelectTab4,
            Ids::SelectTab5,
            Ids::SelectTab6,
            Ids::SelectTab7,
            Ids::SelectTab8,
            Ids::SelectTab9,
        };
        constexpr const SChar* c_selectTabLabels[] = {
            S("Select tab 1"),
            S("Select tab 2"),
            S("Select tab 3"),
            S("Select tab 4"),
            S("Select tab 5"),
            S("Select tab 6"),
            S("Select tab 7"),
            S("Select tab 8"),
            S("Select last tab"),
        };
        constexpr u32 c_selectTabIdCount = (u32)(sizeof(c_selectTabIds) / sizeof(c_selectTabIds[0]));
        constexpr u32 c_selectTabLabelCount = (u32)(sizeof(c_selectTabLabels) / sizeof(c_selectTabLabels[0]));
        constexpr u32 c_selectTabHandleCount = (u32)(sizeof(h.SelectTab) / sizeof(h.SelectTab[0]));
        static_assert(c_selectTabIdCount == c_selectTabHandleCount);
        static_assert(c_selectTabLabelCount == c_selectTabHandleCount);
        for (u32 i = 0; i < c_selectTabHandleCount; i++)
        {
            h.SelectTab[i] = PlatformNavRoot(c_selectTabIds[i], c_selectTabLabels[i]);
        }
    }
}

namespace UI::Input::Internal
{
    void RegisterBuiltins() { Builtins::RegisterAll(); }
}
