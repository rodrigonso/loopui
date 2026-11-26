#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/image/image.h"

namespace UI
{
    enum class AvatarPresence : u8
    {
        None = 0,
        Online,
        Away,
        Busy,
        Offline,
    };

    struct AvatarOptions : ElementOptions
    {
        S_UI_NO_FACE_BUILDERS
        S_UI_NO_PARAGRAPH_BUILDERS
        S_UI_BOX_BUILDERS(AvatarOptions)
        S_UI_PLACE_BUILDERS(AvatarOptions)
        S_UI_SURFACE_BUILDERS(AvatarOptions)
        S_UI_GLYPH_BUILDERS(AvatarOptions)
        S_UI_INTERACTION_BUILDERS(AvatarOptions)
        S_UI_SIZE_BUILDERS(AvatarOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        ::Image::Handle _Image = {};
        AvatarPresence _Presence = AvatarPresence::None;
        u16 _Diameter = 0;
        u8 _Square : 1 = false;

        AvatarOptions& Image(::Image::Handle image)
        {
            _Image = image;
            return *this;
        }
        AvatarOptions& Presence(AvatarPresence presence)
        {
            _Presence = presence;
            return *this;
        }
        AvatarOptions& Diameter(u16 px)
        {
            _Diameter = px;
            return *this;
        }
        AvatarOptions& Square(bool v = true)
        {
            _Square = v;
            return *this;
        }
    };

    struct AvatarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("avatar");
        struct Data
        {
            SString Name = {};
            SChar Initials[5] = {};
            AvatarPresence Presence = AvatarPresence::None;
            bool HasImage = false;
            bool Square = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    AvatarResult Avatar(const SChar* id, SString name, const AvatarOptions& options = {});

    u32 AvatarInitials(SString name, SChar (&out)[5]);
}
