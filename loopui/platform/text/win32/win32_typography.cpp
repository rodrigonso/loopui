#include "loopui/pch_platform.h"
#include "loopui/platform/text/text.h"
#include "loopui/core/types/arena.h"

#include <dwrite_3.h>

namespace
{
    inline const SChar* ToSChar(const wchar_t* s) { return (const SChar*)s; }

    const SChar* SystemUIFamily()
    {
        struct State
        {
            SChar Family[MAX_FONT_FAMILY_NAME];
        };

        static const State state = []()
        {
            State result = {};
            NONCLIENTMETRICSW metrics = {};
            metrics.cbSize = sizeof(metrics);
            const SChar* family = S("Segoe UI");
            if (::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)
                && metrics.lfMessageFont.lfFaceName[0] != L'\0')
            {
                family = ToSChar(metrics.lfMessageFont.lfFaceName);
            }
            SStr_Copy(result.Family, family);
            return result;
        }();

        return state.Family;
    }

    struct InstalledFamilyList
    {
        SArena Storage = {};
        Renderer::Typography::FontFamily* Items = nullptr;
        u32 Count = 0;
    };

    InstalledFamilyList EnumerateInstalledFamilies()
    {
        InstalledFamilyList result = {};

        IDWriteFactory* factory = nullptr;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&factory)))
            || !factory)
        {
            Log::Error("Typography: could not create a DirectWrite factory to enumerate fonts");
            return result;
        }

        IDWriteFontCollection* collection = nullptr;
        if (FAILED(factory->GetSystemFontCollection(&collection, false)) || !collection)
        {
            Log::Error("Typography: could not obtain the system font collection");
            factory->Release();
            return result;
        }

        u32 familyCount = collection->GetFontFamilyCount();
        if (familyCount == 0)
        {
            collection->Release();
            factory->Release();
            return result;
        }

        result.Storage = SArena_MakeSmall("font list");
        result.Items = (Renderer::Typography::FontFamily*)SArena_Alloc(&result.Storage, sizeof(Renderer::Typography::FontFamily) * familyCount,
            alignof(Renderer::Typography::FontFamily));

        for (u32 i = 0; i < familyCount; i++)
        {
            IDWriteFontFamily* family = nullptr;
            if (FAILED(collection->GetFontFamily(i, &family)) || !family) continue;

            IDWriteLocalizedStrings* names = nullptr;
            if (FAILED(family->GetFamilyNames(&names)) || !names)
            {
                family->Release();
                continue;
            }

            UINT32 localeIndex = 0;
            BOOL localeExists = FALSE;
            if (FAILED(names->FindLocaleName(ToWide(S("en-us")), &localeIndex, &localeExists)) || !localeExists)
            {
                localeIndex = 0;
            }

            UINT32 length = 0;
            if (SUCCEEDED(names->GetStringLength(localeIndex, &length)) && length > 0)
            {
                SChar* name = (SChar*)SArena_Alloc(&result.Storage, sizeof(SChar) * (length + 1), alignof(SChar));
                if (SUCCEEDED(names->GetString(localeIndex, ToWide(name), length + 1)))
                {
                    bool isMonospaced = false;
                    IDWriteFont* font = nullptr;
                    if (SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                            DWRITE_FONT_STYLE_NORMAL, &font))
                        && font)
                    {
                        IDWriteFontFace* fontFace = nullptr;
                        if (SUCCEEDED(font->CreateFontFace(&fontFace)) && fontFace)
                        {
                            IDWriteFontFace1* fontFace1 = nullptr;
                            if (SUCCEEDED(fontFace->QueryInterface(__uuidof(IDWriteFontFace1), (void**)&fontFace1)) && fontFace1)
                            {
                                isMonospaced = fontFace1->IsMonospacedFont() != FALSE;
                                fontFace1->Release();
                            }
                            fontFace->Release();
                        }
                        font->Release();
                    }

                    Renderer::Typography::FontFamily& info = result.Items[result.Count++];
                    info.Name = name;
                    info.IsMonospaced = isMonospaced;
                }
            }

            names->Release();
            family->Release();
        }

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

        collection->Release();
        factory->Release();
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
    switch (role)
    {
    case FontRole::UI:
        return SystemUIFamily();
    case FontRole::Emoji:
        return S("Segoe UI Emoji");
    case FontRole::Monospace:
        return S("Consolas");
    }

    S_FAIL_IF(true);
    return SystemUIFamily();
}

const SChar* Renderer::Typography::ResolveFamily(const SChar* requested)
{
    if (!requested || requested[0] == u'\0') return SystemUIFamily();
    if (SStr_Compare(requested, SystemUIFamilyToken) == 0) return SystemUIFamily();
    if (SStr_Compare(requested, MonospaceFamilyToken) == 0) return FamilyName(FontRole::Monospace);
    return requested;
}

u32 Renderer::Typography::GetInstalledFamilies(const FontFamily** outFamilies)
{
    const InstalledFamilyList& families = InstalledFamilies();
    if (outFamilies) *outFamilies = families.Items;
    return families.Count;
}
