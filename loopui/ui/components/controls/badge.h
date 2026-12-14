#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/core/types/sstring.h"

namespace UI::Badge
{
    enum class Variant : u8
    {
        Neutral = 0,
        Accent,
        Danger,
        Success,
        Warning,
        Info,
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl>
    {
        Badge::Variant _Variant = Badge::Variant::Neutral;
        Icons::Icon _LeadingIcon = {};
        Icons::Icon _TrailingIcon = {};
        u8 _Dot : 1 = false;

        Options& Variant(Badge::Variant v)
        {
            _Variant = v;
            return *this;
        }
        Options& Neutral()
        {
            _Variant = Badge::Variant::Neutral;
            return *this;
        }
        Options& Accent()
        {
            _Variant = Badge::Variant::Accent;
            return *this;
        }
        Options& Danger()
        {
            _Variant = Badge::Variant::Danger;
            return *this;
        }
        Options& Success()
        {
            _Variant = Badge::Variant::Success;
            return *this;
        }
        Options& Warning()
        {
            _Variant = Badge::Variant::Warning;
            return *this;
        }
        Options& Info()
        {
            _Variant = Badge::Variant::Info;
            return *this;
        }
        Options& Dot(bool v = true)
        {
            _Dot = v;
            return *this;
        }
        Options& LeadingIcon(Icons::Icon i)
        {
            _LeadingIcon = i;
            return *this;
        }
        Options& TrailingIcon(Icons::Icon i)
        {
            _TrailingIcon = i;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("badge");
        struct Data
        {
            SString Label = {};
            Badge::Variant Variant = Badge::Variant::Neutral;
            bool Dot = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct HotKeyResult : Result
    {
        static constexpr const SChar* TypeName = LOOPUI_S("hotKeyBadge");
    };

    Result Build(const SChar* id, SString label, const Options& options = {});

    Result BuildCount(const SChar* id, u32 count, u32 maxCount = 99, const Options& options = {});

    HotKeyResult BuildHotKey(const SChar* id, ::Input::KeyChord hotkey, const Options& options = {});

    HotKeyResult BuildHotKey(const SChar* id, u16 modifiers, const SChar* keyLabel, const Options& options = {});
}
