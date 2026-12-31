#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "st_mary_lake.h"
#include "loopui_shaders/Aurora.h"
#include "loopui_shaders/Bloom.h"
#include "loopui_shaders/Hologram.h"
#include "loopui_shaders/Pacific.h"
#include "loopui_shaders/Photo.h"
#include "loopui_shaders/RetroCrt.h"
#include "loopui_shaders/Sunset.h"
#include <initializer_list>

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        Shaders::PhotoParams GoldenHour(f32 split) { return { 0.1f, 1.06f, 1.18f, 0.65f, split }; }
        constexpr Shaders::AuroraParams c_boreal{ .hue = 0.39f, .folds = 1, .glow = 1 };
        constexpr Shaders::HologramParams c_opal{ .iridescence = 0.85f, .shine = 1, .density = 44 };
        const Shaders::RetroCrtParams c_arcade{ .curvature = 0.1f, .scanlines = 0.62f, .fringing = 1.5f };

        UI::ElementOptions AdjustmentOptions()
        {
            return UI::ElementOptions{}.Column().Width(UI::SizePixels(UI::Sp(244))).FlexGrow(1).Gap(UI::Sp(4));
        }

        struct PresetColor
        {
            UI::ColorPicker::State* Picker = UI::ColorPicker::MakeState();
            bool RestoreTheme = false;

            void Build(const SChar* name, const SChar* id, const SChar* themeId, Opt<Color>& color, Color inherited)
            {
                UI::BeginContainer(name, AdjustmentOptions());
                UI::Text(S("label"), Label(name), SecondaryText());
                UI::BeginContainer(S("color_row"), WrapRowOptions());
                const bool wasOpen = UI::ColorPicker::IsOpen(Picker);
                const auto picked = UI::ColorPicker::Build(id, Picker, color.Or(inherited).WithOpacity(1));
                if (!wasOpen && picked.Open) RestoreTheme = !color;
                if (picked.Changed) color = picked.Value;
                if (picked.Committed) RestoreTheme = false;
                if (wasOpen && !picked.Open && RestoreTheme) color = {};
                if (UI::Button::Build(themeId, Label(S("Use theme")), UI::Button::Options{}.Small().Ghost().Disabled(!color)).Activated())
                    color = {};
                UI::EndContainer();
                UI::EndContainer();
            }
        };

        struct Playground
        {
            Physical::Point Offset = {};
            Physical::Point DragStart = {};
            i32 Background = 0;
            i32 Shape = 0;
            UI::MaterialVariant Variant = UI::MaterialVariant::Default;
            bool Playing = false;
            f32 Phase = 0;
        };

        struct State
        {
            PresetColor SurfaceTint;
            PresetColor WindowTint;
            PresetColor WindowFallback;
            Playground Preview = {};
            Image::Handle Sample = {};
            Image::Handle Custom = {};
            const SChar* PhotoError = nullptr;
            Shaders::PhotoParams Photo = GoldenHour(0.5f);
            Shaders::AuroraParams Sky = c_boreal;
            Shaders::HologramParams Foil = c_opal;
            Shaders::RetroCrtParams Crt = c_arcade;
        };

        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost*)
        {
            g = SArena_Push<State>(arena);
        }

        void Shutdown()
        {
            UI::ColorPicker::ReleaseState(g->SurfaceTint.Picker);
            UI::ColorPicker::ReleaseState(g->WindowTint.Picker);
            UI::ColorPicker::ReleaseState(g->WindowFallback.Picker);
            Image::Release(&g->Custom);
            Image::Release(&g->Sample);
        }

        bool Button(const SChar* id, const SChar* label)
        {
            return UI::Button::Build(id, Label(label), UI::Button::Options{}.Small()).Activated();
        }

        template <typename T>
        struct Preset { const SChar* Id; const SChar* Name; T Value; };

        template <typename T>
        void PresetRow(const SChar* id, T& value, std::initializer_list<Preset<T>> presets)
        {
            UI::BeginContainer(id, WrapRowOptions().Width(UI::SizeFit()));
            for (const auto& preset : presets)
                if (Button(preset.Id, preset.Name)) value = preset.Value;
            UI::EndContainer();
        }

        UI::ElementOptions CanvasOptions()
        {
            return UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(350)))
                .Overflow(UI::Overflow::Hidden).BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(18)))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
        }

        UI::ElementOptions DragCanvasOptions(UI::Cursor cursor)
        {
            return CanvasOptions()
                .Clickable().Draggable().TouchAction(UI::TouchAction::None).SuppressInteractionOverlays()
                .SetCursor(cursor);
        }

        UI::ElementOptions Cover()
        {
            return UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0));
        }

        void BeginSliders(const SChar* id = S("adjustments"))
        {
            UI::BeginContainer(id, WrapRowOptions().AlignItems(UI::AlignItems::Start).ColumnGap(UI::Sp(24)).RowGap(UI::Sp(12)));
        }

        bool Slider(const SChar* id, const SChar* name, f32& value, f32 low, f32 high, f32 step = 0.01f, u8 decimals = 2)
        {
            UI::BeginContainer(name, AdjustmentOptions());
            UI::Text(S("label"), Label(name), SecondaryText());
            const auto result = UI::Slider::Build(id, value, UI::Slider::Options{}.Width(UI::SizeFill())
                .Range(low, high).Step(step).ShowValue().Decimals(decimals));
            if (result.Changed)
            {
                value = result.Value;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            UI::EndContainer();
            return result.Changed;
        }

        void LoadPhoto(const Desktop::Result& result)
        {
            if (result.Outcome == Desktop::Status::Cancelled) return;
            if (result.Outcome != Desktop::Status::Accepted || !result.PathCount)
            {
                g->PhotoError = S("Could not open the file picker.");
                return;
            }
            const auto loaded = Image::LoadFromFile(result.Paths[0]);
            if (!loaded.Succeeded())
            {
                g->PhotoError = S("Could not load that image. Try a PNG or JPEG.");
                return;
            }
            Image::Release(&g->Custom);
            g->Custom = loaded.Image;
            g->PhotoError = nullptr;
        }

        Image::Handle CurrentPhoto()
        {
            if (Image::IsValid(g->Custom)) return g->Custom;
            if (!Image::IsValid(g->Sample))
            {
                const auto photo = Image::LoadFromMemory(g_st_mary_lake, sizeof(g_st_mary_lake));
                S_FAIL_IF(!photo.Succeeded(), S("Cannot decode the Gallery sample photo"));
                g->Sample = photo.Image;
            }
            return g->Sample;
        }

        void PhotoStudio()
        {
            UI::BeginContainer(S("photo_tools"), WrapRowOptions());
            if (Button(S("open_photo"), S("Open photo...")))
            {
                const SChar* extensions[] = { S("jpg"), S("jpeg"), S("png") };
                const Desktop::FileFilter images = { S("Photos"), extensions, 3 };
                Desktop::OpenFile({ .Title = S("Choose a photo"), .Filters = &images, .FilterCount = 1 }, LoadPhoto);
            }
            if ((Image::IsValid(g->Custom) || g->PhotoError) && Button(S("sample"), S("Use sample")))
            {
                Image::Release(&g->Custom);
                g->PhotoError = nullptr;
            }
            auto& p = g->Photo;
            if (Button(S("warm"), S("Golden hour"))) p = GoldenHour(p.split);
            if (Button(S("cool"), S("Alpine"))) p = { -0.1f, 1.12f, 1.15f, -0.55f, p.split };
            if (Button(S("mono"), S("Noir"))) p = { 0, 1.35f, 0, 0, p.split };
            if (Button(S("reset_photo"), S("Reset"))) p = { 0, 1, 1, 0, 0.5f };
            UI::EndContainer();

            if (g->PhotoError) UI::Text(S("photo_error"), Label(g->PhotoError), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Danger)));
            const auto& canvas = UI::BeginContainer(S("photo_canvas"), DragCanvasOptions(UI::Cursor::SizeWE));
            const auto drag = UI::GetDragState(canvas.ID);
            const auto rect = canvas.Geometry.ContentRect;
            const i32 width = rect.Right - rect.Left;
            if ((drag.DragID || drag.Released) && width > 0)
                p.split = (f32)clamp(UI::GetMousePositionInScrollSpace(&canvas).X - rect.Left, 0, width) / width;
            UI::Image(S("photo"), CurrentPhoto(), UI::ImageOptions{}
                .Width(UI::SizeFill()).Height(UI::SizeFill()).Fit(UI::ImageFit::Cover).Shader(Shaders::Photo(p)));
            UI::EndContainer();

            BeginSliders();
            Slider(S("exposure"), S("Exposure (EV)"), p.exposure, -2, 2, 0.05f);
            Slider(S("contrast"), S("Contrast"), p.contrast, 0, 2);
            Slider(S("saturation"), S("Saturation"), p.saturation, 0, 2);
            Slider(S("warmth"), S("Temperature"), p.warmth, -1, 1);
            Slider(S("split"), S("Before / after"), p.split, 0, 1);
            UI::EndContainer();
        }

        void SceneTools(Playground& preview)
        {
            UI::BeginContainer(S("scene_tools"), WrapRowOptions());
            BuildSurfaceMaterialPicker(S("seg_surface"));
            const SChar* backgrounds[] = { S("Bloom"), S("Pacific"), S("Photo"), S("Split") };
            const SChar* shapes[] = { S("Card"), S("Pill"), S("Circle") };
            const i32 background = Segmented(S("scene_background"), backgrounds, preview.Background);
            const i32 shape = Segmented(S("scene_shape"), shapes, preview.Shape);
            if (background >= 0) preview.Background = background;
            if (shape >= 0) preview.Shape = shape;

            UI::BeginContainer(S("scene_actions"), RowOptions().Width(UI::SizeFit()));
            const bool reduced = UI::Settings::IsMotionReduced();
            if (reduced) preview.Playing = false;
            const auto play = UI::Button::Options{}.Small().MinWidth(UI::SizePixels(UI::Sp(52))).Disabled(reduced);
            if (UI::Button::Build(S("scene_play"), Label(preview.Playing ? S("Pause") : S("Play")), play).Activated())
                preview.Playing = !preview.Playing;
            if (Button(S("scene_center"), S("Center"))) preview.Offset = {};
            UI::EndContainer();
            UI::EndContainer();
        }

        void SceneBackdrop(Playground& preview)
        {
            if (preview.Playing)
            {
                preview.Phase = fmodf(preview.Phase + UI::GetFrameDeltaMs() * 0.0001f, 1.0f);
                UI::RequestNextFrame(UI::FrameReason::Decorative);
            }
            const i32 margin = UI::Sp(preview.Background == 3 ? 160 : 80);
            const i32 pan = (i32)roundf(margin * sinf(preview.Phase * TWO_PI));
            const auto inset = UI::Inset(0, -margin - pan, 0, -margin + pan);
            auto wallpaper = UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(inset);
            if (preview.Background == 0) UI::Shader(S("scene_bloom"), Shaders::Bloom(), wallpaper);
            else if (preview.Background == 1) UI::Shader(S("scene_pacific"), Shaders::Pacific(), wallpaper);
            else if (preview.Background == 2) UI::Image(S("scene_photo"), CurrentPhoto(), UI::ImageOptions{}
                .Position(UI::Position::Absolute).Inset(inset).Fit(UI::ImageFit::Cover));
            else
            {
                UI::BeginContainer(S("scene_split"), wallpaper.Row());
                auto half = UI::ElementOptions{}.Width(UI::SizePercent(50)).Height(UI::SizeFill());
                UI::MakeElement(S("bright"), half.BackgroundColor(Color(0xf6f7ff)));
                UI::MakeElement(S("dark"), half.BackgroundColor(Color(0x10111a)));
                UI::EndContainer();
            }
        }

        void SceneSurface(Playground& preview, const UI::Element& canvas)
        {
            const bool card = preview.Shape == 0;
            const bool pill = preview.Shape == 1;
            const u16 width = UI::Sp(card ? 360 : pill ? 292 : 224);
            const u16 height = pill ? min(UI::Sp(56), (u16)64) : UI::Sp(card ? 200 : 224);
            const u16 radius = card ? UI::PanelCornerRadius() : height / 2;
            const auto rect = canvas.Geometry.ContentRect;
            const auto drag = UI::GetDragState(canvas.ID);
            if (drag.Started) preview.DragStart = preview.Offset;
            if (drag.DragID || drag.Released)
            {
                preview.Offset.X = preview.DragStart.X + drag.Position.X - drag.PressPosition.X;
                preview.Offset.Y = preview.DragStart.Y + drag.Position.Y - drag.PressPosition.Y;
            }
            const i32 maxX = max(0, (rect.Right - rect.Left - UI::ToPhysical(width)) / 2);
            const i32 maxY = max(0, (rect.Bottom - rect.Top - UI::ToPhysical(height)) / 2);
            preview.Offset.X = clamp(preview.Offset.X, -maxX, maxX);
            preview.Offset.Y = clamp(preview.Offset.Y, -maxY, maxY);
            auto& position = UI::BeginContainer(S("scene_position"), Cover()
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center));
            const Physical::Point offset = preview.Offset;
            position.Layout.Inset = Physical::Inset(offset.Y, -offset.X, -offset.Y, offset.X);
            UI::BeginContainer(S("studio_card"), UI::ElementOptions{}.Width(UI::SizePixels(width))
                .MaxWidth(UI::SizePercent(96)).Height(UI::SizePixels(height))
                .FlexDirection(pill ? UI::FlexDirection::Row : UI::FlexDirection::Column).Gap(UI::Sp(8))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center)
                .Material(preview.Variant).BorderRadius(UI::BorderRadius(radius))
                .Border(UI::Border(1)).BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating)));
            if (pill)
            {
                UI::Icon(S("scene_icon"), UI::IconId::Search, UI::IconOptions{}.FontSize(UI::Sp(20)));
                UI::Text(S("scene_title"), Label(S("Search music")), UI::TextOptions{}
                    .FontSize(UI::Em(UI::Theme::Type::Body)).FontWeight(Renderer::FontWeight::Medium));
            }
            else if (preview.Background == 0)
            {
                UI::Text(S("scene_label"), Label(S("NOW PLAYING")), UI::TextOptions{}
                    .FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::Medium));
                UI::Text(S("scene_title"), Label(S("Blue Hour")), UI::TextOptions{}
                    .FontSize(UI::Em(UI::Theme::Type::Large)).FontWeight(Renderer::FontWeight::SemiBold));
            }
            UI::EndContainer();
            UI::EndContainer();
        }

        void OpacitySlider(const SChar* id, const SChar* name, Opt<f32>& field, f32 value)
        {
            if (Slider(id, name, value, 0, 1)) field = value;
        }

        void BeginSurfaceSliders(Opt<Color>& tint)
        {
            BeginSliders();
            g->SurfaceTint.Build(S("Tint color"), S("tint_color"), S("theme_tint"), tint,
                UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised));
        }

        void SurfaceControls(UI::SurfaceMaterial material, UI::MaterialVariant& variant)
        {
            UI::BeginContainer(S("material_tools"), WrapRowOptions());
            const SChar* variants[] = { S("Default"), S("Light"), S("Regular"), S("Heavy") };
            static_assert(LoopUI::ArrayCount(variants) == (u32)UI::MaterialVariant::Count);
            const i32 picked = Segmented(S("material_variant"), variants, (i32)variant);
            if (picked >= 0)
            {
                variant = (UI::MaterialVariant)picked;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (material == UI::SurfaceMaterial::Glass)
            {
                UI::BeginContainer(S("glass_tools"), WrapRowOptions().Width(UI::SizeFit()));
                if (Button(S("prism"), S("Prism")))
                    UI::Materials::SetGlassPreset(variant, { .TintOpacity = 0, .Refraction = 0.7976f, .BlurSigma = 0.8f, .Highlight = 1.5f });
                if (Button(S("diffuse"), S("Diffuse")))
                    UI::Materials::SetGlassPreset(variant, { .TintOpacity = 0, .Refraction = 0.3680f, .BlurSigma = 8.8f, .Highlight = 0.6f });
                UI::EndContainer();
            }
            if (Button(S("reset_preset"), S("Reset preset"))) UI::Materials::ResetSurfacePreset(material, variant);
            UI::EndContainer();

            if (material == UI::SurfaceMaterial::Frost)
            {
                auto frost = UI::Materials::GetFrostPreset(variant);
                BeginSurfaceSliders(frost.TintColor);
                OpacitySlider(S("tint_opacity"), S("Tint opacity"), frost.TintOpacity, frost.ResolvedTintOpacity());
                OpacitySlider(S("luminosity"), S("Luminosity opacity"), frost.LuminosityOpacity, frost.ResolvedLuminosityOpacity());
                Slider(S("blur_sigma"), S("Blur sigma"), frost.BlurSigma, 0, 60, 1, 0);
                Slider(S("saturation_boost"), S("Saturation"), frost.SaturationBoost, 0, 2);
                Slider(S("noise_strength"), S("Noise strength"), frost.NoiseStrength, 0, 0.2f);
                UI::Materials::SetFrostPreset(variant, frost);
            }
            else
            {
                auto glass = UI::Materials::GetGlassPreset(variant);
                BeginSurfaceSliders(glass.TintColor);
                Slider(S("tint_opacity"), S("Tint opacity"), glass.TintOpacity, 0, 1);
                Slider(S("refraction"), S("Refraction"), glass.Refraction, 0, 1);
                Slider(S("blur_sigma"), S("Blur sigma"), glass.BlurSigma, 0, 12, 0.1f, 1);
                Slider(S("highlight"), S("Highlight"), glass.Highlight, 0, 2);
                UI::Materials::SetGlassPreset(variant, glass);
            }
            UI::EndContainer();
        }

        void SurfacePlayground()
        {
            auto& preview = g->Preview;
            SceneTools(preview);
            const auto& canvas = UI::BeginContainer(S("scene_canvas"), DragCanvasOptions(UI::Cursor::SizeAll));
            SceneBackdrop(preview);
            SceneSurface(preview, canvas);
            UI::EndContainer();

            const auto material = UI::Settings::GetSurfaceMaterial();
            if (material != UI::SurfaceMaterial::Solid) SurfaceControls(material, preview.Variant);
        }

        void Aurora()
        {
            auto& p = g->Sky;
            PresetRow(S("aurora_tools"), p, {
                { S("boreal"), S("Boreal"), c_boreal },
                { S("orchid"), S("Orchid"), { 0.62f, 1.25f, 0.95f } },
                { S("ember"), S("Ember"), { 0.94f, 0.65f, 1.2f } },
            });

            UI::Shader(S("aurora_sky"), Shaders::Aurora(p), CanvasOptions());

            BeginSliders();
            Slider(S("hue"), S("Hue"), p.hue, 0, 1);
            Slider(S("folds"), S("Wave height"), p.folds, 0, 1.5f, 0.05f);
            Slider(S("glow"), S("Glow"), p.glow, 0, 2, 0.05f);
            UI::EndContainer();
        }

        void HolographicCard()
        {
            auto& p = g->Foil;
            PresetRow(S("foil_tools"), p, {
                { S("opal"), S("Opal"), c_opal },
                { S("chrome"), S("Chrome"), { 0, 1.3f, 56 } },
                { S("rainbow"), S("Rainbow"), { 1.6f, 0.8f, 32 } },
            });

            const auto corners = UI::BorderRadius(UI::Theme::CornerRadius(18));
            UI::BeginContainer(S("card_stage"), CanvasOptions().BackgroundColor(Color(22, 24, 40)));
            UI::BeginContainer(S("foil_card"), UI::ElementOptions{}.Column().JustifyContent(UI::JustifyContent::SpaceBetween)
                .Width(UI::SizePercent(88)).MaxWidth(UI::SizePixels(UI::Sp(440))).Height(UI::SizePixels(UI::Sp(256)))
                .Padding(UI::Padding(UI::Sp(28))).BorderRadius(corners)
                .BoxShadow(Renderer::ShadowStyle{ .ShadowColor = Color(0, 0, 10, 160), .BlurRadius = 24, .OffsetY = 12 }));
            {
                UI::Shader(S("foil"), Shaders::Hologram(p), Cover().BorderRadius(corners));
                const auto ink = Color(24, 21, 52);
                UI::Text(S("brand"), Label(S("LoopUI")), UI::TextOptions{}.FontSize(UI::Sp(32))
                    .FontWeight(Renderer::FontWeight::Black).FontColor(ink));
                UI::Text(S("edition"), Label(S("GALLERY PASS  /  001")), UI::TextOptions{}.FontFamily(UI::Theme::MonoFontFamily())
                    .FontSize(UI::Sp(13)).FontWeight(Renderer::FontWeight::SemiBold).FontColor(ink));
            }
            UI::EndContainer();
            UI::EndContainer();

            BeginSliders();
            Slider(S("iridescence"), S("Iridescence"), p.iridescence, 0, 1.6f, 0.05f);
            Slider(S("shine"), S("Shine"), p.shine, 0, 2, 0.05f);
            Slider(S("density"), S("Engraving density"), p.density, 16, 64, 1, 0);
            UI::EndContainer();
        }

        void RetroCrt()
        {
            auto& p = g->Crt;
            PresetRow(S("crt_tools"), p, {
                { S("arcade"), S("Arcade"), c_arcade },
                { S("vhs"), S("VHS"), { 0.18f, 0.85f, 4 } },
                { S("original"), S("Original"), {} },
            });

            auto scene = Shaders::Sunset();
            if (p.curvature || p.scanlines || p.fringing)
            {
                auto filter = p;
                filter.source = scene;
                scene = Shaders::RetroCrt(filter);
            }
            UI::Shader(S("crt_screen"), scene, CanvasOptions());

            BeginSliders();
            Slider(S("curvature"), S("Curvature"), p.curvature, 0, 0.25f);
            Slider(S("scanlines"), S("Scanlines"), p.scanlines, 0, 1);
            Slider(S("fringing"), S("RGB separation"), p.fringing, 0, 6, 0.1f, 1);
            UI::EndContainer();
        }

        void Example(const SChar* id, const SChar* title, const SChar* hint, void (*build)())
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            UI::Text(S("heading"), Label(title), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Large))
                .FontWeight(Renderer::FontWeight::SemiBold));
            UI::Text(S("hint"), Label(hint), SecondaryText());
            build();
            UI::EndContainer();
        }

        void BuildPage(PageId)
        {
            StoryHeader(S("Explore image filters, interactive materials and animated scenes built with WGSL."));
            Example(S("surface_playground"), S("Surface Playground"), UI::Settings::IsMotionReduced()
                ? S("Drag the surface to compare materials. Choose Full motion in Theme Studio to enable Play.")
                : S("Drag the surface or press Play. Try Glass, Light, Pill and Split to see the label and icon change contrast."), SurfacePlayground);
            UI::Divider(S("photo_divider"));
            Example(S("photo_studio"), S("Photo Studio"),
                S("Drag the divider to compare the original on the left with your edits on the right."), PhotoStudio);
            UI::Divider(S("aurora_divider"));
            Example(S("aurora"), S("Aurora"), S("Move your pointer across the sky to bend the ribbons of light."), Aurora);
            UI::Divider(S("card_divider"));
            Example(S("holographic_card"), S("Holographic Card"),
                S("Move your pointer over the card to shift the foil and reflections."), HolographicCard);
            UI::Divider(S("crt_divider"));
            Example(S("retro_crt"), S("Retro CRT"), S("Choose Original to compare the sunset without the CRT filter."), RetroCrt);
        }
    }

    void BuildWindowMaterialControls(UI::WindowMaterial material)
    {
        auto style = UI::Materials::GetWindowPreset(material);
        const Color background = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
        BeginSliders(S("backdrop_adjustments"));
        g->WindowTint.Build(S("Tint color"), S("backdrop_tint"), S("theme_backdrop_tint"), style.TintColor, background);
        OpacitySlider(S("backdrop_opacity"), S("Tint opacity"), style.TintOpacity, style.ResolvedTintOpacity(material));
        g->WindowFallback.Build(S("Fallback color"), S("backdrop_fallback"), S("theme_backdrop_fallback"), style.FallbackColor, background);
        UI::EndContainer();
        UI::Text(S("backdrop_hint"), Label(UI::GetEnvironment().WindowMaterial == UI::WindowMaterial::Solid
            ? S("Showing the fallback color while the window material is unavailable.")
            : S("Set tint opacity above zero to color the material. The fallback replaces it when transparency is unavailable.")), SecondaryText());
        UI::Materials::SetWindowPreset(material, style);
    }

    const DomainModule ShadersModule = { .Initialize = Initialize, .BuildPage = BuildPage, .Shutdown = Shutdown };
}
