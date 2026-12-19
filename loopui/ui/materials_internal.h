#pragma once
#include "loopui/ui/materials.h"

namespace UI::Materials::Internal
{
    struct SurfacePresets
    {
        FrostStyle Frost;
        GlassStyle Glass;

        constexpr bool operator==(const SurfacePresets&) const = default;
    };

    struct Presets
    {
        WindowMaterialStyle Windows[(u8)WindowMaterial::Count] = {};
        SurfacePresets Surfaces[(u8)MaterialVariant::Count] = {};

        constexpr Presets()
        {
            Surfaces[(u8)MaterialVariant::Light] = { FrostStyle::Light(), GlassStyle::Light() };
            Surfaces[(u8)MaterialVariant::Heavy] = { FrostStyle::Heavy(), GlassStyle::Heavy() };
        }

        constexpr bool operator==(const Presets&) const = default;
    };

    Presets& CurrentPresets();
    SurfacePresets* FindSurfacePresets(MaterialVariant variant);
    f32 GlassThickness(f32 width, f32 height);
}
