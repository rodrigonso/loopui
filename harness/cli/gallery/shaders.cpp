#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "st_mary_lake.h"
#include "loopui_shaders/Aurora.h"
#include "loopui_shaders/Hologram.h"
#include "loopui_shaders/Photo.h"
#include "loopui_shaders/RetroCrt.h"
#include "loopui_shaders/Spectrum.h"
#include "loopui_shaders/Sunset.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        Shaders::PhotoParams GoldenHour(f32 split) { return { 0.1f, 1.06f, 1.18f, 0.65f, split }; }
        constexpr Shaders::AuroraParams c_boreal{ .hue = 0.39f, .folds = 1, .glow = 1 };
        constexpr Shaders::HologramParams c_opal{ .iridescence = 0.85f, .shine = 1, .density = 44 };
        const Shaders::RetroCrtParams c_arcade{ .curvature = 0.1f, .scanlines = 0.62f, .fringing = 1.5f };

        struct State
        {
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

        void Initialize(SArena* arena, GalleryHost*) { g = SArena_Push<State>(arena); }

        void Shutdown()
        {
            Image::Release(&g->Custom);
            Image::Release(&g->Sample);
        }

        bool Button(const SChar* id, const SChar* label)
        {
            return UI::Button::Build(id, Label(label), UI::Button::Options{}.Small()).Activated();
        }

        UI::ElementOptions CanvasOptions()
        {
            return UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(350)))
                .Overflow(UI::Overflow::Hidden).BorderRadius(UI::BorderRadius(UI::Sp(18)))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
        }

        Rect32 BeginDragCanvas(const SChar* id, f32& x, f32* y = nullptr)
        {
            const auto& canvas = UI::BeginContainer(id, CanvasOptions()
                .Clickable().Draggable().TouchAction(UI::TouchAction::None).SuppressInteractionOverlays()
                .SetCursor(y ? UI::Cursor::SizeAll : UI::Cursor::SizeWE));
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

        void BeginSliders()
        {
            UI::BeginGrid(S("adjustments"), UI::GridOptions{}.Width(UI::SizeFill()).MinColWidth(UI::Sp(244))
                .ColumnGap(UI::Sp(24)).RowGap(UI::Sp(12)));
        }

        void Slider(const SChar* id, const SChar* name, f32& value, f32 low, f32 high, f32 step, u8 decimals)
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
            if (!Image::IsValid(g->Sample))
            {
                const auto photo = Image::LoadFromMemory(g_st_mary_lake, sizeof(g_st_mary_lake));
                S_FAIL_IF(!photo.Succeeded(), S("Cannot decode the Gallery sample photo"));
                g->Sample = photo.Image;
            }
            BeginDragCanvas(S("photo_canvas"), p.split);
            UI::Image(S("photo"), Image::IsValid(g->Custom) ? g->Custom : g->Sample, UI::ImageOptions{}
                .Width(UI::SizeFill()).Height(UI::SizeFill()).Fit(UI::ImageFit::Cover).Shader(Shaders::Photo(p)));
            UI::EndContainer();

            BeginSliders();
            Slider(S("exposure"), S("Exposure (EV)"), p.exposure, -2, 2, 0.05f, 2);
            Slider(S("contrast"), S("Contrast"), p.contrast, 0, 2, 0.01f, 2);
            Slider(S("saturation"), S("Saturation"), p.saturation, 0, 2, 0.01f, 2);
            Slider(S("warmth"), S("Temperature"), p.warmth, -1, 1, 0.01f, 2);
            Slider(S("split"), S("Before / after"), p.split, 0, 1, 0.01f, 2);
            UI::EndGrid();
        }

        void LiquidGlass()
        {
            UI::BeginContainer(S("glass_tools"), WrapRowOptions());
            auto& p = g->Glass;
            if (Button(S("clear_glass"), S("Clear"))) p = { 14, 0, 0.75f };
            if (Button(S("prism"), S("Prism"))) p = { 42, 2, 1.5f };
            if (Button(S("frost"), S("Frosted"))) p = { 12, 22, 0.6f };
            if (Button(S("reset_glass"), S("Reset"))) { g->PanelX = g->PanelY = 0.5f; p = {}; }
            UI::EndContainer();

            const auto canvas = BeginDragCanvas(S("glass_canvas"), g->PanelX, &g->PanelY);
            {
                UI::Shader(S("spectrum"), Shaders::Spectrum(), Cover());
                UI::Text(S("lettering"), Label(S("Spectrum")), UI::TextOptions{}.FontSize(UI::Sp(86))
                    .FontWeight(Renderer::FontWeight::Black).FontColor(Color(255, 255, 255)));

                const i32 dx = (i32)roundf((canvas.Right - canvas.Left) * (g->PanelX - 0.5f));
                const i32 dy = (i32)roundf((canvas.Bottom - canvas.Top) * (g->PanelY - 0.5f));
                UI::BeginContainer(S("glass_position"), Cover(dx, dy)
                    .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center));
                UI::MakeElement(S("glass"), UI::ElementOptions{}
                    .Width(UI::SizePercent(88)).MaxWidth(UI::SizePixels(316)).Height(UI::SizePixels(178))
                    .BorderRadius(UI::BorderRadius(44))
                    .BoxShadow(Renderer::ShadowStyle{ .ShadowColor = Color(10, 5, 41, 64), .BlurRadius = 14 })
                    .BackdropShader(UI::Effects::LiquidGlass(p)));
                UI::EndContainer();
            }
            UI::EndContainer();

            BeginSliders();
            Slider(S("refraction"), S("Refraction"), p.Refraction, 0, 60, 1, 0);
            Slider(S("blur"), S("Blur radius"), p.BlurRadius, 0, 28, 1, 0);
            Slider(S("highlight"), S("Highlight"), p.Highlight, 0, 2, 0.05f, 2);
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
            Slider(S("hue"), S("Hue"), p.hue, 0, 1, 0.01f, 2);
            Slider(S("folds"), S("Wave height"), p.folds, 0, 1.5f, 0.05f, 2);
            Slider(S("glow"), S("Glow"), p.glow, 0, 2, 0.05f, 2);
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
            Slider(S("iridescence"), S("Iridescence"), p.iridescence, 0, 1.6f, 0.05f, 2);
            Slider(S("shine"), S("Shine"), p.shine, 0, 2, 0.05f, 2);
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
            Slider(S("curvature"), S("Curvature"), p.curvature, 0, 0.25f, 0.01f, 2);
            Slider(S("scanlines"), S("Scanlines"), p.scanlines, 0, 1, 0.01f, 2);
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

    const DomainModule ShadersModule = { .Initialize = Initialize, .BuildPage = BuildPage, .Shutdown = Shutdown };
}
