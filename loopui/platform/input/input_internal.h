#pragma once
#include "loopui/platform/input/input.h"

struct SArena;

namespace Input::Internal
{
    // Shared by platform binding tables and the UI action catalog.
    namespace ActionIds
    {
        inline constexpr const SChar* MoveCharacterPrevious = S("edit.moveCharacterPrevious");
        inline constexpr const SChar* MoveCharacterNext = S("edit.moveCharacterNext");
        inline constexpr const SChar* MoveWordPrevious = S("edit.moveWordPrevious");
        inline constexpr const SChar* MoveWordNext = S("edit.moveWordNext");
        inline constexpr const SChar* MoveLineStart = S("edit.moveLineStart");
        inline constexpr const SChar* MoveLineEnd = S("edit.moveLineEnd");
        inline constexpr const SChar* MoveDocumentStart = S("edit.moveDocumentStart");
        inline constexpr const SChar* MoveDocumentEnd = S("edit.moveDocumentEnd");
        inline constexpr const SChar* MoveUp = S("edit.moveUp");
        inline constexpr const SChar* MoveDown = S("edit.moveDown");
        inline constexpr const SChar* MovePageUp = S("edit.movePageUp");
        inline constexpr const SChar* MovePageDown = S("edit.movePageDown");
        inline constexpr const SChar* DeleteCharacterPrevious = S("edit.deleteCharacterPrevious");
        inline constexpr const SChar* DeleteCharacterNext = S("edit.deleteCharacterNext");
        inline constexpr const SChar* DeleteWordPrevious = S("edit.deleteWordPrevious");
        inline constexpr const SChar* DeleteWordNext = S("edit.deleteWordNext");
        inline constexpr const SChar* Copy = S("edit.copy");
        inline constexpr const SChar* Cut = S("edit.cut");
        inline constexpr const SChar* Paste = S("edit.paste");
        inline constexpr const SChar* SelectAll = S("edit.selectAll");
        inline constexpr const SChar* Undo = S("edit.undo");
        inline constexpr const SChar* Redo = S("edit.redo");
        inline constexpr const SChar* Accept = S("edit.accept");
        inline constexpr const SChar* Cancel = S("edit.cancel");

        inline constexpr const SChar* NewTab = S("tabs.new");
        inline constexpr const SChar* CloseTab = S("tabs.close");
        inline constexpr const SChar* NextTab = S("tabs.next");
        inline constexpr const SChar* PreviousTab = S("tabs.previous");
        inline constexpr const SChar* SelectTab1 = S("tabs.select1");
        inline constexpr const SChar* SelectTab2 = S("tabs.select2");
        inline constexpr const SChar* SelectTab3 = S("tabs.select3");
        inline constexpr const SChar* SelectTab4 = S("tabs.select4");
        inline constexpr const SChar* SelectTab5 = S("tabs.select5");
        inline constexpr const SChar* SelectTab6 = S("tabs.select6");
        inline constexpr const SChar* SelectTab7 = S("tabs.select7");
        inline constexpr const SChar* SelectTab8 = S("tabs.select8");
        inline constexpr const SChar* SelectTab9 = S("tabs.select9");
    }

    // An action id may repeat when the platform provides alternate chords.
    struct PlatformBinding
    {
        const SChar* ActionId = nullptr;
        KeyChord Chord = {};
        // Canonical modifiers tolerated in addition to Chord.Modifiers.
        u16 OptionalModifiers = 0;
        // Raw physical modifiers that prevent this binding from matching.
        u16 ForbiddenModifiers = 0;
    };

    u32 GetPlatformBindings(const PlatformBinding** outBindings);

    // The system clipboard, which only a window host touches: it provides it to its context, and
    // app and UI code use Runtime::Clipboard, which goes through the host.
    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
