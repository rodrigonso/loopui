#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/text/text.h"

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

    struct Glyph
    {
        Font::Family Family = {};
        u32 Codepoint = 0;

        constexpr bool operator==(const Glyph&) const = default;
    };

    struct Image
    {
        ::Image::Handle Handle = {};
    };

    struct Icon
    {
        struct Reference
        {
            CatalogId Catalog = 0;
            u32 Value = 0;

            constexpr bool operator==(const Reference&) const = default;
        };

        enum class Kind : u8 { Catalog, Glyph, Image };
        Kind Type = Kind::Catalog;
        union
        {
            Reference Ref;
            Icons::Glyph Glyph;
            ::Image::Handle Bitmap;
        };

        constexpr Icon() : Ref{} {}
        constexpr Icon(Id id) : Ref{ id == Id::None ? 0u : SemanticCatalog, (u32)id } {}
        constexpr explicit Icon(Reference ref) : Ref(ref) {}
        constexpr Icon(Icons::Glyph glyph) : Type(Kind::Glyph), Glyph(glyph) {}
        constexpr Icon(Icons::Image image) : Type(Kind::Image), Bitmap(image.Handle) {}

        constexpr explicit operator bool() const
        {
            if (Type == Kind::Image) return ::Image::IsValid(Bitmap);
            if (Type == Kind::Glyph) return Glyph.Family && Glyph.Codepoint;
            return Ref.Catalog || Ref.Value;
        }

        constexpr bool operator==(const Icon& other) const
        {
            if (Type != other.Type) return false;
            if (Type == Kind::Image) return Bitmap == other.Bitmap;
            if (Type == Kind::Glyph) return Glyph == other.Glyph;
            return Ref == other.Ref;
        }
    };

    constexpr Icon InCatalog(CatalogId catalog, u32 value) { return Icon(Icon::Reference{ catalog, value }); }

    enum class SymbolKind : u8
    {
        None = 0,
        GlyphInFamily,
        NamedSystemSymbol,
        Image,
    };

    struct Symbol
    {
        SymbolKind Kind = SymbolKind::None;
        union
        {
            Icons::Glyph Glyph;
            const SChar* SystemName;
            ::Image::Handle Bitmap;
        };

        constexpr Symbol() : Glyph{} {}
        constexpr Symbol(Icons::Glyph glyph) : Kind(SymbolKind::GlyphInFamily), Glyph(glyph) {}
        constexpr Symbol(Icons::Image image) : Kind(SymbolKind::Image), Bitmap(image.Handle) {}
        constexpr explicit Symbol(const SChar* name) : Kind(SymbolKind::NamedSystemSymbol), SystemName(name) {}
    };

    using CatalogResolveFn = Symbol (*)(u32 value);
    void RegisterCatalog(CatalogId catalog, Font::Family family);
    void RegisterCatalog(CatalogId catalog, CatalogResolveFn resolve);
}
