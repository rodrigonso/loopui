#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "st_mary_lake.h"
#include "loopui_shaders/Aurora.h"
#include "loopui_shaders/Grid.h"
#include "loopui_shaders/Hologram.h"
#include "loopui_shaders/Photo.h"
#include "loopui_shaders/RetroCrt.h"
#include "loopui_shaders/Spectrum.h"
#include "loopui_shaders/Sunset.h"
#include <iterator>

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        Shaders::PhotoParams GoldenHour(f32 split) { return { 0.1f, 1.06f, 1.18f, 0.65f, split }; }
        constexpr Shaders::AuroraParams c_boreal{ .hue = 0.39f, .folds = 1, .glow = 1 };
        constexpr Shaders::HologramParams c_opal{ .iridescence = 0.85f, .shine = 1, .density = 44 };
        const Shaders::RetroCrtParams c_arcade{ .curvature = 0.1f, .scanlines = 0.62f, .fringing = 1.5f };
        constexpr const SChar* c_backgrounds[] = { S("Photo"), S("Spectrum"), S("Grid") };
        constexpr i32 c_backgroundCount = std::size(c_backgrounds);

        struct Playground
        {
            UI::ColorPicker::State* TintPicker = nullptr;
            bool RestoreThemeTint = false;
            Point32 Offset = {};
            Point32 DragStart = {};
            i32 Background = 0;
            i32 Shape = 0;
            bool Playing = false;
            f32 Phase = 0;
        };

        struct State
        {
            Playground Preview = {};
            Image::Handle Sample = {};
            Image::Handle Custom = {};
            const SChar* PhotoError = nullptr;
            Shaders::PhotoParams Photo = GoldenHour(0.5f);
            f32 PanelX = 0.5f;
            f32 PanelY = 0.5f;
            UI::LiquidGlassStyle Glass = {};
            Shaders::AuroraParams Sky = c_boreal;
            Shaders::HologramParams Foil = c_opal;
            Shaders::RetroCrtParams Crt = c_arcade;
        };

        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost*)
        {
            g = SArena_Push<State>(arena);
            g->Preview.TintPicker = UI::ColorPicker::MakeState();
        }

        void Shutdown()
        {
            UI::ColorPicker::ReleaseState(g->Preview.TintPicker);
            Image::Release(&g->Custom);
            Image::Release(&g->Sample);
        }

        bool Button(const SChar* id, const SChar* label)
        {
            return UI::Button::Build(id, Label(label), UI::Button::Options{}.Small()).Activated();
        }

        UI::ElementOptions CanvasOptions(u16 height = 350)
        {
            return UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(height)))
                .Overflow(UI::Overflow::Hidden).BorderRadius(UI::BorderRadius(UI::Sp(18)))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
        }

        UI::ElementOptions DragCanvasOptions(UI::Cursor cursor, u16 height = 350)
        {
            return CanvasOptions(height)
                .Clickable().Draggable().TouchAction(UI::TouchAction::None).SuppressInteractionOverlays()
                .SetCursor(cursor);
        }

        Rect32 BeginDragCanvas(const SChar* id, f32& x, f32* y = nullptr)
        {
            const auto& canvas = UI::BeginContainer(id, DragCanvasOptions(y ? UI::Cursor::SizeAll : UI::Cursor::SizeWE));
            const auto drag = UI::GetDragState(canvas.ID);
            const auto rect = canvas.Geometry.ContentRect;
            if ((!drag.DragID && !drag.Released) || rect.Right <= rect.Left || rect.Bottom <= rect.Top) return rect;
            const Point32 p = UI::GetMousePositionInScrollSpace(&canvas);
            x = fminf(1, fmaxf(0, (f32)(p.X - rect.Left) / (rect.Right - rect.Left)));
            if (y) *y = fminf(1, fmaxf(0, (f32)(p.Y - rect.Top) / (rect.Bottom - rect.Top)));
            return rect;
        }

        UI::ElementOptions Cover(i32 dx = 0, i32 dy = 0)
        {
            return UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(dy, -dx, -dy, dx));
        }

        void BeginPanel(const SChar* id, i32 dx, i32 dy)
        {
            UI::BeginContainer(id, Cover(dx, dy)
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center));
        }

        void BeginSliders()
        {
            UI::BeginGrid(S("adjustments"), UI::GridOptions{}.Width(UI::SizeFill()).MinColWidth(UI::Sp(244))
                .ColumnGap(UI::Sp(24)).RowGap(UI::Sp(12)));
        }

        bool Slider(const SChar* id, const SChar* name, f32& value, f32 low, f32 high, f32 step = 0.01f, u8 decimals = 2)
        {
            UI::BeginContainer(name, UI::ElementOptions{}.Column().Width(UI::SizeFill()).Gap(UI::Sp(4)));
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

        Image::Handle SamplePhoto()
        {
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
            BeginDragCanvas(S("photo_canvas"), p.split);
            UI::Image(S("photo"), Image::IsValid(g->Custom) ? g->Custom : SamplePhoto(), UI::ImageOptions{}
                .Width(UI::SizeFill()).Height(UI::SizeFill()).Fit(UI::ImageFit::Cover).Shader(Shaders::Photo(p)));
            UI::EndContainer();

            BeginSliders();
            Slider(S("exposure"), S("Exposure (EV)"), p.exposure, -2, 2, 0.05f);
            Slider(S("contrast"), S("Contrast"), p.contrast, 0, 2);
            Slider(S("saturation"), S("Saturation"), p.saturation, 0, 2);
            Slider(S("warmth"), S("Temperature"), p.warmth, -1, 1);
            Slider(S("split"), S("Before / after"), p.split, 0, 1);
            UI::EndGrid();
        }

        void SceneBackdrop(Playground& preview)
        {
            if (UI::Settings::IsMotionReduced()) preview.Playing = false;
            if (preview.Playing)
            {
                preview.Phase = fmodf(preview.Phase + UI::GetFrameDeltaMs() * 0.0001f, 1.0f);
                UI::RequestNextFrame(UI::FrameReason::Looping);
            }
            const i32 margin = UI::Sp(80);
            const i32 pan = (i32)roundf(margin * sinf(preview.Phase * TWO_PI));
            UI::BeginContainer(S("scene_backdrop"), UI::ElementOptions{}.Position(UI::Position::Absolute)
                .Inset(UI::Inset(0, -margin - pan, 0, -margin + pan)));
            if (preview.Background == 0)
                UI::Image(S("scene_photo"), SamplePhoto(), UI::ImageOptions{}
                    .Width(UI::SizeFill()).Height(UI::SizeFill()).Fit(UI::ImageFit::Cover));
            else if (preview.Background == 1)
                UI::Shader(S("scene_spectrum"), Shaders::Spectrum(), Cover());
            else
                UI::Shader(S("scene_grid"), Shaders::Grid(), Cover());
            UI::EndContainer();
        }

        void ScenePlayer(Playground& preview, const UI::Element& canvas)
        {
            const SChar* titles[c_backgroundCount] = { S("St. Mary Lake"), S("Spectrum"), S("Grid Study") };
            const bool card = preview.Shape == 0;
            const bool pill = preview.Shape == 1;
            const u16 width = UI::Sp(card ? 288 : pill ? 236 : 180);
            const u16 height = UI::Sp(card ? 160 : pill ? 76 : 180);
            const u16 radius = card ? UI::Theme::SurfaceRadius() : height / 2;
            const auto rect = canvas.Geometry.ContentRect;
            const auto drag = UI::GetDragState(canvas.ID);
            if (drag.Started) preview.DragStart = preview.Offset;
            if (drag.DragID || drag.Released)
            {
                preview.Offset.X = preview.DragStart.X + drag.Position.X - drag.PressPosition.X;
                preview.Offset.Y = preview.DragStart.Y + drag.Position.Y - drag.PressPosition.Y;
            }
            const i32 maxX = max(0, (rect.Right - rect.Left - width) / 2);
            const i32 maxY = max(0, (rect.Bottom - rect.Top - height) / 2);
            preview.Offset.X = clamp(preview.Offset.X, -maxX, maxX);
            preview.Offset.Y = clamp(preview.Offset.Y, -maxY, maxY);
            BeginPanel(S("scene_position"), preview.Offset.X, preview.Offset.Y);
            UI::BeginContainer(S("studio_card"), UI::ElementOptions{}.Width(UI::SizePixels(width))
                .MaxWidth(UI::SizePercent(96)).Height(UI::SizePixels(height)).Column()
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center).Gap(UI::Sp(8))
                .SurfaceBackground().BorderRadius(UI::BorderRadius(radius))
                .Border(UI::Border(1)).BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating)));
            {
                if (!pill)
                {
                    UI::Text(S("scene_label"), Label(S("NOW SHOWING")), SecondaryText()
                        .FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::Medium));
                    UI::Text(S("scene_title"), Label(titles[preview.Background]), UI::TextOptions{}
                        .FontSize(UI::Em(UI::Theme::Type::Large)).FontWeight(Renderer::FontWeight::SemiBold));
                    UI::BeginContainer(S("scene_steps"), UI::ElementOptions{}.Row().Gap(UI::Sp(4)));
                    for (i32 i = 0; i < c_backgroundCount; ++i)
                        UI::MakeElement(UI::KeyedID(S("step"), i), UI::ElementOptions{}
                            .Width(UI::SizePixels(UI::Sp(20))).Height(UI::SizePixels(UI::Sp(3)))
                            .BorderRadius(UI::BorderRadius(UI::Sp(2))).BackgroundColor(UI::Theme::GetColor(
                                i == preview.Background ? UI::Theme::ColorToken::Accent : UI::Theme::ColorToken::Border)));
                    UI::EndContainer();
                }
                UI::BeginContainer(S("scene_controls"), UI::ElementOptions{}.Row()
                    .AlignItems(UI::AlignItems::Center).Gap(UI::Sp(12)));
                const auto previous = UI::Button::BuildIcon(S("scene_previous"), UI::IconId::Previous, UI::Button::Options{}.Ghost());
                const auto play = UI::Button::BuildIcon(S("scene_play"), preview.Playing ? UI::IconId::Pause : UI::IconId::Play,
                    UI::Button::Options{}.Primary().Disabled(UI::Settings::IsMotionReduced()));
                const auto next = UI::Button::BuildIcon(S("scene_next"), UI::IconId::Next, UI::Button::Options{}.Ghost());
                UI::Tooltip::Build(S("previous_tip"), previous, Label(S("Previous background")));
                UI::Tooltip::Build(S("play_tip"), play, Label(preview.Playing ? S("Pause background") : S("Animate background")));
                UI::Tooltip::Build(S("next_tip"), next, Label(S("Next background")));
                if (previous.Activated()) preview.Background = (preview.Background + c_backgroundCount - 1) % c_backgroundCount;
                if (play.Activated()) preview.Playing = !preview.Playing;
                if (next.Activated()) preview.Background = (preview.Background + 1) % c_backgroundCount;
                UI::EndContainer();
            }
            UI::EndContainer();
            UI::EndContainer();
        }

        void OpacitySlider(const SChar* id, const SChar* name, Opt<f32>& field, f32 value)
        {
            if (Slider(id, name, value, 0, 1)) field = value;
        }

        template <typename Style>
        void PresetTint(Style& style)
        {
            auto& color = style.TintColor;
            UI::BeginContainer(S("preset_tint"), UI::ElementOptions{}.Column().Gap(UI::Sp(4)));
            UI::Text(S("label"), Label(S("Tint color")), SecondaryText());
            UI::BeginContainer(S("color_row"), RowOptions());
            auto& preview = g->Preview;
            const bool wasOpen = UI::ColorPicker::IsOpen(preview.TintPicker);
            const Color tint = color.Or(UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised));
            const auto picked = UI::ColorPicker::Build(S("tint_color"), preview.TintPicker, tint.WithOpacity(1));
            // Escape restores the original RGB, but an inherited tint must keep following the theme.
            if (!wasOpen && picked.Open) preview.RestoreThemeTint = !color;
            if (picked.Changed) color = picked.Value;
            if (picked.Committed) preview.RestoreThemeTint = false;
            if (wasOpen && !picked.Open && preview.RestoreThemeTint) color = {};
            if (UI::Button::Build(S("theme_tint"), Label(S("Use theme")), UI::Button::Options{}.Small().Ghost().Disabled(!color)).Activated())
                color = {};
            UI::EndContainer();
            UI::EndContainer();
            OpacitySlider(S("tint_opacity"), S("Tint opacity"), style.TintOpacity, style.ResolvedTintOpacity());
        }

        void GlassSliders(UI::LiquidGlassStyle& style, const SChar* blurId, f32 maxHighlight)
        {
            Slider(S("refraction"), S("Refraction"), style.Refraction, 0, 60, 1, 0);
            Slider(blurId, S("Blur radius"), style.BlurRadius, 0, 28, 1, 0);
            Slider(S("highlight"), S("Highlight"), style.Highlight, 0, maxHighlight);
        }

        void PresetControls(UI::SurfaceAppearance appearance, bool reset)
        {
            BeginSliders();
            if (appearance == UI::SurfaceAppearance::Frost)
            {
                auto style = reset ? UI::FrostStyle{} : UI::Effects::GetFrostPreset();
                PresetTint(style);
                OpacitySlider(S("luminosity"), S("Luminosity opacity"), style.LuminosityOpacity, style.ResolvedLuminosityOpacity());
                Slider(S("blur_sigma"), S("Blur sigma"), style.BlurSigma, 0, 60, 1, 0);
                Slider(S("saturation_boost"), S("Saturation"), style.SaturationBoost, 0, 2);
                Slider(S("noise_strength"), S("Noise strength"), style.NoiseStrength, 0, 0.2f);
                UI::Effects::SetFrostPreset(style);
            }
            else
            {
                auto style = reset ? UI::LiquidGlassStyle{} : UI::Effects::GetLiquidGlassPreset();
                PresetTint(style);
                GlassSliders(style, S("blur_radius"), 1);
                UI::Effects::SetLiquidGlassPreset(style);
            }
            UI::EndGrid();
        }

        void LiquidGlass()
        {
            UI::BeginContainer(S("glass_tools"), WrapRowOptions());
            auto& p = g->Glass;
            if (Button(S("clear_glass"), S("Clear"))) p = { .TintOpacity = 0, .Refraction = 14, .BlurRadius = 0, .Highlight = 0.75f };
            if (Button(S("prism"), S("Prism"))) p = { .TintOpacity = 0, .Refraction = 42, .BlurRadius = 2, .Highlight = 1.5f };
            if (Button(S("frost"), S("Frosted"))) p = { .TintOpacity = 0, .Refraction = 12, .BlurRadius = 22, .Highlight = 0.6f };
            if (Button(S("reset_glass"), S("Reset"))) { g->PanelX = g->PanelY = 0.5f; p = {}; }
            UI::EndContainer();

            const auto canvas = BeginDragCanvas(S("glass_canvas"), g->PanelX, &g->PanelY);
            {
                UI::Shader(S("spectrum"), Shaders::Spectrum(), Cover());
                UI::Text(S("lettering"), Label(S("Spectrum")), UI::TextOptions{}.FontSize(UI::Sp(86))
                    .FontWeight(Renderer::FontWeight::Black).FontColor(Color(255, 255, 255)));

                const i32 dx = (i32)roundf((canvas.Right - canvas.Left) * (g->PanelX - 0.5f));
                const i32 dy = (i32)roundf((canvas.Bottom - canvas.Top) * (g->PanelY - 0.5f));
                BeginPanel(S("glass_position"), dx, dy);
                UI::MakeElement(S("glass"), UI::ElementOptions{}
                    .Width(UI::SizePercent(88)).MaxWidth(UI::SizePixels(316)).Height(UI::SizePixels(178))
                    .BorderRadius(UI::BorderRadius(44))
                    .BoxShadow(Renderer::ShadowStyle{ .ShadowColor = Color(10, 5, 41, 64), .BlurRadius = 14 })
                    .BackdropShader(UI::Effects::LiquidGlass(p)));
                UI::EndContainer();
            }
            UI::EndContainer();

            BeginSliders();
            GlassSliders(p, S("blur"), 2);
            UI::EndGrid();
        }

        void Aurora()
        {
            auto& p = g->Sky;
            UI::BeginContainer(S("aurora_tools"), WrapRowOptions());
            if (Button(S("boreal"), S("Boreal"))) p = c_boreal;
            if (Button(S("orchid"), S("Orchid"))) p = { 0.62f, 1.25f, 0.95f };
            if (Button(S("ember"), S("Ember"))) p = { 0.94f, 0.65f, 1.2f };
            UI::EndContainer();

            UI::Shader(S("aurora_sky"), Shaders::Aurora(p), CanvasOptions());

            BeginSliders();
            Slider(S("hue"), S("Hue"), p.hue, 0, 1);
            Slider(S("folds"), S("Wave height"), p.folds, 0, 1.5f, 0.05f);
            Slider(S("glow"), S("Glow"), p.glow, 0, 2, 0.05f);
            UI::EndGrid();
        }

        void HolographicCard()
        {
            auto& p = g->Foil;
            UI::BeginContainer(S("foil_tools"), WrapRowOptions());
            if (Button(S("opal"), S("Opal"))) p = c_opal;
            if (Button(S("chrome"), S("Chrome"))) p = { 0, 1.3f, 56 };
            if (Button(S("rainbow"), S("Rainbow"))) p = { 1.6f, 0.8f, 32 };
            UI::EndContainer();

            const auto corners = UI::BorderRadius(UI::Sp(18));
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
            UI::EndGrid();
        }

        void RetroCrt()
        {
            auto& p = g->Crt;
            UI::BeginContainer(S("crt_tools"), WrapRowOptions());
            if (Button(S("arcade"), S("Arcade"))) p = c_arcade;
            if (Button(S("vhs"), S("VHS"))) p = { 0.18f, 0.85f, 4 };
            if (Button(S("original"), S("Original"))) p = {};
            UI::EndContainer();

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
            UI::EndGrid();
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
            StoryHeader(S("GRAPHICS"), S("Custom shaders"), S("Explore image filters, interactive materials and animated scenes built with WGSL."));
            Example(S("photo_studio"), S("Photo Studio"),
                S("Drag the divider to compare the original on the left with your edits on the right."), PhotoStudio);
            UI::Divider(S("glass_divider"));
            Example(S("liquid_glass"), S("Liquid Glass"),
                S("Drag the glass across the lettering to see how the edges bend the backdrop."), LiquidGlass);
            UI::Divider(S("aurora_divider"));
            Example(S("aurora"), S("Aurora"), S("Move your pointer across the sky to bend the ribbons of light."), Aurora);
            UI::Divider(S("card_divider"));
            Example(S("holographic_card"), S("Holographic Card"),
                S("Move your pointer over the card to shift the foil and reflections."), HolographicCard);
            UI::Divider(S("crt_divider"));
            Example(S("retro_crt"), S("Retro CRT"), S("Choose Original to compare the sunset without the CRT filter."), RetroCrt);
        }
    }

    void BuildSurfacePlayground()
    {
        auto& preview = g->Preview;
        UI::Text(S("scene_hint"), Label(UI::Settings::IsMotionReduced()
            ? S("Drag the surface to compare effects. Choose Full motion to animate the background.")
            : S("Drag the surface to compare effects. Press Play to animate the background.")), SecondaryText());
        const auto& canvas = UI::BeginContainer(S("scene_canvas"), DragCanvasOptions(UI::Cursor::SizeAll, 280));
        SceneBackdrop(preview);
        ScenePlayer(preview, canvas);
        UI::EndContainer();

        UI::BeginContainer(S("scene_tools"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
        const SChar* shapes[] = { S("Card"), S("Pill"), S("Circle") };
        const i32 background = Segmented(S("scene_background"), c_backgrounds, preview.Background);
        const i32 shape = Segmented(S("scene_shape"), shapes, preview.Shape);
        if (background >= 0) preview.Background = background;
        if (shape >= 0) preview.Shape = shape;
        if (Button(S("scene_center"), S("Center"))) preview.Offset = {};
        const auto appearance = UI::Settings::GetSurfaceAppearance();
        const bool hasEffect = appearance != UI::SurfaceAppearance::Solid;
        const bool reset = hasEffect && Button(S("reset_effect"), S("Reset effect"));
        UI::EndContainer();
        if (hasEffect) PresetControls(appearance, reset);
    }

    const DomainModule ShadersModule = { .Initialize = Initialize, .BuildPage = BuildPage, .Shutdown = Shutdown };
}
