#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/image/image.h"

namespace Icons
{
    enum class Id : u16
    {
        None = 0,
#define LOOPUI_ICON(name) name,
#include "loopui/platform/icons/generated/icon_ids.inc"
#undef LOOPUI_ICON
        Count
    };

    const SChar* GetName(Id icon);

    using CatalogId = u32;
    inline constexpr CatalogId SemanticCatalog = 1;
    inline constexpr CatalogId FirstAppCatalog = 2;
    inline constexpr u32 MaxAppCatalogs = 8;

    struct Icon
    {
        u64 Encoded = 0;
        Image::Handle Bitmap = {};

        constexpr Icon() = default;
        constexpr Icon(Id icon) : Encoded(icon == Id::None ? 0 : ((u64)SemanticCatalog << 32) | (u32)icon) {}
        constexpr explicit operator bool() const { return Encoded != 0 || Image::IsValid(Bitmap); }
        constexpr bool operator==(const Icon&) const = default;
    };

    constexpr Icon InCatalog(CatalogId catalog, u32 value)
    {
        Icon icon = {};
        icon.Encoded = ((u64)catalog << 32) | value;
        return icon;
    }

    inline Icon FromImage(Image::Handle image)
    {
        Icon icon = {};
        icon.Bitmap = image;
        return icon;
    }

    enum class SymbolKind : u8
    {
        None = 0,
        GlyphInFamily,
        NamedSystemSymbol,
    };

    struct FontGlyph
    {
        const SChar* Family = nullptr;
        u32 Codepoint = 0;
    };

    struct Symbol
    {
        SymbolKind Kind = SymbolKind::None;
        FontGlyph Glyph = {};
        const SChar* SystemName = nullptr;
    };

    constexpr Symbol GlyphSymbol(const SChar* family, u32 codepoint)
    {
        return { SymbolKind::GlyphInFamily, { family, codepoint }, nullptr };
    }

    constexpr Symbol NamedSymbol(const SChar* name) { return { SymbolKind::NamedSystemSymbol, {}, name }; }

    using CatalogResolveFn = Symbol (*)(u32 value);
    void RegisterCatalog(CatalogId catalog, const SChar* fontFamily);
    void RegisterCatalog(CatalogId catalog, CatalogResolveFn resolve);
    void RegisterCatalog(CatalogId catalog, decltype(nullptr));
}
