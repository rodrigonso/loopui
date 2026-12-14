#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

namespace Renderer::Typography
{
    enum class FontRole : u8
    {
        UI = 0,
        Emoji,
        Monospace,
        Serif,
    };

    const SChar* FamilyName(FontRole role);

    struct FontFamily
    {
        const SChar* Name = nullptr;
        u8 IsMonospaced : 1 = false;
    };

    u32 GetInstalledFamilies(const FontFamily** outFamilies);
}

namespace Font
{
    struct FamilyNames
    {
        const SChar* const* Data;
        u32 Count;
        const SChar* const* begin() const { return Data; }
        const SChar* const* end() const { return Count ? Data + Count : Data; }
    };

    class Family
    {
        u32 Id = 0;

    public:
        constexpr Family() = default;
        constexpr Family(decltype(nullptr)) {}
        constexpr explicit Family(Renderer::Typography::FontRole role) : Id((u32)role + 1) {}
        explicit Family(const SChar* name);

        constexpr explicit operator bool() const { return Id != 0; }
        constexpr bool operator==(const Family&) const = default;
        constexpr u32 Hash() const { return Id; }
        const SChar* Name() const;
        FamilyNames Names() const;
    };

    inline constexpr Family SystemUI{ Renderer::Typography::FontRole::UI };
    inline constexpr Family Monospace{ Renderer::Typography::FontRole::Monospace };
    inline constexpr Family Serif{ Renderer::Typography::FontRole::Serif };
    inline constexpr Family Emoji{ Renderer::Typography::FontRole::Emoji };

    inline Family FamilyOf(const SChar* name) { return Family(name); }
}
