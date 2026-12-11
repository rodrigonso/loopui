#include "loopui/pch.h"
#include "loopui/ui/components/controls/avatar.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        constexpr u16 c_diameterDesign[(u32)ComponentSize::Count] = { 24, 32, 40 };

        constexpr Theme::Accent c_palette[] = {
            Theme::Accent::Blue,
            Theme::Accent::Violet,
            Theme::Accent::Green,
            Theme::Accent::Amber,
            Theme::Accent::Orange,
            Theme::Accent::Coral,
            Theme::Accent::Rose,
        };

        constexpr f32 c_letterScale = 0.4f;
        constexpr f32 c_dotScale = 0.3f;

        SChar ToUpperLatin1(SChar c)
        {
            if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return (SChar)(c - 0x20);
            return SChar_ToUpperAscii(c);
        }

        u32 AppendLetter(const SChar* text, u32 length, u32 at, SChar* out, u32 written)
        {
            out[written++] = ToUpperLatin1(text[at]);
            if (SChar_IsHighSurrogate(text[at]) && at + 1 < length && SChar_IsLowSurrogate(text[at + 1])) out[written++] = text[at + 1];
            return written;
        }

        u32 HashName(SString name)
        {
            u32 hash = 2166136261u;
            if (SString_IsEmpty(name)) return hash;
            const SChar* text = SString_Cstr(name);
            const u32 length = SString_Length(name);
            for (u32 i = 0; i < length; i++)
            {
                hash ^= (u32)text[i];
                hash *= 16777619u;
            }
            return hash;
        }

        Color PresenceColor(AvatarPresence presence)
        {
            switch (presence)
            {
            case AvatarPresence::Online:
                return Theme::GetColor(Theme::ColorToken::Success);
            case AvatarPresence::Away:
                return Theme::GetColor(Theme::ColorToken::Warning);
            case AvatarPresence::Busy:
                return Theme::GetColor(Theme::ColorToken::Danger);
            default:
                return Theme::GetColor(Theme::ColorToken::TextMuted);
            }
        }

        void RenderAvatarForeground(Element* element)
        {
            DefaultRenderForeground(element);

            const auto* d = &element->DataAs<AvatarResult>();
            if (d->Presence == AvatarPresence::None) return;

            const Rect32 box = element->Geometry.BorderRect;
            const f32 w = (f32)(box.Right - box.Left);
            const f32 h = (f32)(box.Bottom - box.Top);
            const f32 diameter = w < h ? w : h;
            if (diameter <= 0.0f) return;

            const f32 dot = diameter * c_dotScale * 0.5f;
            const f32 ring = (f32)Sp(Theme::Spacing::XXS);
            const f32 cx = (f32)box.Right - dot - ring * 0.5f;
            const f32 cy = (f32)box.Bottom - dot - ring * 0.5f;
            Renderer::FillEllipse(cx, cy, dot + ring, dot + ring, Theme::GetColor(Theme::ColorToken::Background));
            Renderer::FillEllipse(cx, cy, dot, dot, PresenceColor(d->Presence));
        }
    }

    u32 AvatarInitials(SString name, SChar (&out)[5])
    {
        out[0] = 0;
        if (SString_IsEmpty(name)) return 0;
        const SChar* text = SString_Cstr(name);
        const u32 length = SString_Length(name);

        u32 first = length;
        u32 last = length;
        for (u32 i = 0; i < length; i++)
        {
            if (SChar_IsSpaceAscii(text[i])) continue;
            if (i == 0 || SChar_IsSpaceAscii(text[i - 1]))
            {
                if (first == length) first = i;
                else last = i;
            }
        }
        if (first == length) return 0;

        u32 written = AppendLetter(text, length, first, out, 0);
        if (last != length) written = AppendLetter(text, length, last, out, written);
        out[written] = 0;
        return written;
    }

    Json::Value AvatarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        constexpr const SChar* presences[] = { S("none"), S("online"), S("away"), S("busy"), S("offline") };
        Json::ObjectSet(arena, &value, S("name"), CaptureString(arena, data.Name));
        Json::ObjectSet(arena, &value, S("initials"), Json::MakeString(arena, data.Initials));
        Json::ObjectSet(arena, &value, S("presence"), Json::MakeString(arena, presences[(u8)data.Presence]));
        Json::ObjectSet(arena, &value, S("image"), Json::MakeBool(data.HasImage));
        Json::ObjectSet(arena, &value, S("square"), Json::MakeBool(data.Square));
        return value;
    }

    AvatarResult Avatar(const SChar* id, SString name, const AvatarOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const u16 diameter = options._Diameter ? options._Diameter : Sp(c_diameterDesign[(u32)size]);
        const bool hasImage = ::Image::GetStatus(options._Image) == ::Image::Status::Ready;
        const u16 radius = options._Square ? SquareCornerRadius((f32)diameter) : (u16)(diameter / 2);

        const Theme::AccentSwatch swatch = Theme::GetAccentSwatch(c_palette[HashName(name) % (sizeof(c_palette) / sizeof(c_palette[0]))]);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizePixels(diameter))
                                      .Height(SizePixels(diameter))
                                      .Padding(Padding(0))
                                      .Row()
                                      .JustifyContent(JustifyContent::Center)
                                      .AlignItems(AlignItems::Center)
                                      .FlexShrink(0)
                                      .BorderRadius(BorderRadius(radius));
        if (!hasImage) defaults.BackgroundColor(swatch.Fill);

        ElementOptions co = MergeElementOptions(options, defaults);
        co.Style.RenderForeground = RenderAvatarForeground;

        Element& element = BeginContainer<AvatarResult>(id, co);
        auto* d = &element.DataAs<AvatarResult>();
        *d = { CopyFrameString(name), {}, options._Presence, hasImage, (bool)options._Square };
        const u32 initials = AvatarInitials(name, d->Initials);
        {
            const u16 letterSize = options.Text.FontSize.Or((u16)((f32)diameter * c_letterScale + 0.5f));
            const Color content = options.Text.FontColor.Or(swatch.Foreground);
            if (hasImage)
            {
                Image(S("__image"), options._Image,
                    ImageOptions{}.Fit(ImageFit::Cover).Width(SizeFill()).Height(SizeFill()).BorderRadius(BorderRadius(radius)));
            }
            else if (initials > 0)
            {
                Text(S("__initials"), SString_FromCStr(GetArena(), d->Initials),
                    TextOptions{}.FontSize(letterSize).Bold().FontColor(content).TextWrap(TextWrap::NoWrap));
            }
            else
            {
                Icon(S("__icon"), IconId::Contact, IconOptions{}.FontSize(letterSize).FontColor(content));
            }
        }
        return MakeResult<AvatarResult>(EndContainer());
    }
}
