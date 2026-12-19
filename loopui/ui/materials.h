#pragma once

#include "loopui/renderer/types.h"
#include "loopui/ui/frame.h"

namespace UI
{
    enum class SurfaceMaterial : u8 { Solid, Frost, Glass, Count };
    enum class MaterialVariant : u8 { Default, Light, Regular, Heavy, Count };

    struct WindowMaterialStyle
    {
        Opt<Color> TintColor = {};
        Opt<f32> TintOpacity = {};
        Opt<Color> FallbackColor = {};

        f32 ResolvedTintOpacity(WindowMaterial material) const;
        constexpr bool operator==(const WindowMaterialStyle&) const = default;
    };

    struct FrostStyle
    {
        Opt<Color> TintColor = {};
        Opt<f32> TintOpacity = {};
        Opt<f32> LuminosityOpacity = {};
        f32 BlurSigma = 30.0f;
        f32 SaturationBoost = 1.0f;
        f32 NoiseStrength = 0.02f;

        static constexpr FrostStyle Light()
        {
            return { .LuminosityOpacity = 0.60f, .BlurSigma = 12.0f, .NoiseStrength = 0.01f };
        }

        static constexpr FrostStyle Regular() { return {}; }

        static constexpr FrostStyle Heavy()
        {
            return { .LuminosityOpacity = 0.92f, .BlurSigma = 48.0f, .NoiseStrength = 0.03f };
        }

        f32 ResolvedTintOpacity() const;
        f32 ResolvedLuminosityOpacity() const;
        constexpr bool operator==(const FrostStyle&) const = default;
    };

    enum class GlassOptics : u8 { Regular, Clear };

    struct GlassStyle
    {
        Opt<Color> TintColor = {};
        f32 TintOpacity = 0.32f;
        f32 Refraction = 0.60f;
        f32 BlurSigma = 4.0f;
        f32 Highlight = 0.40f;
        GlassOptics Optics = GlassOptics::Regular;

        static constexpr GlassStyle Light()
        {
            return { .TintColor = Color(0xffffff), .TintOpacity = 0.08f, .Refraction = 0.90f,
                .BlurSigma = 1.5f, .Highlight = 0.55f, .Optics = GlassOptics::Clear };
        }

        static constexpr GlassStyle Regular() { return {}; }

        static constexpr GlassStyle Heavy()
        {
            return { .TintOpacity = 0.56f, .Refraction = 0.45f, .BlurSigma = 10.0f, .Highlight = 0.35f };
        }

        constexpr bool operator==(const GlassStyle&) const = default;
    };

    namespace Materials
    {
        // Colors use RGB. Omit opacity for the platform default, or set zero for no tint.
        WindowMaterialStyle GetWindowPreset(WindowMaterial material);
        bool SetWindowPreset(WindowMaterial material, const WindowMaterialStyle& style);

        // Default starts at Regular but can be customized independently.
        FrostStyle GetFrostPreset(MaterialVariant variant = MaterialVariant::Default);
        GlassStyle GetGlassPreset(MaterialVariant variant = MaterialVariant::Default);
        bool SetFrostPreset(MaterialVariant variant, const FrostStyle& style);
        bool SetGlassPreset(MaterialVariant variant, const GlassStyle& style);
        bool ResetSurfacePreset(SurfaceMaterial material, MaterialVariant variant = MaterialVariant::Default);
        void ResetPresets();

        Renderer::Shader Frost(const FrostStyle& style = {});
        Renderer::Shader Glass(const GlassStyle& style = {});
    }
}
