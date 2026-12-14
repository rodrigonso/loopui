#include "loopui/pch.h"
#include "loopui/platform/icons/icons_internal.h"

namespace Icons
{
    namespace
    {
        constexpr u32 c_catalogCount = FirstAppCatalog + MaxAppCatalogs;

        struct Binding
        {
            const SChar* Family = nullptr;
            CatalogResolveFn Resolve = nullptr;
            bool operator==(const Binding&) const = default;
        };

        struct CatalogEntry
        {
            Binding Current = {};
            Binding Pending = {};
            u32 Generation = 0;

            bool Apply()
            {
                if (Current == Pending) return false;
                Current = Pending;
                ++Generation;
                return true;
            }
        };
    }

    struct Internal::State
    {
        CatalogEntry Catalogs[c_catalogCount] = {};
        bool InFrame = false;
        bool HasPending = false;
    };

    namespace
    {
        Internal::State g_fallbackState = {};
        Internal::State* g_state = &g_fallbackState;

        void SetCatalog(CatalogId catalog, Binding binding)
        {
            if (!catalog || catalog >= c_catalogCount)
            {
                Log::Error(S("Icons: invalid icon catalog %u"), catalog);
                return;
            }

            auto& entry = g_state->Catalogs[catalog];
            if (entry.Pending == binding) return;
            entry.Pending = binding;
            if (g_state->InFrame) g_state->HasPending = true;
            else entry.Apply();
        }
    }

    Internal::State* Internal::Create(SArena* arena) { return SArena_Push<State>(arena); }

    void Internal::Bind(State* state) { g_state = state ? state : &g_fallbackState; }

    void Internal::BeginFrame() { g_state->InFrame = true; }

    bool Internal::EndFrame()
    {
        g_state->InFrame = false;
        if (!g_state->HasPending) return false;
        g_state->HasPending = false;
        bool changed = false;
        for (auto& entry : g_state->Catalogs) changed |= entry.Apply();
        return changed;
    }

    u32 Internal::CatalogGeneration(Icon icon)
    {
        const CatalogId catalog = GetCatalog(icon);
        return catalog < c_catalogCount ? g_state->Catalogs[catalog].Generation : 0;
    }

    void RegisterCatalog(CatalogId catalog, const SChar* fontFamily)
    {
        if (catalog == SemanticCatalog || !fontFamily || !*fontFamily)
        {
            Log::Error(S("Icons: a font family requires an app catalog and a nonempty family name"));
            return;
        }
        SetCatalog(catalog, { .Family = fontFamily });
    }

    void RegisterCatalog(CatalogId catalog, CatalogResolveFn resolve) { SetCatalog(catalog, { .Resolve = resolve }); }

    void RegisterCatalog(CatalogId catalog, decltype(nullptr)) { SetCatalog(catalog, {}); }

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

        const Binding& binding = g_state->Catalogs[catalog].Current;
        if (binding.Family) return GlyphSymbol(binding.Family, value);
        if (binding.Resolve)
        {
            const Symbol symbol = binding.Resolve(value);
            if (symbol.Kind != SymbolKind::None || catalog != SemanticCatalog) return symbol;
        }
        if (catalog == SemanticCatalog) return Internal::ResolveSemantic(value);

        Log::Error(S("Icons: catalog %u was never registered"), catalog);
        return {};
    }
}
