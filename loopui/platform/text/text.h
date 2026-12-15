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

    struct Family
    {
        constexpr Family() = default;
        constexpr Family(decltype(nullptr)) {}
        constexpr explicit Family(Renderer::Typography::FontRole role)
            : Id(role <= Renderer::Typography::FontRole::Serif ? (u32)role + 1 : 0) {}

        constexpr explicit operator bool() const { return Id != 0; }
        constexpr bool operator==(const Family&) const = default;

    private:
        u32 Id = 0;
        friend Family FamilyOf(const SChar* name);
        friend const SChar* GetName(Family family);
        friend FamilyNames GetNames(Family family);
        friend constexpr u32 Hash(Family family);
    };

    inline constexpr Family SystemUI{ Renderer::Typography::FontRole::UI };
    inline constexpr Family Monospace{ Renderer::Typography::FontRole::Monospace };
    inline constexpr Family Serif{ Renderer::Typography::FontRole::Serif };
    inline constexpr Family Emoji{ Renderer::Typography::FontRole::Emoji };

    Family FamilyOf(const SChar* name);
    const SChar* GetName(Family family);
    FamilyNames GetNames(Family family);
    constexpr u32 Hash(Family family) { return family.Id; }
}
