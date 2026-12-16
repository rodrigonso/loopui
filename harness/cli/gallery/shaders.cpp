#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "st_mary_lake.h"
#include "loopui_shaders/Blur.h"
#include "loopui_shaders/Glass.h"
#include "loopui_shaders/Photo.h"
#include "loopui_shaders/Spectrum.h"
#include "Blur.source.h"
#include "Glass.source.h"
#include "Photo.source.h"
#include "Spectrum.source.h"
#include <initializer_list>

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        struct GlassSettings
        {
            f32 Refraction = 26;
            f32 Blur = 4;
            f32 Highlight = 1;
        };

        struct CodeView
        {
            UI::TextEditor::State* Editor = nullptr;
            const u8* Source = nullptr;
        };

        Shaders::PhotoParams GoldenHour(f32 split) { return { 0.1f, 1.06f, 1.18f, 0.65f, split }; }

        struct State
        {
            Image::Handle Sample = {};
            Image::Handle Custom = {};
            const SChar* PhotoError = nullptr;
            Shaders::PhotoParams Photo = GoldenHour(0.5f);
            f32 PanelX = 0.5f;
            f32 PanelY = 0.5f;
            GlassSettings Glass = {};
            CodeView PhotoCode = {};
            CodeView GlassCode = {};
        };

        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost*) { g = SArena_Push<State>(arena); }

        void Shutdown()
        {
            Image::Release(&g->Custom);
            Image::Release(&g->Sample);
            if (g->PhotoCode.Editor) UI::TextEditor::ReleaseState(g->PhotoCode.Editor);
            if (g->GlassCode.Editor) UI::TextEditor::ReleaseState(g->GlassCode.Editor);
        }

        bool Button(const SChar* id, const SChar* label, bool active = false)
        {
            return UI::Button::Build(id, Label(label), UI::Button::Options{}.Small().Toggled(active)).Activated();
        }

        struct SourceFile
        {
            const SChar* Name;
            const u8* Data;
            u32 Size;

            template <size_t N>
            SourceFile(const SChar* name, const u8 (&bytes)[N]) : Name(name), Data(bytes), Size((u32)N) {}
        };

        void ShowSource(CodeView& view, SourceFile file)
        {
            if (!view.Editor) view.Editor = UI::TextEditor::MakeState();
            auto* text = SArena_PushArrayRaw<SChar>(UI::GetArena(), file.Size);
            const u32 length = SStr_FromUtf8((const char*)file.Data, file.Size, text, file.Size);
            UI::TextEditor::SetText(view.Editor, text, length);
            view.Source = file.Data;
        }

        bool EndTools(CodeView& view, std::initializer_list<SourceFile> files)
        {
            if (Button(S("view_code"), view.Source ? S("Show preview") : S("View shader code"), view.Source != nullptr))
            {
                if (view.Source) view.Source = nullptr;
                else ShowSource(view, *files.begin());
            }
            UI::EndContainer();
            if (!view.Source) return false;

            if (files.size() > 1)
            {
                UI::BeginContainer(S("source_files"), WrapRowOptions());
                for (const auto& file : files)
                    if (Button(file.Name, file.Name, file.Data == view.Source)) ShowSource(view, file);
                UI::EndContainer();
            }
            UI::TextEditor::Build(S("shader_code"), view.Editor, UI::TextEditor::Options{}.ReadOnly().LineNumbers(true)
                .FontFamily(UI::Theme::MonoFontFamily()).Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(400))));
            return true;
        }

        void BeginCanvas(const SChar* id, f32& x, f32* y = nullptr)
        {
            const auto& canvas = UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(350)))
                .Overflow(UI::Overflow::Hidden).BorderRadius(UI::BorderRadius(UI::Sp(18)))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center)
                .Clickable().Draggable().TouchAction(UI::TouchAction::None).SuppressInteractionOverlays()
                .SetCursor(y ? UI::Cursor::SizeAll : UI::Cursor::SizeWE));
            const auto drag = UI::GetDragState(canvas.ID);
            if (!drag.DragID && !drag.Released) return;
            const auto rect = canvas.Geometry.ContentRect;
            if (rect.Right <= rect.Left || rect.Bottom <= rect.Top) return;
            const Point32 p = UI::GetMousePositionInScrollSpace(&canvas);
            x = fminf(1, fmaxf(0, (f32)(p.X - rect.Left) / (rect.Right - rect.Left)));
            if (y) *y = fminf(1, fmaxf(0, (f32)(p.Y - rect.Top) / (rect.Bottom - rect.Top)));
        }

        UI::ElementOptions Cover()
        {
            return UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0));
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
            if (EndTools(g->PhotoCode, { { S("Photo.wgsl"), g_source_Photo } })) return;

            if (g->PhotoError) UI::Text(S("photo_error"), Label(g->PhotoError), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Danger)));
            if (!Image::IsValid(g->Sample))
            {
                const auto photo = Image::LoadFromMemory(g_st_mary_lake, sizeof(g_st_mary_lake));
                S_FAIL_IF(!photo.Succeeded(), S("Cannot decode the Gallery sample photo"));
                g->Sample = photo.Image;
            }
            BeginCanvas(S("photo_canvas"), p.split);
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

        Renderer::ShaderInput BlurBackdrop(f32 radius)
        {
            if (radius == 0) return Renderer::ShaderSource();
            const f32 scale = radius >= 8 ? 0.5f : 1.0f;
            const auto format = scale < 1 ? Renderer::ShaderFormat::RGBA16Float : Renderer::ShaderFormat::BGRA8;
            const auto source = Renderer::ShaderSource().AtScale(scale).WithFormat(format);
            const auto horizontal = Shaders::Blur({ .direction = { radius, 0 }, .source = source }).AtScale(scale).WithFormat(format);
            return Shaders::Blur({ .direction = { 0, radius }, .source = horizontal }).AtScale(scale).WithFormat(format);
        }

        void LiquidGlass()
        {
            UI::BeginContainer(S("glass_tools"), WrapRowOptions());
            auto& p = g->Glass;
            if (Button(S("clear_glass"), S("Clear"))) p = { 14, 0, 0.75f };
            if (Button(S("prism"), S("Prism"))) p = { 42, 2, 1.5f };
            if (Button(S("frost"), S("Frosted"))) p = { 12, 22, 0.6f };
            if (Button(S("reset_glass"), S("Reset"))) { g->PanelX = g->PanelY = 0.5f; p = {}; }
            if (EndTools(g->GlassCode, { { S("Glass.wgsl"), g_source_Glass }, { S("Blur.wgsl"), g_source_Blur },
                    { S("Spectrum.wgsl"), g_source_Spectrum } })) return;

            BeginCanvas(S("glass_canvas"), g->PanelX, &g->PanelY);
            UI::Shader(S("spectrum"), Shaders::Spectrum(), Cover());
            UI::Text(S("lettering"), Label(S("Spectrum")), UI::TextOptions{}.FontSize(UI::Sp(86))
                .FontWeight(Renderer::FontWeight::Black).FontColor(Color(255, 255, 255)));
            const auto panel = Shaders::Glass({ .center = { g->PanelX, g->PanelY }, .refraction = p.Refraction,
                .highlight = p.Highlight, .blurred = BlurBackdrop(p.Blur) });
            UI::BeginContainer(S("glass"), Cover().BackdropShader(panel));
            UI::EndContainer();
            UI::EndContainer();

            BeginSliders();
            Slider(S("refraction"), S("Refraction"), p.Refraction, 0, 60, 1, 0);
            Slider(S("blur"), S("Blur radius"), p.Blur, 0, 28, 1, 0);
            Slider(S("highlight"), S("Highlight"), p.Highlight, 0, 2, 0.05f, 2);
            UI::EndGrid();
        }

        void BeginExample(const SChar* id, const SChar* title, const SChar* hint)
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            UI::Text(S("heading"), Label(title), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Large))
                .FontWeight(Renderer::FontWeight::SemiBold));
            UI::Text(S("hint"), Label(hint), SecondaryText());
        }

        void BuildPage(PageId)
        {
            StoryHeader(S("GRAPHICS"), S("Custom shaders"), S("Adjust an image or transform the UI behind a surface with WGSL shaders."));
            BeginExample(S("photo_studio"), S("Photo Studio"), S("Drag the divider to compare the original on the left with your edits on the right."));
            PhotoStudio();
            UI::EndContainer();

            UI::Divider(S("examples_divider"));
            BeginExample(S("liquid_glass"), S("Liquid Glass"), S("Drag the glass across the lettering to see how the edges bend the backdrop."));
            LiquidGlass();
            UI::EndContainer();
        }
    }

    const DomainModule ShadersModule = { .Initialize = Initialize, .BuildPage = BuildPage, .Shutdown = Shutdown };
}
