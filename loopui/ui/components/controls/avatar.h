#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/image/image.h"

namespace UI::Avatar
{
    enum class Presence : u8
    {
        None = 0,
        Online,
        Away,
        Busy,
        Offline,
    };

    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Glyph>
    {
        ::Image::Handle _Image = {};
        Avatar::Presence _Presence = Avatar::Presence::None;
        u16 _Diameter = 0;
        u8 _Square : 1 = false;

        Options& Image(::Image::Handle image)
        {
            _Image = image;
            return *this;
        }
        Options& Presence(Avatar::Presence presence)
        {
            _Presence = presence;
            return *this;
        }
        Options& Diameter(u16 px)
        {
            _Diameter = px;
            return *this;
        }
        Options& Square(bool v = true)
        {
            _Square = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("avatar");
        struct Data
        {
            SString Name = {};
            SChar Initials[5] = {};
            Avatar::Presence Presence = Avatar::Presence::None;
            bool HasImage = false;
            bool Square = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Result Build(const SChar* id, SString name, const Options& options = {});

    u32 Initials(SString name, SChar (&out)[5]);
}
