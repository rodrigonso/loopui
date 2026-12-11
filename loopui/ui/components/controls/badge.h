#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class BadgeVariant : u8
    {
        Neutral = 0,
        Accent,
        Danger,
        Success,
        Warning,
        Info,
    };

    struct BadgeOptions : OptionsBase<BadgeOptions, OptionCap::TextControl>
    {
        BadgeVariant _Variant = BadgeVariant::Neutral;
        Icons::Icon _LeadingIcon = {};
        Icons::Icon _TrailingIcon = {};
        u8 _Dot : 1 = false;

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
        BadgeOptions& Success()
        {
            _Variant = BadgeVariant::Success;
            return *this;
        }
        BadgeOptions& Warning()
        {
            _Variant = BadgeVariant::Warning;
            return *this;
        }
        BadgeOptions& Info()
        {
            _Variant = BadgeVariant::Info;
            return *this;
        }
        BadgeOptions& Dot(bool v = true)
        {
            _Dot = v;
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
            bool Dot = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct HotKeyBadgeResult : BadgeResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("hotKeyBadge");
    };

    BadgeResult Badge(const SChar* id, SString label, const BadgeOptions& options = {});

    BadgeResult BadgeCount(const SChar* id, u32 count, u32 maxCount = 99, const BadgeOptions& options = {});

    HotKeyBadgeResult HotKeyBadge(const SChar* id, ::Input::KeyChord hotkey, const BadgeOptions& options = {});

    HotKeyBadgeResult HotKeyBadge(const SChar* id, u16 modifiers, const SChar* keyLabel, const BadgeOptions& options = {});
}
