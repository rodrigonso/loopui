#pragma once
#include "loopui/platform/input/input.h"

struct SArena;

namespace Input::Internal
{
    namespace ActionIds
    {
        inline constexpr const SChar* MoveCharacterPrevious = LOOPUI_S("edit.moveCharacterPrevious");
        inline constexpr const SChar* MoveCharacterNext = LOOPUI_S("edit.moveCharacterNext");
        inline constexpr const SChar* MoveWordPrevious = LOOPUI_S("edit.moveWordPrevious");
        inline constexpr const SChar* MoveWordNext = LOOPUI_S("edit.moveWordNext");
        inline constexpr const SChar* MoveLineStart = LOOPUI_S("edit.moveLineStart");
        inline constexpr const SChar* MoveLineEnd = LOOPUI_S("edit.moveLineEnd");
        inline constexpr const SChar* MoveDocumentStart = LOOPUI_S("edit.moveDocumentStart");
        inline constexpr const SChar* MoveDocumentEnd = LOOPUI_S("edit.moveDocumentEnd");
        inline constexpr const SChar* MoveUp = LOOPUI_S("edit.moveUp");
        inline constexpr const SChar* MoveDown = LOOPUI_S("edit.moveDown");
        inline constexpr const SChar* MovePageUp = LOOPUI_S("edit.movePageUp");
        inline constexpr const SChar* MovePageDown = LOOPUI_S("edit.movePageDown");
        inline constexpr const SChar* DeleteCharacterPrevious = LOOPUI_S("edit.deleteCharacterPrevious");
        inline constexpr const SChar* DeleteCharacterNext = LOOPUI_S("edit.deleteCharacterNext");
        inline constexpr const SChar* DeleteWordPrevious = LOOPUI_S("edit.deleteWordPrevious");
        inline constexpr const SChar* DeleteWordNext = LOOPUI_S("edit.deleteWordNext");
        inline constexpr const SChar* Copy = LOOPUI_S("edit.copy");
        inline constexpr const SChar* Cut = LOOPUI_S("edit.cut");
        inline constexpr const SChar* Paste = LOOPUI_S("edit.paste");
        inline constexpr const SChar* SelectAll = LOOPUI_S("edit.selectAll");
        inline constexpr const SChar* Undo = LOOPUI_S("edit.undo");
        inline constexpr const SChar* Redo = LOOPUI_S("edit.redo");
        inline constexpr const SChar* Accept = LOOPUI_S("edit.accept");
        inline constexpr const SChar* Cancel = LOOPUI_S("edit.cancel");

        inline constexpr const SChar* NewTab = LOOPUI_S("tabs.new");
        inline constexpr const SChar* CloseTab = LOOPUI_S("tabs.close");
        inline constexpr const SChar* NextTab = LOOPUI_S("tabs.next");
        inline constexpr const SChar* PreviousTab = LOOPUI_S("tabs.previous");
        inline constexpr const SChar* SelectTab1 = LOOPUI_S("tabs.select1");
        inline constexpr const SChar* SelectTab2 = LOOPUI_S("tabs.select2");
        inline constexpr const SChar* SelectTab3 = LOOPUI_S("tabs.select3");
        inline constexpr const SChar* SelectTab4 = LOOPUI_S("tabs.select4");
        inline constexpr const SChar* SelectTab5 = LOOPUI_S("tabs.select5");
        inline constexpr const SChar* SelectTab6 = LOOPUI_S("tabs.select6");
        inline constexpr const SChar* SelectTab7 = LOOPUI_S("tabs.select7");
        inline constexpr const SChar* SelectTab8 = LOOPUI_S("tabs.select8");
        inline constexpr const SChar* SelectTab9 = LOOPUI_S("tabs.select9");
    }

    struct PlatformBinding
    {
        const SChar* ActionId = nullptr;
        KeyChord Chord = {};
        u16 OptionalModifiers = 0;
        u16 ForbiddenModifiers = 0;
    };

    u32 GetPlatformBindings(const PlatformBinding** outBindings);

    // The scalar's lowercase form, as key events report a cased letter: lowercase, with Shift.
    u32 LowercaseCharacter(u32 scalar);

    namespace Clipboard
    {
        bool SetText(const SChar* text, u32 length);
        SChar* GetText(SArena* arena, u32* outLength);
    }
}
