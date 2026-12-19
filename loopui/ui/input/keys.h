#pragma once
#include "loopui/platform/input/input.h"

struct SArena;

namespace Input
{
    struct KeyChord
    {
        Key Key = {};
        u16 Modifiers = 0;

        constexpr bool operator==(const KeyChord& other) const { return Key == other.Key && Modifiers == other.Modifiers; }
        constexpr bool operator!=(const KeyChord& other) const { return !(*this == other); }
    };

    constexpr KeyChord PrimaryChord(Key key, u16 extraModifiers = 0) { return { key, (u16)(Modifier::Primary | extraModifiers) }; }

    const SChar* GetKeyDisplayName(Key key);
    const SChar* GetKeyCodeStableName(KeyCode code);
    bool ParseKeyCodeStableName(const SChar* name, KeyCode* outCode);
    const SChar* GetKeyChordDisplayName(SArena* arena, KeyChord chord);
}
