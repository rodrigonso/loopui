#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/image/image.h"

namespace UI
{
    // A small dot on the avatar's edge for whether the person is around.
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
        u16 _Diameter = 0; // pixels; 0 = from the component size
        u8 _Square : 1 = false;

        // A picture to show instead of the initials, cropped to fill the shape. An invalid
        // handle shows the initials.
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
        // A rounded square rather than a circle, for things that are not people: a team, a bot.
        AvatarOptions& Square(bool v = true)
        {
            _Square = v;
            return *this;
        }
    };

    struct AvatarResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("avatar");
        struct Data
        {
            SString Name = {};
            SChar Initials[5] = {}; // up to two letters, each possibly a surrogate pair
            AvatarPresence Presence = AvatarPresence::None;
            bool HasImage = false;
            bool Square = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A person's picture, or their initials on a colour picked from their name, so the same name
    // always gets the same colour. A blank name shows a person glyph.
    AvatarResult Avatar(const SChar* id, SString name, const AvatarOptions& options = {});

    // The first letter of the name's first and last words, upper-cased (ASCII and Latin-1):
    // "Ada Lovelace" is "AL", "grace" is "G". Writes a terminated string to out and returns
    // its length, 0 for a name with no words.
    u32 AvatarInitials(SString name, SChar (&out)[5]);
}
