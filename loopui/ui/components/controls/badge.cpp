#include "loopui/pch.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        constexpr u16 c_dotDiameterDesign[(u32)ComponentSize::Count] = { 6, 8, 10 };

        Color ResolveDotColor(BadgeVariant variant)
        {
            switch (variant)
            {
            case BadgeVariant::Accent: return Theme::GetColor(Theme::ColorToken::Accent);
            case BadgeVariant::Danger: return Theme::GetColor(Theme::ColorToken::Danger);
            case BadgeVariant::Success: return Theme::GetColor(Theme::ColorToken::Success);
            case BadgeVariant::Warning: return Theme::GetColor(Theme::ColorToken::Warning);
            case BadgeVariant::Info: return Theme::GetColor(Theme::ColorToken::Info);
            default: return Theme::GetColor(Theme::ColorToken::TextSecondary);
            }
        }

        Chrome::Paint ResolveTintedBadgePaint(Color tint, Color subtle)
        {
            const bool dark = Theme::Internal::IsActiveDark();
            const Color content = dark ? Color::Lerp(tint, Theme::GetColor(Theme::ColorToken::Text), 0.35f) : tint;
            const Color outline = tint.ScaleAlpha(dark ? 0.26f : 0.22f);
            return { subtle, content, outline };
        }

        Chrome::Paint ResolveBadgePaint(const BadgeOptions& options)
        {
            Chrome::Paint paint = {};
            bool neutral = false;
            switch (options._Variant)
            {
            case BadgeVariant::Accent:
                paint = ResolveTintedBadgePaint(Theme::GetColor(Theme::ColorToken::Accent), Theme::GetColor(Theme::ColorToken::AccentSubtle));
                break;
            case BadgeVariant::Danger:
                paint = ResolveTintedBadgePaint(Theme::GetColor(Theme::ColorToken::Danger), Theme::GetColor(Theme::ColorToken::DangerSubtle));
                break;
            case BadgeVariant::Success:
                paint = ResolveTintedBadgePaint(Theme::GetColor(Theme::ColorToken::Success), Theme::GetColor(Theme::ColorToken::SuccessSubtle));
                break;
            case BadgeVariant::Warning:
                paint = ResolveTintedBadgePaint(Theme::GetColor(Theme::ColorToken::Warning), Theme::GetColor(Theme::ColorToken::WarningSubtle));
                break;
            case BadgeVariant::Info:
                paint = ResolveTintedBadgePaint(Theme::GetColor(Theme::ColorToken::Info), Theme::GetColor(Theme::ColorToken::InfoSubtle));
                break;
            default:
                paint = Chrome::FillFor(Chrome::Emphasis::Neutral);
                paint.Fill = Theme::GetColor(Theme::ColorToken::SurfaceSubtle);
                paint.Content = Theme::GetColor(Theme::ColorToken::TextSecondary);
                neutral = true;
                break;
            }

            if (options.Style.BackgroundColor)
            {
                paint.Fill = *options.Style.BackgroundColor;
                if (!neutral) paint.Content = Chrome::ContentOn(paint.Fill);
            }
            return paint;
        }
    }

    Json::Value BadgeResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        constexpr const SChar* variants[] = { S("neutral"), S("accent"), S("danger"), S("success"), S("warning"), S("info") };
        Json::ObjectSet(arena, &value, S("variant"), Json::MakeString(arena, variants[(u8)data.Variant]));
        Json::ObjectSet(arena, &value, S("dot"), Json::MakeBool(data.Dot));
        return value;
    }

    template <typename TResult>
    static TResult BadgeImpl(const SChar* id, SString label, const BadgeOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);

        if (options._Dot)
        {
            const u16 diameter = Sp(c_dotDiameterDesign[(u32)size]);
            ElementOptions defaults = ElementOptions{}
                                          .Width(SizePixels(diameter))
                                          .Height(SizePixels(diameter))
                                          .Padding(Padding(0))
                                          .Border(Border(0))
                                          .FlexShrink(0)
                                          .BorderRadius(BorderRadius((u16)(diameter / 2)));
            ElementOptions co = MergeElementOptions(options, defaults);
            co.Style.BackgroundColor = options.Style.BackgroundColor.Or(ResolveDotColor(options._Variant));
            Element& element = BeginContainer<TResult>(id, co);
            element.DataAs<TResult>() = { {}, options._Variant, true };
            return MakeResult<TResult>(EndContainer());
        }

        const Chrome::Paint paint = ResolveBadgePaint(options);

        ComponentMetrics metrics = GetComponentMetrics(size);
        Padding pad = metrics.Insets;
        u16 fontSize = options.Text.FontSize.Or(BadgeFontSize(size));
        Color resolvedFontColor = options.Text.FontColor.Or(paint.Content);

        ElementOptions defaults = ElementOptions{}
                                      .Width(SizeFit())
                                      .Height(SizeFit())
                                      .Padding(Padding(RowVerticalPadding(size), pad.Right, RowVerticalPadding(size), pad.Left))
                                      .Row()
                                      .Gap(metrics.Gap)
                                      .Border(ControlBorder())
                                      .BorderColor(paint.Outline)
                                      .JustifyContent(JustifyContent::Center)
                                      .AlignItems(AlignItems::Center)
                                      .BorderRadius(BorderRadius(ControlCornerRadius(size)));

        ElementOptions co = MergeElementOptions(options, defaults);
        co.Style.BackgroundColor = paint.Fill;

        Element& element = BeginContainer<TResult>(id, co);
        element.DataAs<TResult>() = { CopyFrameString(label), options._Variant, false };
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

    BadgeResult BadgeCount(const SChar* id, u32 count, u32 maxCount, const BadgeOptions& options)
    {
        SChar buf[24];
        const bool capped = maxCount > 0 && count > maxCount;
        SStr_Format(buf, capped ? S("%u+") : S("%u"), capped ? maxCount : count);
        return Badge(id, SString_FromCStr(GetArena(), buf), options);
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
            if (len > 0) out[len - 1] = 0;
        }

        HotKeyBadgeResult HotKeyBadgeImpl(const SChar* id, const SChar* prefix, IconId keyIcon, const SChar* keyLabel,
            const BadgeOptions& options)
        {
            SArena* frame = GetArena();
            BadgeOptions bo = options;
            if (!bo._Size) bo.Small();

            if (keyIcon != IconId::None)
            {
                bo.TrailingIcon(keyIcon);
                return BadgeImpl<HotKeyBadgeResult>(id, SString_FromCStr(frame, prefix), bo);
            }

            u32 prefixLen = (u32)SStr_Length(prefix);
            u32 keyLen = (u32)SStr_Length(keyLabel);
            u32 combinedCapacity = prefixLen + 1 + keyLen + 1;
            SChar* combined = SArena_PushArrayRaw<SChar>(frame, combinedCapacity);
            SStr_Copy(combined, combinedCapacity, prefix);
            if (prefixLen > 0)
            {
                SStr_Append(combined, combinedCapacity, S(" "));
            }
            SStr_Append(combined, combinedCapacity, keyLabel);

            return BadgeImpl<HotKeyBadgeResult>(id, SString_FromCStr(frame, combined), bo);
        }
    }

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
