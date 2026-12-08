#include "loopui/pch_platform.h"
#include "loopui/platform/text/text.h"
#include "loopui/macos.h"

#include <CoreText/CoreText.h>

namespace
{
    struct NativeFamilies
    {
        SChar UI[128] = {};
        SChar Emoji[128] = {};
    };

    void CopyFontFamily(CTFontRef font, const SChar* fallback, SChar* outFamily, u32 capacity)
    {
        bool copied = false;
        if (font)
        {
            CFStringRef family = ::CTFontCopyFamilyName(font);
            if (family)
            {
                copied = MacOS::CopyString(family, outFamily, capacity);
                ::CFRelease(family);
            }
        }

        if (!copied)
        {
            Log::Error("Typography: CoreText returned an unusable font family name");
            SStr_CopyCounted(outFamily, capacity, fallback, SStr_Length(fallback));
        }
    }

    NativeFamilies LoadNativeFamilies()
    {
        NativeFamilies result = {};

        CTFontRef uiFont = ::CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 0.0, nullptr);
        if (!uiFont) Log::Error("Typography: CoreText could not resolve the system UI font");
        CopyFontFamily(uiFont, S("Helvetica"), result.UI, (u32)(sizeof(result.UI) / sizeof(result.UI[0])));
        if (uiFont) ::CFRelease(uiFont);

        CFStringRef emojiName = MacOS::CreateString(S("Apple Color Emoji"));
        CTFontRef emojiFont = emojiName ? ::CTFontCreateWithName(emojiName, 12.0, nullptr) : nullptr;
        if (!emojiFont) Log::Error("Typography: CoreText could not resolve the emoji font");
        CopyFontFamily(emojiFont, S("Apple Color Emoji"), result.Emoji, (u32)(sizeof(result.Emoji) / sizeof(result.Emoji[0])));
        if (emojiFont) ::CFRelease(emojiFont);
        if (emojiName) ::CFRelease(emojiName);

        return result;
    }

    const NativeFamilies& PlatformFamilies()
    {
        static const NativeFamilies families = LoadNativeFamilies();
        return families;
    }

    struct InstalledFamilyList
    {
        SArena Storage = {};
        Renderer::Typography::FontFamily* Items = nullptr;
        u32 Count = 0;
    };

    bool FontIsMonospaced(CFStringRef familyName)
    {
        CTFontRef font = ::CTFontCreateWithName(familyName, 12.0, nullptr);
        if (!font) return false;

        CTFontSymbolicTraits traits = ::CTFontGetSymbolicTraits(font);
        ::CFRelease(font);
        return (traits & kCTFontMonoSpaceTrait) != 0;
    }

    InstalledFamilyList EnumerateInstalledFamilies()
    {
        InstalledFamilyList result = {};
        CFArrayRef names = ::CTFontManagerCopyAvailableFontFamilyNames();
        if (!names)
        {
            Log::Error("Typography: CoreText could not enumerate installed font families");
            return result;
        }

        CFIndex nativeCount = ::CFArrayGetCount(names);
        if (nativeCount <= 0)
        {
            ::CFRelease(names);
            return result;
        }

        u64 itemBytes = (u64)nativeCount * sizeof(Renderer::Typography::FontFamily);
        if (itemBytes > SIZE_MAX)
        {
            ::CFRelease(names);
            Log::Error("Typography: installed font family list is too large");
            return result;
        }

        result.Storage = SArena_MakeSmall("font list");
        result.Items =
            (Renderer::Typography::FontFamily*)SArena_Alloc(&result.Storage, (size_t)itemBytes, alignof(Renderer::Typography::FontFamily));

        for (CFIndex i = 0; i < nativeCount; i++)
        {
            CFTypeRef value = ::CFArrayGetValueAtIndex(names, i);
            if (!value || ::CFGetTypeID(value) != ::CFStringGetTypeID()) continue;

            CFStringRef name = (CFStringRef)value;
            CFIndex length = ::CFStringGetLength(name);
            if (length <= 0 || (u64)length >= UINT32_MAX) continue;

            SChar* copiedName = (SChar*)SArena_Alloc(&result.Storage, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
            if (!MacOS::CopyString(name, copiedName, (u32)length + 1)) continue;

            Renderer::Typography::FontFamily& family = result.Items[result.Count++];
            family.Name = copiedName;
            family.IsMonospaced = FontIsMonospaced(name);
        }

        ::CFRelease(names);

        for (u32 i = 1; i < result.Count; i++)
        {
            Renderer::Typography::FontFamily value = result.Items[i];
            u32 j = i;
            while (j > 0 && SStr_CompareIgnoreCaseAscii(value.Name, result.Items[j - 1].Name) < 0)
            {
                result.Items[j] = result.Items[j - 1];
                j--;
            }
            result.Items[j] = value;
        }

        return result;
    }

    const InstalledFamilyList& InstalledFamilies()
    {
        static const InstalledFamilyList families = EnumerateInstalledFamilies();
        return families;
    }
}

const SChar* Renderer::Typography::FamilyName(FontRole role)
{
    const NativeFamilies& families = PlatformFamilies();
    switch (role)
    {
    case FontRole::UI:
        return families.UI;
    case FontRole::Emoji:
        return families.Emoji;
    case FontRole::Monospace:
        return S("Menlo");
    }

    S_FAIL_IF(true);
    return families.UI;
}

const SChar* Renderer::Typography::ResolveFamily(const SChar* requested)
{
    if (!requested || requested[0] == u'\0') return FamilyName(FontRole::UI);
    if (SStr_Compare(requested, SystemUIFamilyToken) == 0) return FamilyName(FontRole::UI);
    if (SStr_Compare(requested, MonospaceFamilyToken) == 0) return FamilyName(FontRole::Monospace);
    return requested;
}

u32 Renderer::Typography::GetInstalledFamilies(const FontFamily** outFamilies)
{
    const InstalledFamilyList& families = InstalledFamilies();
    if (outFamilies) *outFamilies = families.Items;
    return families.Count;
}
