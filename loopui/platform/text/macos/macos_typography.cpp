#include "loopui/pch_platform.h"
#include "loopui/platform/text/text.h"
#include "loopui/platform/text/text_internal.h"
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
        SArena* Storage = nullptr;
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

    InstalledFamilyList EnumerateSystemFamilies()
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

        result.Storage = SArena_Create({ .Name = "system font list", .Reserve = 64ull << 20, .Flags = SArenaFlag::Untracked });
        result.Items = SArena_PushArrayRaw<Renderer::Typography::FontFamily>(result.Storage, (size_t)nativeCount);

        for (CFIndex i = 0; i < nativeCount; i++)
        {
            CFTypeRef value = ::CFArrayGetValueAtIndex(names, i);
            if (!value || ::CFGetTypeID(value) != ::CFStringGetTypeID()) continue;

            CFStringRef name = (CFStringRef)value;
            CFIndex length = ::CFStringGetLength(name);
            if (length <= 0 || (u64)length >= UINT32_MAX) continue;

            SChar* copiedName = SArena_PushArrayRaw<SChar>(result.Storage, (size_t)length + 1);
            if (!MacOS::CopyString(name, copiedName, (u32)length + 1)) continue;

            Renderer::Typography::FontFamily& family = result.Items[result.Count++];
            family.Name = copiedName;
            family.IsMonospaced = FontIsMonospaced(name);
        }

        ::CFRelease(names);
        Renderer::Typography::Internal::SortFamilies(result.Items, result.Count);
        return result;
    }

    const InstalledFamilyList& SystemFamilies()
    {
        static const InstalledFamilyList families = EnumerateSystemFamilies();
        return families;
    }

    struct AppFontListState
    {
        const SArray<void*>* AppFonts = nullptr;
        InstalledFamilyList Merged = {};
        bool Dirty = false;
    };

    AppFontListState& AppFontState()
    {
        static AppFontListState state = {};
        return state;
    }

    const InstalledFamilyList& InstalledFamilies()
    {
        AppFontListState& state = AppFontState();
        if (!state.AppFonts || state.AppFonts->Count == 0) return SystemFamilies();
        if (!state.Dirty) return state.Merged;

        const InstalledFamilyList& system = SystemFamilies();
        if (!state.Merged.Storage)
        {
            state.Merged.Storage = SArena_Create({ .Name = "merged font list", .Reserve = 4ull << 20, .Flags = SArenaFlag::Untracked });
        }
        else
        {
            SArena_Reset(state.Merged.Storage);
        }

        const u32 capacity = system.Count + state.AppFonts->Count;
        state.Merged.Items = capacity ? SArena_PushArrayRaw<Renderer::Typography::FontFamily>(state.Merged.Storage, capacity) : nullptr;
        state.Merged.Count = system.Count;
        if (system.Count) memcpy(state.Merged.Items, system.Items, system.Count * sizeof(Renderer::Typography::FontFamily));

        for (u32 i = 0; i < state.AppFonts->Count; i++)
        {
            CGFontRef cgFont = (CGFontRef)state.AppFonts->Data[i];
            if (!cgFont) continue;

            CTFontRef ctFont = ::CTFontCreateWithGraphicsFont(cgFont, 12.0, nullptr, nullptr);
            if (!ctFont) continue;

            CFStringRef name = ::CTFontCopyFamilyName(ctFont);
            const bool isMonospaced = (::CTFontGetSymbolicTraits(ctFont) & kCTFontMonoSpaceTrait) != 0;
            ::CFRelease(ctFont);
            if (!name) continue;

            CFIndex length = ::CFStringGetLength(name);
            if (length > 0 && (u64)length < UINT32_MAX)
            {
                SChar* copiedName = SArena_PushArrayRaw<SChar>(state.Merged.Storage, (size_t)length + 1);
                if (MacOS::CopyString(name, copiedName, (u32)length + 1))
                {
                    bool merged = false;
                    for (u32 j = 0; j < state.Merged.Count; j++)
                    {
                        if (SStr_CompareIgnoreCaseAscii(state.Merged.Items[j].Name, copiedName) == 0)
                        {
                            state.Merged.Items[j].IsMonospaced = isMonospaced;
                            merged = true;
                            break;
                        }
                    }
                    if (!merged)
                    {
                        state.Merged.Items[state.Merged.Count++] = { .Name = copiedName, .IsMonospaced = isMonospaced };
                    }
                }
            }
            ::CFRelease(name);
        }

        Renderer::Typography::Internal::SortFamilies(state.Merged.Items, state.Merged.Count);
        state.Dirty = false;
        return state.Merged;
    }
}

void Renderer::Typography::Internal::RefreshInstalledFamilies(void* appCollection)
{
    AppFontListState& state = AppFontState();
    auto* next = (const SArray<void*>*)appCollection;
    state.AppFonts = (next && next->Count > 0) ? next : nullptr;
    state.Dirty = state.AppFonts != nullptr;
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
    case FontRole::Serif:
        return S("Georgia");
    }

    S_FAIL_IF(true);
    return families.UI;
}

u32 Renderer::Typography::GetInstalledFamilies(const FontFamily** outFamilies)
{
    const InstalledFamilyList& families = InstalledFamilies();
    if (outFamilies) *outFamilies = families.Items;
    return families.Count;
}
