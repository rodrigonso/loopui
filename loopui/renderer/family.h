#pragma once
#include "loopui/platform/text/text.h"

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
        constexpr explicit Family(Typography::FontRole role)
            : Id(role <= Typography::FontRole::Serif ? (u32)role + 1 : 0) {}

        constexpr explicit operator bool() const { return Id != 0; }
        constexpr bool operator==(const Family&) const = default;

    private:
        u32 Id = 0;
        friend Family FamilyOf(const SChar* name);
        friend const SChar* GetName(Family family);
        friend FamilyNames GetNames(Family family);
        friend constexpr u32 Hash(Family family);
    };

    inline constexpr Family SystemUI{ Typography::FontRole::UI };
    inline constexpr Family Monospace{ Typography::FontRole::Monospace };
    inline constexpr Family Serif{ Typography::FontRole::Serif };
    inline constexpr Family Emoji{ Typography::FontRole::Emoji };

    Family FamilyOf(const SChar* name);
    const SChar* GetName(Family family);
    FamilyNames GetNames(Family family);
    constexpr u32 Hash(Family family) { return family.Id; }
}
