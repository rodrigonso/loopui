#include "loopui/pch.h"
#include "loopui/ui/components/badge.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

namespace UI
{
    namespace
    {
        Chrome::Paint ResolveBadgePaint(const BadgeOptions& options)
        {
            Chrome::Emphasis emphasis = options._Variant == BadgeVariant::Accent ? Chrome::Emphasis::Accent
                                        : options._Variant == BadgeVariant::Danger ? Chrome::Emphasis::Danger
                                                                                     : Chrome::Emphasis::Neutral;
            Chrome::Paint paint = Chrome::FillFor(emphasis);

            // Neutral is deliberately quiet — secondary text on a subtle chip — rather than
            // contrasting. The filled variants take what their own fill demands.
            if (emphasis == Chrome::Emphasis::Neutral) paint.Content = Theme::GetColor(Theme::ColorToken::TextSecondary);

            if (options.Style.BackgroundColor)
            {
                paint.Fill = *options.Style.BackgroundColor;
                if (emphasis != Chrome::Emphasis::Neutral) paint.Content = Chrome::ContentOn(paint.Fill);
            }
            return paint;
        }
    } // namespace

    Json::Value BadgeResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        constexpr const SChar* variants[] = { S("neutral"), S("accent"), S("danger") };
        Json::ObjectSet(arena, &value, S("variant"), Json::MakeString(arena, variants[(u8)data.Variant]));
        return value;
    }

    template <typename TResult>
    static TResult BadgeImpl(const SChar* id, SString label, const BadgeOptions& options)
    {
        const Chrome::Paint paint = ResolveBadgePaint(options);

        ComponentSize size = EffectiveComponentSize(options._Size);
        ComponentMetrics metrics = GetComponentMetrics(size);
        Padding pad = metrics.Insets;
        u16 fontSize = options.Text.FontSize.Or(BadgeFontSize(size));
        Color resolvedFontColor = options.Text.FontColor.Or(paint.Content);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(Padding(pad.Left, RowVerticalPadding(size), pad.Right, RowVerticalPadding(size)))
                                      .Horizontal()
                                      .Gap(metrics.Gap)
                                      .Border(ControlBorder())
                                      .BorderColor(paint.Outline)
                                      .JustifyContent(JustifyContent::Center)
                                      .AlignItems(AlignItems::Center)
                                      .CornerRadius(CornerRadius(ControlCornerRadius(size)));

        ElementOptions co = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        co.Style.BackgroundColor = paint.Fill;

        Element& element = BeginContainer<TResult>(id, co);
        element.DataAs<TResult>() = { CopyFrameString(label), options._Variant };
        {
            if (options._LeadingIcon)
            {
                Icon(S("__leading"), options._LeadingIcon, IconOptions{}.FontColor(resolvedFontColor).FontSize(fontSize));
            }

            if (label.Data && label.Data->Length > 0)
            {
                Text(S("__label"), label, TextOptions::Of(options).FontColor(resolvedFontColor).FontSize(fontSize));
            }

            if (options._TrailingIcon)
            {
                Icon(S("__trailing"), options._TrailingIcon, IconOptions{}.FontColor(resolvedFontColor).FontSize(fontSize));
            }
        }
        return MakeResult<TResult>(EndContainer());
    }

    BadgeResult Badge(const SChar* id, SString label, const BadgeOptions& options)
    {
        return BadgeImpl<BadgeResult>(id, label, options);
    }

    namespace
    {
        IconId IconForKey(::Input::Key key)
        {
            switch (key.AsKeyCode())
            {
            case ::Input::KeyCode::Enter:
                return IconId::ReturnKey;
            case ::Input::KeyCode::Tab:
                return IconId::TabKey;
            case ::Input::KeyCode::Backspace:
                return IconId::BackspaceKey;
            case ::Input::KeyCode::ArrowUp:
                return IconId::ArrowUp;
            case ::Input::KeyCode::ArrowDown:
                return IconId::ArrowDown;
            case ::Input::KeyCode::ArrowLeft:
                return IconId::ArrowLeft;
            case ::Input::KeyCode::ArrowRight:
                return IconId::ArrowRight;
            default:
                return IconId::None;
            }
        }

        // Builds a space-joined platform label for the physical modifiers.
        void BuildModifierPrefix(u16 modifiers, SChar (&out)[32])
        {
            out[0] = 0;

            const u16* modifierOrder = nullptr;
            u32 modifierCount = ::Input::GetModifierDisplayOrder(&modifierOrder);

            for (u32 i = 0; i < modifierCount; i++)
            {
                u16 modifier = modifierOrder[i];
                if (!(modifiers & modifier)) continue;
                const SChar* name = ::Input::GetModifierDisplayName(modifier);
                if (!name) continue;
                SStr_Append(out, 32, name);
                SStr_Append(out, 32, S(" "));
            }

            u32 len = (u32)SStr_Length(out);
            if (len > 0) out[len - 1] = 0; // trim trailing separator space
        }

        HotKeyBadgeResult HotKeyBadgeImpl(const SChar* id, const SChar* prefix, IconId keyIcon, const SChar* keyLabel,
            const BadgeOptions& options)
        {
            SArena* frame = GetArena();
            BadgeOptions bo = options;

            if (keyIcon != IconId::None)
            {
                // The Badge container's own Gap separates the prefix text from
                // the icon glyph, so no manual "+"/space joiner is needed here.
                bo.TrailingIcon(keyIcon);
                return BadgeImpl<HotKeyBadgeResult>(id, SString_FromCStr(frame, prefix), bo);
            }

            // No icon for this key — fall back to spelling it out. Since both
            // segments render as one Text run, join them with a plain space
            // instead of the platform chord separator.
            u32 prefixLen = (u32)SStr_Length(prefix);
            u32 keyLen = (u32)SStr_Length(keyLabel);
            u32 combinedCapacity = prefixLen + 1 + keyLen + 1;
            SChar* combined = (SChar*)SArena_Alloc(frame, combinedCapacity * sizeof(SChar), alignof(SChar));
            SStr_Copy(combined, combinedCapacity, prefix);
            if (prefixLen > 0)
            {
                SStr_Append(combined, combinedCapacity, S(" "));
            }
            SStr_Append(combined, combinedCapacity, keyLabel);

            return BadgeImpl<HotKeyBadgeResult>(id, SString_FromCStr(frame, combined), bo);
        }
    } // namespace

    HotKeyBadgeResult HotKeyBadge(const SChar* id, ::Input::KeyChord hotkey, const BadgeOptions& options)
    {
        SChar prefix[32];
        BuildModifierPrefix(hotkey.Modifiers, prefix);

        IconId keyIcon = IconForKey(hotkey.Key);
        const SChar* keyLabel =
            (keyIcon == IconId::None) ? ::Input::GetKeyChordDisplayName(GetArena(), ::Input::KeyChord{ hotkey.Key, 0 }) : nullptr;

        return HotKeyBadgeImpl(id, prefix, keyIcon, keyLabel, options);
    }

    HotKeyBadgeResult HotKeyBadge(const SChar* id, u16 modifiers, const SChar* keyLabel, const BadgeOptions& options)
    {
        SChar prefix[32];
        BuildModifierPrefix(modifiers, prefix);

        return HotKeyBadgeImpl(id, prefix, IconId::None, keyLabel, options);
    }
}
