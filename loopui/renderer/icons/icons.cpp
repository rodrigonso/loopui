#include "loopui/pch_platform.h"
#include "loopui/renderer/icons/icons_internal.h"

namespace Icons
{
    namespace
    {
        constexpr u32 c_catalogCount = FirstAppCatalog + MaxAppCatalogs;

        struct Binding
        {
            Font::Family Family = {};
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

        CatalogEntry* FindCatalog(CatalogId catalog)
        {
            if (catalog && catalog < c_catalogCount) return &g_state->Catalogs[catalog];
            Log::Error(S("Icons: invalid icon catalog %u"), catalog);
            return nullptr;
        }

        void SetCatalog(CatalogEntry* entry, const Binding& binding)
        {
            if (entry->Pending == binding) return;
            entry->Pending = binding;
            if (g_state->InFrame) g_state->HasPending = true;
            else entry->Apply();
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
        if (icon.Type != Icon::Kind::Catalog || icon.Ref.Catalog >= c_catalogCount) return 0;
        return g_state->Catalogs[icon.Ref.Catalog].Generation;
    }

    void RegisterCatalog(CatalogId catalog, Font::Family family)
    {
        CatalogEntry* entry = FindCatalog(catalog);
        if (!entry) return;
        if (catalog == SemanticCatalog)
        {
            Log::Error(S("Icons: semantic catalog requires a resolver, not a font family"));
            return;
        }
        if (!family)
        {
            Log::Error(S("Icons: catalog %u needs a nonempty font family"), catalog);
            return;
        }
        SetCatalog(entry, { .Family = family });
    }

    void RegisterCatalog(CatalogId catalog, CatalogResolveFn resolve)
    {
        if (CatalogEntry* entry = FindCatalog(catalog)) SetCatalog(entry, { .Resolve = resolve });
    }

    const SChar* GetName(Id icon)
    {
        static constexpr const SChar* names[] = {
            S("None"),
#define LOOPUI_ICON(name) S(#name),
#include "loopui/renderer/icons/generated/icon_ids.inc"
#undef LOOPUI_ICON
        };
        static_assert(sizeof(names) / sizeof(names[0]) == (u32)Id::Count);
        return (u32)icon < (u32)Id::Count ? names[(u32)icon] : nullptr;
    }

    Symbol Resolve(Icon icon)
    {
        if (!icon) return {};

        if (icon.Type == Icon::Kind::Glyph) return icon.Glyph;
        if (icon.Type == Icon::Kind::Image) return Image{ icon.Bitmap };
        const CatalogId catalog = icon.Ref.Catalog;
        const CatalogEntry* entry = FindCatalog(catalog);
        if (!entry) return {};
        const u32 value = icon.Ref.Value;
        const bool semantic = catalog == SemanticCatalog;
        if (semantic && (!value || value >= (u32)Id::Count))
        {
            Log::Error(S("Icons: invalid semantic icon id %u"), value);
            return {};
        }

        const Binding& binding = entry->Current;
        if (binding.Family) return Glyph{ binding.Family, value };
        if (binding.Resolve)
        {
            const Symbol symbol = binding.Resolve(value);
            if (!semantic || symbol.Kind != SymbolKind::None) return symbol;
        }
        if (semantic) return Internal::ResolveSemantic(value);

        Log::Error(S("Icons: catalog %u is not registered"), catalog);
        return {};
    }
}
