#include "loopui/pch_platform.h"
#include "loopui/platform/text/text.h"
#include "loopui/platform/text/text_internal.h"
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
        SArena* Storage = nullptr;
        Renderer::Typography::FontFamily* Items = nullptr;
        u32 Count = 0;
    };

    void AppendCollectionFamilies(IDWriteFontCollection* collection, SArena* storage, Renderer::Typography::FontFamily* items,
        u32* count, bool deduplicate)
    {
        if (!collection) return;
        const u32 familyCount = collection->GetFontFamilyCount();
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
                SChar* name = SArena_PushArrayRaw<SChar>(storage, (size_t)length + 1);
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

                    bool merged = false;
                    if (deduplicate)
                    {
                        for (u32 j = 0; j < *count; j++)
                        {
                            if (SStr_CompareIgnoreCaseAscii(items[j].Name, name) == 0)
                            {
                                items[j].IsMonospaced = isMonospaced;
                                merged = true;
                                break;
                            }
                        }
                    }
                    if (!merged)
                    {
                        items[(*count)++] = { .Name = name, .IsMonospaced = isMonospaced };
                    }
                }
            }

            names->Release();
            family->Release();
        }
    }

    InstalledFamilyList EnumerateSystemFamilies()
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

        const u32 familyCount = collection->GetFontFamilyCount();
        if (familyCount > 0)
        {
            result.Storage = SArena_Create({ .Name = "system font list", .Reserve = 64ull << 20, .Flags = SArenaFlag::Untracked });
            result.Items = SArena_PushArrayRaw<Renderer::Typography::FontFamily>(result.Storage, familyCount);
            AppendCollectionFamilies(collection, result.Storage, result.Items, &result.Count, false);
            Renderer::Typography::Internal::SortFamilies(result.Items, result.Count);
        }

        collection->Release();
        factory->Release();
        return result;
    }

    const InstalledFamilyList& SystemFamilies()
    {
        static const InstalledFamilyList families = EnumerateSystemFamilies();
        return families;
    }

    struct AppFontListState
    {
        IDWriteFontCollection* AppCollection = nullptr;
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
        if (!state.AppCollection) return SystemFamilies();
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

        const u32 capacity = system.Count + state.AppCollection->GetFontFamilyCount();
        state.Merged.Items = capacity ? SArena_PushArrayRaw<Renderer::Typography::FontFamily>(state.Merged.Storage, capacity) : nullptr;
        state.Merged.Count = system.Count;
        if (system.Count) memcpy(state.Merged.Items, system.Items, system.Count * sizeof(Renderer::Typography::FontFamily));

        AppendCollectionFamilies(state.AppCollection, state.Merged.Storage, state.Merged.Items, &state.Merged.Count, true);
        Renderer::Typography::Internal::SortFamilies(state.Merged.Items, state.Merged.Count);
        state.Dirty = false;
        return state.Merged;
    }
}

void Renderer::Typography::Internal::RefreshInstalledFamilies(void* appCollection)
{
    AppFontListState& state = AppFontState();
    auto* next = (IDWriteFontCollection*)appCollection;
    if (next) next->AddRef();
    if (state.AppCollection) state.AppCollection->Release();
    state.AppCollection = next;
    state.Dirty = next != nullptr;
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
    case FontRole::Serif:
        return S("Georgia");
    }

    S_FAIL_IF(true);
    return SystemUIFamily();
}

u32 Renderer::Typography::GetInstalledFamilies(const FontFamily** outFamilies)
{
    const InstalledFamilyList& families = InstalledFamilies();
    if (outFamilies) *outFamilies = families.Items;
    return families.Count;
}
