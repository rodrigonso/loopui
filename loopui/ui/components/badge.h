#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class BadgeVariant : u8
    {
        Neutral = 0,
        Accent,
        Danger,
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
        static constexpr const SChar* TypeName = LOOPUI_S("badge");
        struct Data
        {
            SString Label = {};
            BadgeVariant Variant = BadgeVariant::Neutral;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct HotKeyBadgeResult : BadgeResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("hotKeyBadge");
    };

    BadgeResult Badge(const SChar* id, SString label, const BadgeOptions& options = {});

    HotKeyBadgeResult HotKeyBadge(const SChar* id, ::Input::KeyChord hotkey, const BadgeOptions& options = {});

    HotKeyBadgeResult HotKeyBadge(const SChar* id, u16 modifiers, const SChar* keyLabel, const BadgeOptions& options = {});
}
