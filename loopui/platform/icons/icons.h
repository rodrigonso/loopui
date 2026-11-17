#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/image/image.h"

// Icon identity.
//
// Icons::Id is the portable vocabulary: the framework's own icons, named for meaning. The
// mapping is not portable — a backend turns an Id into whatever its platform draws, a Segoe
// Fluent Icons glyph on Windows or an SF Symbols name on macOS. The way to add one is
// tools/icon_catalog.txt.
//
// App catalogs are the escape hatch: an application registers its own icon set and addresses it
// by value. Nothing about a catalog is portable — its font family, its codepoints, and whether
// it exists at all are the app's business — which is exactly why it belongs to the app rather
// than to this header. See RegisterCatalog below.
namespace Icons
{
    // Generated from tools/icon_catalog.txt. Names only, so this enum is byte-identical on
    // every platform and an Id means the same thing everywhere.
    enum class Id : u16
    {
        None = 0,
#define LOOPUI_ICON(name) name,
#include "loopui/platform/icons/generated/icon_ids.inc"
#undef LOOPUI_ICON
        Count
    };

    // The portable name an Id was declared with, e.g. "Settings".
    const SChar* GetName(Id icon);

    // Identifies one registered app catalog. Values below FirstAppCatalog are reserved for the
    // framework. Pick these as compile-time constants so icon constants can stay constexpr:
    //
    //     constexpr Icons::CatalogId MyIcons = Icons::FirstAppCatalog;
    //
    using CatalogId = u32;
    inline constexpr CatalogId FirstAppCatalog = 2;
    inline constexpr u32 MaxAppCatalogs = 8;

    struct Icon
    {
        u64 Encoded = 0;
        Image::Handle Bitmap = {};

        constexpr Icon() = default;
        constexpr Icon(Id icon) : Encoded(icon == Id::None ? 0 : (1ull << 32) | (u32)icon) {}
        constexpr explicit operator bool() const { return Encoded != 0 || Image::IsValid(Bitmap); }
        constexpr bool operator==(const Icon&) const = default;
    };

    // Addresses a value inside a registered app catalog. Constexpr, so an app can name its
    // icons once and use them like any other constant:
    //
    //     inline constexpr Icons::Icon Airplane = Icons::InCatalog(MyIcons, 0xE709);
    //
    constexpr Icon InCatalog(CatalogId catalog, u32 value)
    {
        Icon icon = {};
        icon.Encoded = ((u64)catalog << 32) | value;
        return icon;
    }

    // Image icons use glyph metrics and render without tinting.
    inline Icon FromImage(Image::Handle image)
    {
        Icon icon = {};
        icon.Bitmap = image;
        return icon;
    }

    // What a resolved icon actually is. A backend produces one of these for an Id; an app
    // catalog produces one for its own values.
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
}
