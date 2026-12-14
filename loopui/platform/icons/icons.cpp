#include "loopui/pch.h"
#include "loopui/platform/icons/icons_internal.h"

namespace Icons
{
    namespace
    {
        constexpr u32 c_catalogCount = FirstAppCatalog + MaxAppCatalogs;

        struct CatalogEntry
        {
            const SChar* Family = nullptr;
            CatalogResolveFn Resolve = nullptr;
            CatalogResolveFn Fallback = nullptr;
            u32 Generation = 0;
        };

        struct Registry
        {
            CatalogEntry Entries[c_catalogCount] = {};

            Registry() { Entries[SemanticCatalog].Fallback = Internal::ResolveSemantic; }
        };
    }

    struct Internal::State
    {
        Registry Active = {};
        Registry Pending = {};
        bool InFrame = false;
        bool Changed = false;
    };

    namespace
    {
        Internal::State g_fallbackState = {};
        Internal::State* g_state = &g_fallbackState;

        void SetCatalog(CatalogId catalog, const SChar* family, CatalogResolveFn resolve)
        {
            if (!catalog || catalog >= c_catalogCount)
            {
                Log::Error(S("Icons: invalid icon catalog %u"), catalog);
                return;
            }

            auto& state = *g_state;
            auto& entry = state.Pending.Entries[catalog];
            if (entry.Family == family && entry.Resolve == resolve) return;
            entry.Family = family;
            entry.Resolve = resolve;
            ++entry.Generation;
            if (state.InFrame) state.Changed = true;
            else state.Active.Entries[catalog] = entry;
        }
    }

    Internal::State* Internal::Create(SArena* arena) { return SArena_Push<State>(arena); }

    void Internal::Bind(State* state) { g_state = state ? state : &g_fallbackState; }

    void Internal::BeginFrame() { g_state->InFrame = true; }

    bool Internal::EndFrame()
    {
        g_state->InFrame = false;
        if (!g_state->Changed) return false;
        g_state->Active = g_state->Pending;
        g_state->Changed = false;
        return true;
    }

    u32 Internal::CatalogGeneration(Icon icon)
    {
        const CatalogId catalog = GetCatalog(icon);
        return catalog < c_catalogCount ? g_state->Active.Entries[catalog].Generation : 0;
    }

    void RegisterCatalog(CatalogId catalog, const SChar* fontFamily)
    {
        if (catalog == SemanticCatalog || !fontFamily || !*fontFamily)
        {
            Log::Error(S("Icons: a font family requires an app catalog and a nonempty family name"));
            return;
        }
        SetCatalog(catalog, fontFamily, nullptr);
    }

    void RegisterCatalog(CatalogId catalog, CatalogResolveFn resolve) { SetCatalog(catalog, nullptr, resolve); }

    void RegisterCatalog(CatalogId catalog, decltype(nullptr)) { SetCatalog(catalog, nullptr, nullptr); }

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

        const CatalogId catalog = GetCatalog(icon);
        const u32 value = GetValue(icon);
        if (!catalog || catalog >= c_catalogCount)
        {
            Log::Error(S("Icons: invalid icon catalog %u"), catalog);
            return {};
        }
        if (catalog == SemanticCatalog && (!value || value >= (u32)Id::Count))
        {
            Log::Error(S("Icons: invalid semantic icon id %u"), value);
            return {};
        }

        const CatalogEntry& entry = g_state->Active.Entries[catalog];
        if (entry.Resolve)
        {
            const Symbol symbol = entry.Resolve(value);
            if (symbol.Kind != SymbolKind::None || !entry.Fallback) return symbol;
        }
        if (entry.Family) return GlyphSymbol(entry.Family, value);
        if (entry.Fallback) return entry.Fallback(value);

        Log::Error(S("Icons: catalog %u was never registered"), catalog);
        return {};
    }
}
