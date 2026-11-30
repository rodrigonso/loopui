#include "loopui/pch.h"
#include "loopui/platform/icons/icons_internal.h"

namespace Icons
{
    struct Internal::State
    {
        struct CatalogEntry
        {
            const SChar* Family = nullptr;
            CatalogResolveFn Resolve = nullptr;
        };

        CatalogEntry Catalogs[MaxAppCatalogs] = {};
    };

    namespace
    {
        using CatalogEntry = Internal::State::CatalogEntry;

        Internal::State g_fallbackState = {};
        Internal::State* g_state = nullptr;

        Internal::State* ActiveState() { return g_state ? g_state : &g_fallbackState; }

        bool CatalogSlot(CatalogId catalog, u32* outSlot)
        {
            if (catalog < FirstAppCatalog) return false;

            u32 slot = catalog - FirstAppCatalog;
            if (slot >= MaxAppCatalogs) return false;

            *outSlot = slot;
            return true;
        }

        CatalogEntry* SlotForRegistration(CatalogId catalog)
        {
            u32 slot = 0;
            if (!CatalogSlot(catalog, &slot))
            {
                Log::Error(S("Icons: catalog %u is out of range; app catalogs run from %u to %u"), catalog, FirstAppCatalog,
                    FirstAppCatalog + MaxAppCatalogs - 1);
                return nullptr;
            }

            CatalogEntry* entry = &ActiveState()->Catalogs[slot];
            if (entry->Family || entry->Resolve)
            {
                Log::Warn(S("Icons: catalog %u registered more than once; replacing"), catalog);
            }
            return entry;
        }
    }

    Internal::State* Internal::Create(SArena* arena) { return SArena_PushAndZeroStruct(arena, State); }

    void Internal::Bind(State* state) { g_state = state; }

    void RegisterCatalog(CatalogId catalog, const SChar* fontFamily)
    {
        CatalogEntry* entry = SlotForRegistration(catalog);
        if (!entry) return;

        if (!fontFamily || !*fontFamily)
        {
            Log::Error(S("Icons: catalog %u needs a font family"), catalog);
            return;
        }

        entry->Family = fontFamily;
        entry->Resolve = nullptr;
    }

    void RegisterCatalog(CatalogId catalog, CatalogResolveFn resolve)
    {
        CatalogEntry* entry = SlotForRegistration(catalog);
        if (!entry) return;

        if (!resolve)
        {
            Log::Error(S("Icons: catalog %u needs a resolve function"), catalog);
            return;
        }

        entry->Family = nullptr;
        entry->Resolve = resolve;
    }

    const SChar* GetName(Id icon)
    {
        static constexpr const SChar* names[] = {
            S("None"),
#define LOOPUI_ICON(name) S(#name),
#include "loopui/platform/icons/generated/icon_ids.inc"
#undef LOOPUI_ICON
        };
        static_assert(sizeof(names) / sizeof(names[0]) == (u32)Id::Count);
        return (u32)icon < (u32)Id::Count ? names[(u32)icon] : nullptr;
    }

    Symbol Resolve(Icon icon)
    {
        if (!icon) return {};

        u32 value = GetValue(icon);
        Catalog catalog = GetCatalog(icon);

        if (catalog == Catalog::Semantic)
        {
            if (value >= (u32)Id::Count)
            {
                Log::Error(S("Icons: invalid semantic icon id %u"), value);
                return {};
            }
            return Internal::ResolveSemantic(value);
        }

        u32 slot = 0;
        if (!CatalogSlot((CatalogId)catalog, &slot))
        {
            Log::Error(S("Icons: invalid icon catalog %u"), (u32)catalog);
            return {};
        }

        const CatalogEntry& entry = ActiveState()->Catalogs[slot];
        if (entry.Resolve) return entry.Resolve(value);
        if (entry.Family) return GlyphSymbol(entry.Family, value);

        Log::Error(S("Icons: catalog %u was never registered"), (u32)catalog);
        return {};
    }
}
