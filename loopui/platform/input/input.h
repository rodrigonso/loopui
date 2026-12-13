#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/input/drop.h"

struct SArena;

namespace Input
{
    namespace Modifier
    {
        enum : u16
        {
            Shift = 1 << 0,
            Control = 1 << 1,
            Alt = 1 << 2,
            Super = 1 << 3,
            // Only in stored chords: event masks hold the physical key, so test them with HasPrimaryModifier.
            Primary = 1 << 4,
        };
    }

    enum class KeyCode : u16
    {
        None = 0,

        Backspace,
        Tab,
        Enter,
        Escape,
        Space,
        PageUp,
        PageDown,
        End,
        Home,
        ArrowLeft,
        ArrowUp,
        ArrowRight,
        ArrowDown,
        Insert,
        Delete,

        ShiftLeft,
        ShiftRight,
        ControlLeft,
        ControlRight,
        AltLeft,
        AltRight,
        SuperLeft,
        SuperRight,
        CapsLock,
        NumLock,
        ScrollLock,

        Numpad0,
        Numpad1,
        Numpad2,
        Numpad3,
        Numpad4,
        Numpad5,
        Numpad6,
        Numpad7,
        Numpad8,
        Numpad9,
        NumpadAdd,
        NumpadSubtract,
        NumpadMultiply,
        NumpadDivide,
        NumpadDecimal,
        NumpadEquals,
        NumpadEnter,

        F1,
        F2,
        F3,
        F4,
        F5,
        F6,
        F7,
        F8,
        F9,
        F10,
        F11,
        F12,
        F13,
        F14,
        F15,
        F16,
        F17,
        F18,
        F19,
        F20,
        F21,
        F22,
        F23,
        F24,

        PrintScreen,
        Pause,
        Menu,

        Count,
    };

    struct Key
    {
        static constexpr u32 KeyCodeBit = 0x80000000u;

        u32 Value = 0;

        static constexpr Key FromCode(KeyCode code) { return code == KeyCode::None ? Key{} : Key{ KeyCodeBit | (u32)code }; }

        static constexpr Key Character(u32 scalar) { return Key{ scalar }; }

        constexpr bool IsKeyCode() const { return (Value & KeyCodeBit) != 0; }
        constexpr bool IsCharacter() const { return Value != 0 && !IsKeyCode(); }
        constexpr KeyCode AsKeyCode() const { return IsKeyCode() ? (KeyCode)(Value & ~KeyCodeBit) : KeyCode::None; }
        constexpr u32 AsCharacter() const { return IsCharacter() ? Value : 0; }

        constexpr bool operator==(Key other) const { return Value == other.Value; }
        constexpr bool operator!=(Key other) const { return Value != other.Value; }
    };

    constexpr bool IsUnicodeScalar(u32 value) { return value <= 0x10FFFF && !(value >= 0xD800 && value <= 0xDFFF); }

    constexpr u32 KeyCodeCharacter(KeyCode code)
    {
        if (code == KeyCode::Space) return u' ';
        if (code >= KeyCode::Numpad0 && code <= KeyCode::Numpad9) return u'0' + ((u32)code - (u32)KeyCode::Numpad0);
        switch (code)
        {
        case KeyCode::NumpadAdd:      return u'+';
        case KeyCode::NumpadSubtract: return u'-';
        case KeyCode::NumpadMultiply: return u'*';
        case KeyCode::NumpadDivide:   return u'/';
        case KeyCode::NumpadDecimal:  return u'.';
        case KeyCode::NumpadEquals:   return u'=';
        default:                      return 0;
        }
    }

    constexpr bool IsPrintableText(u32 codePoint, u16 modifiers = 0)
    {
        if (!IsUnicodeScalar(codePoint) || codePoint < 32 || codePoint == 0x7F) return false;
        // Preserve AltGr (Ctrl+Alt on Windows) and macOS Option; drop Ctrl/Super chords like Win32 Ctrl+Space -> ' '.
        const bool hasControl = (modifiers & Modifier::Control) != 0;
        const bool hasAlt = (modifiers & Modifier::Alt) != 0;
        const bool hasSuper = (modifiers & Modifier::Super) != 0;
        return !((hasControl && !hasAlt) || hasSuper);
    }

    constexpr bool IsValidKey(Key key)
    {
        if (key.IsKeyCode())
        {
            const KeyCode code = key.AsKeyCode();
            return code > KeyCode::None && code < KeyCode::Count;
        }
        return key.IsCharacter() && IsUnicodeScalar(key.AsCharacter());
    }

    namespace Keys
    {
        inline constexpr Key Backspace = Key::FromCode(KeyCode::Backspace);
        inline constexpr Key Tab = Key::FromCode(KeyCode::Tab);
        inline constexpr Key Enter = Key::FromCode(KeyCode::Enter);
        inline constexpr Key Escape = Key::FromCode(KeyCode::Escape);
        inline constexpr Key Space = Key::FromCode(KeyCode::Space);
        inline constexpr Key PageUp = Key::FromCode(KeyCode::PageUp);
        inline constexpr Key PageDown = Key::FromCode(KeyCode::PageDown);
        inline constexpr Key End = Key::FromCode(KeyCode::End);
        inline constexpr Key Home = Key::FromCode(KeyCode::Home);
        inline constexpr Key ArrowLeft = Key::FromCode(KeyCode::ArrowLeft);
        inline constexpr Key ArrowUp = Key::FromCode(KeyCode::ArrowUp);
        inline constexpr Key ArrowRight = Key::FromCode(KeyCode::ArrowRight);
        inline constexpr Key ArrowDown = Key::FromCode(KeyCode::ArrowDown);
        inline constexpr Key Insert = Key::FromCode(KeyCode::Insert);
        inline constexpr Key Delete = Key::FromCode(KeyCode::Delete);
        inline constexpr Key ShiftLeft = Key::FromCode(KeyCode::ShiftLeft);
        inline constexpr Key ShiftRight = Key::FromCode(KeyCode::ShiftRight);
        inline constexpr Key ControlLeft = Key::FromCode(KeyCode::ControlLeft);
        inline constexpr Key ControlRight = Key::FromCode(KeyCode::ControlRight);
        inline constexpr Key AltLeft = Key::FromCode(KeyCode::AltLeft);
        inline constexpr Key AltRight = Key::FromCode(KeyCode::AltRight);
        inline constexpr Key SuperLeft = Key::FromCode(KeyCode::SuperLeft);
        inline constexpr Key SuperRight = Key::FromCode(KeyCode::SuperRight);

        constexpr Key Character(u32 scalar) { return Key::Character(scalar); }
    }

    struct KeyChord
    {
        Key Key = {};
        u16 Modifiers = 0;

        constexpr bool operator==(const KeyChord& other) const { return Key == other.Key && Modifiers == other.Modifiers; }
        constexpr bool operator!=(const KeyChord& other) const { return !(*this == other); }
    };

    enum class KeyPhase : u8
    {
        Press,
        Repeat,
        Release,
    };

    enum class PointerButton : u8
    {
        None = 0,
        Left,
        Middle,
        Right,
        Back,
        Forward,
        Count,
    };

    enum class ScrollUnit : u8
    {
        Line,
        Pixel,
    };

    enum class GesturePhase : u8
    {
        None = 0,
        Began,
        Changed,
        Momentum,
        Ended,
        Cancelled,
    };

    struct ScrollDelta
    {
        f32 X = 0;
        f32 Y = 0;
        ScrollUnit Unit = ScrollUnit::Line;
        GesturePhase Phase = GesturePhase::None;
    };

    struct MagnifyDelta
    {
        f32 Delta = 0;
        GesturePhase Phase = GesturePhase::None;
    };

    enum class EventKind : u8
    {
        None = 0,
        MouseMove,
        PointerDown,
        PointerUp,
        Scroll,
        Magnify,
        TouchDown,
        TouchMove,
        TouchUp,
        TouchCancel,
        Text,
        Key,
        Action,
        InputReset,
        DropEnter,
        DropMove,
        DropLeave,
        Drop,
    };

    struct Event
    {
        EventKind Kind = EventKind::None;
        u16 Modifiers = 0;
        Key Key = {};
        u8 IsText : 1 = false;
        KeyPhase KeyPhase = KeyPhase::Press;
        PointerButton PointerButton = PointerButton::None;
        Point32 Position = {};
        f32 ScrollDeltaX = 0;
        f32 ScrollDeltaY = 0;
        ScrollUnit ScrollUnit = ScrollUnit::Line;
        GesturePhase GesturePhase = GesturePhase::None;
        f32 MagnifyDelta = 0;
        u32 TouchId = 0;
        u32 CodePoint = 0;
        // Links a Key Press/Repeat event to any Text events it produces; 0 for Key Release and standalone Text.
        u32 KeyEventId = 0;
        u64 TimestampUs = 0;
        DropSummary DropSummary = {};
        DropPayload* DropPayload = nullptr;

        bool IsPreciseScroll() const { return ScrollUnit == ScrollUnit::Pixel; }
        bool IsMomentum() const { return GesturePhase == GesturePhase::Momentum; }
    };

    inline constexpr u32 LowercaseChar(u32 scalar)
    {
        if (scalar >= u'A' && scalar <= u'Z') return scalar + (u'a' - u'A');
        if (scalar >= 0xC0 && scalar <= 0xDE && scalar != 0xD7) return scalar + 0x20;
        return scalar;
    }

    inline constexpr u32 UppercaseChar(u32 scalar)
    {
        if (scalar >= u'a' && scalar <= u'z') return scalar - (u'a' - u'A');
        if (scalar >= 0xE0 && scalar <= 0xFE && scalar != 0xF7) return scalar - 0x20;
        return scalar;
    }

    bool IsTextKey(Key key, u16 modifiers);

    u32 GetDoubleClickTimeMs();

    u16 GetPrimaryModifier();

    // Ctrl on Windows, Cmd on macOS, in an event's physical mask or a chord's portable one.
    inline bool HasPrimaryModifier(u16 modifiers) { return (modifiers & (GetPrimaryModifier() | Modifier::Primary)) != 0; }

    u16 GetMultiSelectModifier();

    inline bool HasMultiSelectModifier(u16 modifiers)
    {
        const u16 required = GetMultiSelectModifier();
        return required != 0 && (modifiers & required) == required;
    }

    constexpr KeyChord PrimaryChord(Key key, u16 extraModifiers = 0) { return { key, (u16)(Modifier::Primary | extraModifiers) }; }

    const SChar* GetKeyDisplayName(Key key);
    const SChar* GetModifierDisplayName(u16 modifier);
    const SChar* GetKeyChordSeparator();
    u32 GetModifierDisplayOrder(const u16** outOrder);

    const SChar* GetKeyCodeStableName(KeyCode code);
    bool ParseKeyCodeStableName(const SChar* name, KeyCode* outCode);

    inline const SChar* GetKeyChordDisplayName(SArena* arena, KeyChord chord)
    {
        if (!IsValidKey(chord.Key)) return LOOPUI_S("None");

        const SChar* keyName = GetKeyDisplayName(chord.Key);
        if (!keyName) return LOOPUI_S("?");

        constexpr u32 c_capacity = 96;
        SString result = SString_MakeEmpty(arena, c_capacity);
        const SChar* separator = GetKeyChordSeparator();

        const u16* modifierOrder = nullptr;
        const u32 modifierCount = GetModifierDisplayOrder(&modifierOrder);
        for (u32 i = 0; i < modifierCount; i++)
        {
            const u16 modifier = modifierOrder[i];
            if (!(chord.Modifiers & modifier)) continue;
            const SChar* modifierName = GetModifierDisplayName(modifier);
            if (!modifierName) continue;
            SStringInternal::AppendCounted(result, modifierName, (u32)SStr_Length(modifierName));
            SStringInternal::AppendCounted(result, separator, (u32)SStr_Length(separator));
        }

        SStringInternal::AppendCounted(result, keyName, (u32)SStr_Length(keyName));
        return SString_Cstr(result);
    }

}
