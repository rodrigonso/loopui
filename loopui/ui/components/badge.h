#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class BadgeVariant : u8
    {
        Neutral = 0, // muted fill, secondary text, quiet edge: key caps and hints
        Accent,      // Chrome::Emphasis::Accent
        Danger,      // Chrome::Emphasis::Danger
    };

    struct BadgeOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(BadgeOptions)
        S_UI_PLACE_BUILDERS(BadgeOptions)
        S_UI_SURFACE_BUILDERS(BadgeOptions)
        S_UI_TEXT_BUILDERS(BadgeOptions)
        S_UI_INTERACTION_BUILDERS(BadgeOptions)
        S_UI_SIZE_BUILDERS(BadgeOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        BadgeVariant _Variant = BadgeVariant::Neutral;
        Icons::Icon _LeadingIcon = {};
        Icons::Icon _TrailingIcon = {};

        BadgeOptions& Variant(BadgeVariant v)
        {
            _Variant = v;
            return *this;
        }
        BadgeOptions& Neutral()
        {
            _Variant = BadgeVariant::Neutral;
            return *this;
        }
        BadgeOptions& Accent()
        {
            _Variant = BadgeVariant::Accent;
            return *this;
        }
        BadgeOptions& Danger()
        {
            _Variant = BadgeVariant::Danger;
            return *this;
        }
        BadgeOptions& LeadingIcon(Icons::Icon i)
        {
            _LeadingIcon = i;
            return *this;
        }
        BadgeOptions& TrailingIcon(Icons::Icon i)
        {
            _TrailingIcon = i;
            return *this;
        }
    };

    struct BadgeResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("badge");
        struct Data
        {
            SString Label = {};
            BadgeVariant Variant = BadgeVariant::Neutral;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct HotKeyBadgeResult : BadgeResult
    {
        static constexpr const SChar* TypeName = S("hotKeyBadge");
    };

    // A small, non-interactive pill used for status tags and hints (e.g.
    // keyboard-shortcut key-caps). Supports the standard ComponentSize scale
    // via .Small()/.Large(), and an optional Prefix/Suffix icon glyph.
    BadgeResult Badge(const SChar* id, SString label, const BadgeOptions& options = {});

    // Renders a physical key chord using platform modifier names. The main key is swapped
    // for an icon when one exists (Enter/Tab/Backspace/arrows).
    HotKeyBadgeResult HotKeyBadge(const SChar* id, ::Input::KeyChord hotkey, const BadgeOptions& options = {});

    // Same as above, but for compound/non-VK key labels that don't map to a
    // single physical key (e.g. a tab-switch range hotkey shown as "1-9").
    HotKeyBadgeResult HotKeyBadge(const SChar* id, u16 modifiers, const SChar* keyLabel, const BadgeOptions& options = {});
}
