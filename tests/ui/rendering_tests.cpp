#include "tests/ui/support.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/renderer/internal/draw_list.h"
#include "loopui/renderer/internal/image_cache.h"
#include "loopui/renderer/internal/text.h"
#if S_PLATFORM_WINDOWS
#include "loopui/renderer/d3d11/d3d11_renderer_internal.h"
#endif
#include "loopui/renderer/image.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/materials.h"
#include "loopui/ui/settings.h"
#include "loopui_shaders/Photo.h"
#include "loopui_shaders/ShaderProbe.h"

namespace UiTests
{
    struct RendererShapeShadingApp
    {
        static void Render(UI::Element*)
        {
            Renderer::FillRect({ 0, 0, 640, 480 }, Color(0, 0, 0));
            Renderer::FillEllipse(320.0f, 100.0f, 100.0f, 10.0f, Color(255, 255, 255));
            Renderer::FillGradient({ 20, 200, 620, 260 }, { Color(0, 0, 0), Color(255, 255, 255), 45.0f }, 0, 0, 0, 0);
        }

        static void Build() { UI::MakeElement(S("canvas"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).RenderForeground(Render)); }
    };

    void Renderer_EllipseAndGradient_PreservesEdgeCoverageAndDirection()
    {
        Session* app = OpenFor<RendererShapeShadingApp>();
        DO(app->Engine, "wait --frames 2");
        auto grey = [&](u32 x, u32 y)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %u,%u"), x, y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            const SChar* hex = color && Json::IsString(color) ? Json::AsString(color) : S("#00000000");
            u32 value = 0;
            for (u32 i = 1; i < 3; i++) value = value * 16 + (u32)(hex[i] <= u'9' ? hex[i] - u'0' : (hex[i] | 0x20) - u'a' + 10);
            return value;
        };

        u32 partialRows = 0;
        for (u32 y = 86; y <= 94; y++)
        {
            const u32 value = grey(320, y);
            partialRows += value > 0x10 && value < 0xF0;
        }
        CHECK(partialRows >= 1);

        CHECK(grey(618, 201) > 0xD0);
        CHECK(grey(21, 258) < 0x30);
        CHECK(grey(21, 201) < 0x10);
        CHECK(grey(618, 258) > 0xF0);
        Close(app);
    }

    struct RendererRoundedClipApp
    {
        static void Build()
        {
            UI::BeginContainer(S("bg"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color(0, 0, 0)));
            {
                UI::BeginContainer(S("clip"), UI::ElementOptions{}
                                                  .Width(UI::SizePixels(400))
                                                  .Height(UI::SizePixels(400))
                                                  .Overflow(UI::Overflow::Hidden)
                                                  .BorderRadius(UI::BorderRadius(24, 0, 0, 24)));
                {
                    UI::BeginContainer(S("fill"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Height(UI::SizeFill())
                                                      .BackgroundColor(Color(255, 0, 0)));
                    {
                        UI::MakeElement(S("overlay"), UI::ElementOptions{}
                                                          .Position(UI::Position::Absolute)
                                                          .Inset(UI::Inset(100, 100, UI::InsetAuto, UI::InsetAuto))
                                                          .Width(UI::SizePixels(200))
                                                          .Height(UI::SizePixels(200))
                                                          .BackgroundColor(Color(0, 0, 255, 128)));
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void Renderer_SplitRoundedClip_PaintsOpaqueFillWithoutSeams()
    {
        Session* app = OpenFor<RendererRoundedClipApp>();
        DO(app->Engine, "wait --frames 2");

        auto hexAt = [&](u32 x, u32 y) -> const SChar*
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %u,%u"), x, y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            return color && Json::IsString(color) ? Json::AsString(color) : S("");
        };

        CHECK(SStr_Compare(hexAt(2, 2), S("#000000ff")) == 0);
        CHECK(SStr_Compare(hexAt(2, 397), S("#000000ff")) == 0);
        CHECK(SStr_Compare(hexAt(397, 2), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(397, 397), S("#ff0000ff")) == 0);

        CHECK(SStr_Compare(hexAt(50, 24), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 25), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 26), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 200), S("#ff0000ff")) == 0);
        CHECK(SStr_Compare(hexAt(50, 375), S("#ff0000ff")) == 0);

        const SChar* blended = hexAt(200, 200);
        CHECK(SStr_Compare(blended, S("#ff0000ff")) != 0);
        CHECK(SStr_Compare(blended, S("#0000ffff")) != 0);
        CHECK(SStr_Compare(blended, S("#000000ff")) != 0);
        Close(app);
    }

    struct RendererTargetApp
    {
        static void Build() {}

        Session* Host = OpenFor<RendererTargetApp>();
        Renderer::Target* Target = Renderer::CreateTarget();
        SArenaTemp Scratch = SArena_BeginScratch();

        RendererTargetApp() = default;
        RendererTargetApp(const RendererTargetApp&) = delete;
        RendererTargetApp& operator=(const RendererTargetApp&) = delete;

        ~RendererTargetApp()
        {
            SArena_EndScratch(Scratch);
            Renderer::DestroyTarget(Target);
            Close(Host);
        }

        void Begin(Size32 size, f32 scale = 1, Color clear = {}, Renderer::AlphaMode alpha = Renderer::AlphaMode::Opaque) const
        {
            Renderer::BeginFrame(Target, size, scale, { clear, alpha });
        }

        Image::Pixels Read(Rect32 rect) const
        {
            const auto pixels = Renderer::ReadTarget(Target, rect, Scratch.Arena);
            if (!CHECK(pixels.Data && pixels.Width == (u32)(rect.Right - rect.Left)
                && pixels.Height == (u32)(rect.Bottom - rect.Top))) return {};
            return pixels;
        }

        Image::Pixels ReadRow(i32 y, i32 width, i32 x = 0) const
        {
            return Read({ x, y, x + width, y + 1 });
        }
    };

    void Image_TextureCacheReset_ReloadsEncodedImagesAndLosesDiscardedPixels()
    {
        RendererTargetApp app;
        const u8 pixels[] = { 255, 255, 255, 255, 0, 0, 0, 255 };
        const auto scratch = SArena_BeginScratch();
        u8* png = nullptr;
        u32 size = 0;
        CHECK(Image::EncodePng(scratch.Arena, { 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied }, &png, &size));
        CHECK(Image::LoadFromMemory(png, size, { .Decode = { .MaxDecodedBytes = 7 } }).Error == Image::Error::DecodedDataTooLarge);
        Image::Handle encoded = Image::LoadFromMemory(png, size).Image;
        SArena_EndScratch(scratch);
        Image::Handle discarded = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false, .DiscardPixels = true }).Image;
        CHECK(Image::IsValid(encoded) && Image::IsValid(discarded));

        auto draw = [&]()
        {
            app.Begin({ 16, 8 });
            Renderer::DrawImage(encoded, { 0, 0, 8, 8 });
            Renderer::DrawImage(discarded, { 8, 0, 16, 8 });
            const u32 count = Renderer::Internal::CurrentDrawList().Instances.Count;
            Renderer::EndFrame();
            return count;
        };
        CHECK(draw() == 2);
        CHECK(draw() == 2);
        Renderer::ClearImageTextures();
        CHECK(draw() == 1);
        CHECK(Image::GetInfo(encoded).Status == Image::Status::Ready);
        CHECK(Image::GetInfo(discarded).Status == Image::Status::Lost);
        Image::Release(&discarded);
        Image::Release(&encoded);
    }

    static Renderer::Shader UntintedFrost(f32 sigma = UI::FrostStyle{}.BlurSigma)
    {
        return UI::Materials::Frost({ .TintOpacity = 0, .LuminosityOpacity = 0, .BlurSigma = sigma, .NoiseStrength = 0 });
    }

    static Renderer::Shader GlassLens(f32 refraction, f32 sigma = 0)
    {
        return UI::Materials::Glass({ .TintOpacity = 0, .Refraction = refraction, .BlurSigma = sigma, .Highlight = 0 });
    }

    struct BlurProfile
    {
        f32 Energy = 0;
        f32 Moment = 0;

        f32 Sigma() const { return sqrtf(Moment / Energy); }
    };

    static BlurProfile MeasureBlur(Image::Pixels row, u8 background = 0)
    {
        BlurProfile profile;
        for (u32 x = 0; x < row.Width; ++x)
        {
            const auto value = max(0, row.Data[x * 4] - background);
            const f32 dx = x + 0.5f - row.Width * 0.5f;
            profile.Energy += value;
            profile.Moment += value * dx * dx;
        }
        return profile;
    }

    static auto MatchRow(Image::Pixels row)
    {
        return [row](u32 x, u8 r, u8 g, u8 b, u8 a = 255)
        {
            if (x >= row.Width || !row.Data) return false;
            const auto* c = row.Data + x * 4;
            return c[2] == r && c[1] == g && c[0] == b && c[3] == a;
        };
    }

    void Renderer_CanceledFrame_KeepsGlyphsWithoutPresenting()
    {
        RendererTargetApp app;
        const auto text = SString_Literal(app.Scratch.Arena, S("Atlas"));
        const Rect32 bounds = { 0, 0, 96, 40 };
        const auto draw = [&] { Renderer::DrawString(text, bounds, Color(0xffffff), { nullptr, 27 }); };
        app.Begin({ 96, 40 });
        draw();
        Renderer::CancelFrame();
        CHECK(!Renderer::ReadTarget(app.Target, bounds, app.Scratch.Arena).Data);
        app.Begin({ 0, 0 });
        Renderer::CancelFrame();
        app.Begin({ 96, 40 });
        draw();
        CHECK(Renderer::EndFrame());
        const auto frame = Renderer::ReadTarget(app.Target, bounds, app.Scratch.Arena);
        bool ink = false;
        for (u32 y = 0; y < frame.Height && !ink; ++y)
            for (u32 x = 0; x < frame.Width; ++x)
                if (frame.Data[y * frame.Stride + x * 4]) ink = true;
        CHECK(ink);
    }

    void GlyphCache_FontChurnAndPlotReset_RefreshesLiveGlyphs()
    {
        using namespace Renderer;
        RendererTargetApp app;
        Text::ShapedText shape = {};
        if (!CHECK(Text::ShapeOwned({ S("W"), 1, { nullptr, 16 } }, app.Scratch.Arena, &shape))) return;
        app.Begin({ 128, 128 });
        const auto& run = shape.Runs[0];
        auto acquire = [&](u16 size)
        {
            return GlyphAtlas::AcquireGlyph(run.FontId, run.FontHandle, shape.Glyphs[0].GlyphIndex, (u16)(size * 64), {});
        };
        for (u16 size = 12; size < 84; ++size)
        {
            MeasureFontMetrics({ nullptr, size });
            CHECK(acquire(size));
        }

        GlyphAtlas::OnRasterizationParamsChanged();
        const auto* first = acquire(84);
        const auto* second = acquire(12);
        CHECK(first && second && (first->PageHandle != second->PageHandle || first->X != second->X || first->Y != second->Y));
        CHECK(EndFrame());
        Text::Release(&shape);
    }

    void GlyphCache_PagePressure_RetriesAfterEvictionGrace()
    {
        using namespace Renderer;
        RendererTargetApp app;
        Text::ShapedText shape = {};
        if (!CHECK(Text::ShapeOwned({ S("W"), 1, { nullptr, 16 } }, app.Scratch.Arena, &shape))) return;
        const auto& run = shape.Runs[0];
        auto acquire = [&](u16 size)
        {
            return GlyphAtlas::AcquireGlyph(run.FontId, run.FontHandle, shape.Glyphs[0].GlyphIndex, (u16)(size * 64), {});
        };

        app.Begin({ 64, 64 });
        u16 size = 820;
        while (size < 900 && acquire(size)) ++size;
        CHECK(size > 820 && size < 900);
        CHECK(EndFrame());
        for (u32 age = 1; age <= GlyphAtlas::c_plotEvictionGraceFrames; ++age)
        {
            app.Begin({ 64, 64 });
            CHECK((acquire(size) != nullptr) == (age == GlyphAtlas::c_plotEvictionGraceFrames));
            CHECK(EndFrame());
        }
        Text::Release(&shape);
    }

    void Renderer_FrameAlpha_SwitchesClearAndBlendingOnOneTarget()
    {
        RendererTargetApp app;
        const Color clear(255, 128, 0, 128);
        app.Begin({ 8, 4 }, 1, clear);
        CHECK(Renderer::EndFrame());
        CHECK(MatchRow(app.ReadRow(0, 1))(0, 255, 128, 0));

        app.Begin({ 8, 4 }, 1, clear, Renderer::AlphaMode::Premultiplied);
        Renderer::FillRect({ 4, 0, 8, 4 }, Color(0, 0, 255, 128));
        CHECK(Renderer::EndFrame());
        const auto pixel = MatchRow(app.ReadRow(2, 8));
        CHECK(pixel(1, 128, 64, 0, 128));
        CHECK(pixel(6, 64, 32, 128, 192));

        app.Begin({ 8, 4 }, 1, Color(255, 128, 64, 0), Renderer::AlphaMode::Premultiplied);
        CHECK(Renderer::EndFrame());
        CHECK(MatchRow(app.ReadRow(0, 1))(0, 0, 0, 0, 0));

        app.Begin({ 8, 4 });
        CHECK(Renderer::EndFrame());
        CHECK(MatchRow(app.ReadRow(0, 1))(0, 0, 0, 0));
    }

    void Renderer_OffscreenBackdrop_UsesRequestedFallback()
    {
        using UI::WindowMaterial;
        using UI::Materials::SetWindowPreset;
        Session* app = OpenFor<RendererTargetApp>();
        const auto checkBackground = [&](Color expected)
        {
            DO(app->Engine, "wait --frames 1");
            const auto scratch = SArena_BeginScratch();
            const auto row = Host::ReadFrame(app->Host, { 0, 0, 1, 1 }, scratch.Arena);
            CHECK(MatchRow(row)(0, expected.R, expected.G, expected.B));
            SArena_EndScratch(scratch);
        };
        const Color background = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
        const UI::WindowMaterialStyle style = {
            .TintColor = Color(0xff0000), .TintOpacity = 1, .FallbackColor = Color(12, 34, 56, 0)
        };
        CHECK(SetWindowPreset(WindowMaterial::Frost, style));
        CHECK(!SetWindowPreset(WindowMaterial::Frost, { .TintOpacity = 1.1f }));
        CHECK(!SetWindowPreset(WindowMaterial::Solid, style));
        CHECK(!SetWindowPreset(WindowMaterial::Count, style));
        CHECK(UI::Materials::GetWindowPreset(WindowMaterial::Frost) == style);
        CHECK(UI::Settings::GetWindowMaterial() == WindowMaterial::Solid);
        checkBackground(background);

        UI::Settings::SetWindowMaterial(WindowMaterial::Frost);
        checkBackground(*style.FallbackColor);
        UI::Settings::SetWindowMaterial(WindowMaterial::Subtle);
        checkBackground(background);
        UI::Settings::SetWindowMaterial(WindowMaterial::Frost);
        checkBackground(*style.FallbackColor);
        CHECK(SetWindowPreset(WindowMaterial::Frost, {}));
        checkBackground(background);
        Close(app);
    }

    void Renderer_PartiallyCoveredText_ResolvesEachVisibleRunAsAUnit()
    {
        using namespace Renderer;
        RendererTargetApp app;
        app.Begin({ 256, 96 }, 1, Color(0, 0, 0, 0), AlphaMode::Premultiplied);
        DrawListEnableClearType();
        constexpr Rect32 panel = { 0, 0, 72, 64 };
        FillRect(panel, Color(0xffffff));
        const auto text = SString_Literal(app.Scratch.Arena, S("MMMMMMMM"));
        const TextSpan firstRun = { .Length = 2, .FontSize = 16 };
        const auto& instances = Internal::CurrentDrawList().Instances;
        const auto draw = [&] { DrawString(text, { 8, 0, 248, 64 }, Color(0), &firstRun, 1, { nullptr, 20 }); };

        const u32 start = instances.Count;
        draw();
        if (CHECK(instances.Count == start + 8))
        {
            const auto* glyphs = instances.Data + start;
            const auto& secondRunStart = glyphs[firstRun.Length];
            CHECK(secondRunStart.PosX + secondRunStart.SizeW < panel.Right);
            CHECK(glyphs[7].PosX > panel.Right);
            for (u32 i = 0; i < 8; ++i)
                CHECK(glyphs[i].Flags == (u32)(i < firstRun.Length ? ShadingType::GlyphClearType : ShadingType::GlyphGrayscale));
        }

        const u32 clipped = instances.Count;
        PushClipRect({ 0, 0, panel.Right, 96 });
        draw();
        PopClipRect();
        CHECK(instances.Count > clipped + firstRun.Length);
        for (u32 i = clipped; i < instances.Count; ++i) CHECK(instances.Data[i].Flags == (u32)ShadingType::GlyphClearType);
        CHECK(EndFrame());
    }

    void Renderer_AlternatingPathLoads_KeepBuffersUntilDemandStaysLow()
    {
        using namespace Renderer;
        RendererTargetApp app;
        PathBuilder line(app.Scratch.Arena, 2);
        line.MoveTo(1, 4).LineTo(8, 4);
        const auto stroke = PathStyle{}.Stroke(Color(0xffffff), 2);
        auto render = [&](u32 lines)
        {
            app.Begin({ 672, 16 });
            for (u32 i = 0; i < lines; ++i) DrawPath(line.View(), stroke);
            EndFrame();
        };

        render(1024);
        const auto& list = Internal::CurrentDrawList();
        const u32 vertices = list.PathVertices.Capacity;
        const u32 indices = list.PathIndices.Capacity;
        CHECK(vertices > list.PathVertices.Minimum && indices > list.PathIndices.Minimum);
#if S_PLATFORM_WINDOWS
        const auto& pipeline = g_rendererState->PathPipeline;
        const u32 gpuVertices = pipeline.Vertices.Capacity;
        const u32 gpuIndices = pipeline.Indices.Capacity;
#endif
        for (u32 cycle = 0; cycle < 3; ++cycle)
        {
            for (u32 i = 0; i < FrameState::c_shrinkCooldownFrames; ++i)
                render(i == 1 ? 1024 : 1 + cycle);
            CHECK(list.PathVertices.Capacity == vertices && list.PathIndices.Capacity == indices);
#if S_PLATFORM_WINDOWS
            CHECK(pipeline.Vertices.Capacity == gpuVertices && pipeline.Indices.Capacity == gpuIndices);
#endif
        }

        for (u32 i = 0; i < FrameState::c_shrinkCooldownFrames; ++i) render(0);
        CHECK(list.PathVertices.Capacity == list.PathVertices.Minimum && list.PathIndices.Capacity == list.PathIndices.Minimum);
#if S_PLATFORM_WINDOWS
        CHECK(pipeline.Vertices.Capacity == list.PathVertices.Minimum && pipeline.Indices.Capacity == list.PathIndices.Minimum);
#endif
        render(1);
        CHECK(MatchRow(app.ReadRow(4, 9))(4, 255, 255, 255));
    }

    void Renderer_CutoutShadow_SkipsInteriorAndPreservesClippedEdges()
    {
        RendererTargetApp app;
        app.Begin({ 480, 240 }, 1.25f);
        Renderer::PushClipRect({ 24, 24, 360, 168 }, 24);
        Renderer::DrawShadow({ 32, 32, 352, 160 }, { Color(255, 255, 255), 16, 0, 4, -2 }, 16, 0, 32, 8);
        Renderer::PopClipRect();

        const auto& list = Renderer::Internal::CurrentDrawList();
        CHECK(list.Commands.Count == 1);
        for (u32 i = 0; i < list.Instances.Count; ++i)
        {
            const auto& clip = list.Clips.Data[list.Instances.Data[i].ClipIndex];
            CHECK(clip.Right <= 80 || clip.Left >= 400 || clip.Bottom <= 48 || clip.Top >= 192);
        }
        Renderer::EndFrame();

        const auto frame = Renderer::ReadTarget(app.Target, { 0, 0, 480, 240 }, app.Scratch.Arena);
        if (!CHECK(frame.Data && frame.Width == 480 && frame.Height == 240)) return;
        auto value = [&](u32 x, u32 y) { return frame.Data[y * frame.Stride + x * 4]; };
        CHECK(value(240, 120) == 0 && value(31, 31) == 0 && value(451, 120) == 0);
        CHECK(value(240, 35) > 0 && value(240, 205) > 0);
        CHECK(value(35, 120) > 0 && value(445, 120) > 0);
        CHECK(value(40, 40) > 0 && value(40, 41) > 0);
    }

    void Renderer_Frost_FiltersAndClampsSamplingToRegion()
    {
        RendererTargetApp app;
        app.Begin({ 32, 24 }, 1, Color(255, 0, 0));
        const Rect32 region = { 11, 7, 14, 10 };
        Renderer::FillRect(region, Color(0, 255, 0));
        Renderer::FillRect({ 13, 7, 14, 10 }, Color(0, 0, 255));
        const auto frost = UntintedFrost();
        Renderer::DrawBackdropShader(frost, region);
        Renderer::FillRect({ 15, 7, 16, 10 }, Color(255, 255, 255));
        Renderer::FillRect({ 16, 7, 20, 11 }, Color(0, 0, 0));
        Renderer::FillRect({ 16, 7, 17, 8 }, Color(255, 255, 255));
        Renderer::DrawBackdropShader(frost, { 16, 7, 20, 11 });
        const auto& list = Renderer::Internal::CurrentDrawList();
        const u32 before = list.Commands.Count;
        const auto opaque = UI::Materials::Frost({ .TintColor = Color(30, 60, 90, 128), .TintOpacity = 1 });
        Renderer::DrawBackdropShader(opaque, { 20, 7, 24, 11 });
        CHECK(list.Commands.Count == before + 1);
        Renderer::EndFrame();

        const auto pixel = MatchRow(app.ReadRow(8, 24));
        CHECK(pixel(12, 0, 159, 96));
        CHECK(pixel(14, 255, 0, 0) && pixel(15, 255, 255, 255));
        CHECK(pixel(18, 16, 16, 16));
        CHECK(pixel(22, 30, 60, 90));
    }

    void Renderer_Frost_PreservesSharpPixelsAndLogicalBlurRadius()
    {
        RendererTargetApp app;
        for (const f32 sigma : { 0.0f, 0.9f })
        {
            app.Begin({ 64, 32 });
            Renderer::FillRect({ 31, 0, 32, 32 }, Color(0xffffff));
            Renderer::DrawBackdropShader(UntintedFrost(sigma), { 0, 0, 64, 32 });
            Renderer::EndFrame();
            const auto row = app.ReadRow(16, 64);
            if (!row.Data) return;
            const auto center = row.Data[31 * 4];
            const auto neighbor = row.Data[30 * 4];
            CHECK(sigma == 0 ? center == 255 && neighbor == 0 : center > neighbor && neighbor > 0);
        }

        for (const f32 scale : { 1.0f, 1.5f, 2.0f })
        {
            for (const f32 sigma : { UI::FrostStyle::Light().BlurSigma, UI::FrostStyle::Regular().BlurSigma, UI::FrostStyle::Heavy().BlurSigma })
            {
                const u32 width = (u32)(480 * scale);
                app.Begin({ width, (u32)(64 * scale) }, scale);
                Renderer::FillRect({ 236, 0, 244, 64 }, Color(0xffffff));
                Renderer::DrawBackdropShader(UntintedFrost(sigma), { 0, 0, 480, 64 });
                Renderer::EndFrame();
                const auto row = app.ReadRow(32, width);
                if (!row.Data) return;
                const auto profile = MeasureBlur(row);
                if (!CHECK(fabsf(profile.Energy / scale - 8 * 255) < 0.15f * 8 * 255)) return;
                CHECK(fabsf(profile.Sigma() / scale - sigma) < 0.10f * sigma);
            }
        }
    }

    void Renderer_Glass_RefractsAndBlursBackdrop()
    {
        RendererTargetApp app;
        app.Begin({ 192, 64 });
        Renderer::FillRect({ 4, 0, 9, 64 }, Color(0, 255, 0));
        Renderer::FillRect({ 144, 0, 192, 64 }, Color(255, 255, 255));
        const auto& list = Renderer::Internal::CurrentDrawList();
        const u32 before = list.Commands.Count;
        Renderer::DrawBackdropShader(GlassLens(0.5f), { 0, 0, 96, 64 });
        CHECK(list.Commands.Count == before + 2);
        Renderer::DrawBackdropShader(GlassLens(0, 1.6f), { 96, 0, 192, 64 });
        Renderer::EndFrame();

        const auto row = app.ReadRow(32, 192);
        const auto pixel = MatchRow(row);
        CHECK(pixel(1, 0, 255, 0) && pixel(48, 0, 0, 0));
        CHECK(row.Data && row.Data[143 * 4] > 0 && row.Data[144 * 4] < 255);
        CHECK(pixel(110, 0, 0, 0) && pixel(180, 255, 255, 255));
    }

    void Renderer_Glass_FollowsEdgesAndLeavesInteriorUndistorted()
    {
        RendererTargetApp app;
        app.Begin({ 192, 96 });
        Renderer::FillRect({ 12, 12, 16, 16 }, Color(255, 255, 255));
        Renderer::FillRect({ 47, 12, 50, 16 }, Color(0, 255, 0));
        Renderer::FillRect({ 80, 35, 96, 36 }, Color(0xffffff));
        Renderer::FillRect({ 47, 40, 50, 56 }, Color(255, 0, 0));
        Renderer::DrawBackdropShader(GlassLens(0.5f), { 0, 0, 192, 96 }, { .CornerRadii = { 32, 0, 0, 0 } });
        Renderer::EndFrame();

        const auto corner = MatchRow(app.ReadRow(10, 192));
        const auto top = MatchRow(app.ReadRow(3, 192));
        const auto shoulder = app.ReadRow(35, 192);
        const auto interior = MatchRow(app.ReadRow(48, 192));
        CHECK(corner(10, 255, 255, 255));
        CHECK(top(48, 0, 255, 0));
        CHECK(shoulder.Data && shoulder.Data[88 * 4] > 230);
        CHECK(interior(48, 255, 0, 0) && interior(46, 0, 0, 0));
    }

    void Renderer_Glass_LinearRefractionPreservesOrderAndCenter()
    {
        RendererTargetApp app;
        const auto render = [&](f32 strength)
        {
            app.Begin({ 128, 64 });
            Renderer::FillGradient({ 0, 0, 128, 64 }, { Color(0x000000), Color(0xffffff), 0.0f }, 0, 0, 0, 0);
            Renderer::DrawBackdropShader(GlassLens(strength), { 0, 0, 128, 64 }, { .CornerRadii = { 32, 32, 32, 32 } });
            Renderer::EndFrame();
            return app.ReadRow(32, 128);
        };

        const auto flat = render(0);
        const auto half = render(0.5f);
        const auto full = render(1);
        if (!flat.Data || !half.Data || !full.Data) return;
        const auto shift = [&](u32 x) { return full.Data[x * 4] - flat.Data[x * 4]; };
        CHECK(shift(2) >= 24 && shift(2) > shift(0));
        CHECK(shift(2) > shift(8) && shift(8) > shift(14) && shift(14) > 0);
        CHECK(shift(14) * 5 < shift(2) * 2);
        CHECK(abs(2 * (half.Data[8] - flat.Data[8]) - shift(2)) <= 2);
        constexpr u32 inset = 24 * 4;
        CHECK(memcmp(flat.Data + inset, full.Data + inset, flat.Width * 4 - 2 * inset) == 0);
        for (const auto row : { full, app.ReadRow(12, 128) })
        {
            if (!row.Data) return;
            // At full refraction, four pixels can span less than one 8-bit gradient level.
            const auto value = [&](u32 x) { return row.Data[x * 4]; };
            for (u32 x = 12; x <= 120; x += 4)
            {
                CHECK(value(x) >= value(x - 4));
                if (x >= 16) CHECK(value(x) > value(x - 8));
            }
        }
    }

    void Renderer_Glass_CornerTaperNarrowsTheRefractingRim()
    {
        RendererTargetApp app;
        app.Begin({ 192, 96 });
        Renderer::FillGradient({ 0, 0, 32, 96 }, { Color(0x000000), Color(0xffffff), 0.0f }, 0, 0, 0, 0);
        Renderer::DrawBackdropShader(GlassLens(1), { 0, 0, 192, 96 }, { .CornerRadii = { 36, 36, 36, 36 } });
        Renderer::EndFrame();

        // Both normals point left. The corner should sample less deeply than the straight edge.
        const auto column = app.Read({ 6, 36, 7, 49 });
        if (!column.Data) return;
        const auto value = [&](u32 y) { return column.Data[y * column.Stride]; };
        CHECK(value(12) > value(0) + 6);
        for (u32 y = 1; y < column.Height; ++y)
            CHECK(value(y) >= value(y - 1) && value(y) <= value(y - 1) + 2);
    }

    void Renderer_Glass_RimFocusIsIndependentOfStrength()
    {
        RendererTargetApp app;
        const auto render = [&](f32 strength, f32 sigma)
        {
            app.Begin({ 128, 224 });
            Renderer::FillRect({ 0, 63, 128, 65 }, Color(0xffffff));
            Renderer::FillRect({ 22, 112, 26, 224 }, Color(0xffffff));
            Renderer::FillRect({ 62, 112, 66, 224 }, Color(0xffffff));
            Renderer::DrawBackdropShader(GlassLens(strength, sigma), { 0, 0, 128, 224 });
            Renderer::EndFrame();
            return app.ReadRow(64, 128);
        };
        for (const f32 sigma : { 4.0f, 8.8f })
        {
            const auto flat = render(0, sigma);
            const auto full = render(1, sigma);
            const auto normal = render(UI::GlassStyle{}.Refraction, sigma);
            const auto stripes = app.ReadRow(160, 128);
            if (!flat.Data || !full.Data || !normal.Data || !stripes.Data) return;
            CHECK(abs(flat.Data[8 * 4] - flat.Data[64 * 4]) <= 1);
            CHECK(normal.Data[8 * 4] > normal.Data[64 * 4] + 90);
            for (u32 x = 0; x < 24; ++x)
                CHECK(abs(normal.Data[x * 4] - full.Data[x * 4]) <= 1);
            const auto value = [&](u32 x) { return stripes.Data[x * 4]; };
            CHECK(value(8) > 150 && value(8) > value(1) + 90);
            CHECK(value(64) > 0 && value(64) < 128 && value(60) > 0);
        }
    }

    void Renderer_Glass_GrazingRefractionSoftensThinStrokesOnly()
    {
        RendererTargetApp app;
        app.Begin({ 256, 256 });
        for (i32 y : { 0, 128 })
        {
            Renderer::FillRect({ 48, y + 7, 112, y + 8 }, Color(0xffffff));
            Renderer::FillRect({ 144, y + 5, 208, y + 10 }, Color(0xffffff));
        }
        constexpr UI::GlassStyle defaults;
        Renderer::DrawBackdropShader(GlassLens(defaults.Refraction, defaults.BlurSigma), { 0, 0, 256, 128 });
        Renderer::DrawBackdropShader(GlassLens(defaults.Refraction), { 0, 128, 256, 256 });
        Renderer::EndFrame();

        const auto filtered = app.ReadRow(0, 256);
        const auto clear = app.ReadRow(128, 256);
        if (!filtered.Data || !clear.Data) return;
        CHECK(clear.Data[80 * 4] > 220);
        CHECK(filtered.Data[80 * 4] > 80 && filtered.Data[80 * 4] < clear.Data[80 * 4] - 40);
        CHECK(filtered.Data[176 * 4] > 245 && clear.Data[176 * 4] > 245);
    }

    void Renderer_Glass_DispersionStaysSubtleAndFollowsTheBend()
    {
        RendererTargetApp app;
        constexpr UI::GlassStyle defaults;
        for (const f32 sigma : { 0.0f, defaults.BlurSigma })
        {
            app.Begin({ 256, 128 });
            Renderer::FillRect({ 0, 7, 128, 128 }, Color(0xffffff));
            Renderer::FillRect({ 128, 0, 256, 7 }, Color(0xffffff));
            Renderer::DrawBackdropShader(GlassLens(defaults.Refraction, sigma), { 0, 0, 256, 128 });
            Renderer::EndFrame();

            const auto edge = app.ReadRow(0, 256);
            const auto center = app.ReadRow(64, 256);
            if (!edge.Data || !center.Data) return;
            const auto split = [&](u32 x) { return edge.Data[x * 4] - edge.Data[x * 4 + 2]; };
            CHECK(split(64) > 2 && split(64) < 26);
            CHECK(abs(split(64) + split(192)) <= 1);
            const auto pixel = MatchRow(center);
            CHECK(pixel(64, 255, 255, 255) && pixel(192, 0, 0, 0));
        }
    }

    void Renderer_Glass_UntintedLensScalesBlurButKeepsRimSharp()
    {
        RendererTargetApp app;
        constexpr Rect32 panels[] = { { 0, 0, 384, 64 }, { 0, 64, 384, 224 }, { 0, 224, 384, 480 }, { 0, 480, 384, 800 } };
        for (const f32 scale : { 1.0f, 1.25f, 2.0f })
        {
            app.Begin({ (u32)(384 * scale), (u32)(800 * scale) }, scale);
            Renderer::FillRect({ 190, 0, 194, 800 }, Color(0xffffff));
            const auto glass = UI::Materials::Glass({ .TintOpacity = 0, .Highlight = 0 });
            for (const auto panel : panels) Renderer::DrawBackdropShader(glass, panel);
            Renderer::EndFrame();

            const i32 x = (i32)(192 * scale);
            const auto frame = app.Read({ x, 0, x + 1, (i32)(800 * scale) });
            if (!frame.Data) return;
            const auto stripe = [&](i32 y) { return frame.Data[(u32)(y * scale) * frame.Stride]; };
            const auto center = [&](Rect32 panel) { return stripe((panel.Top + panel.Bottom) / 2); };
            CHECK(center(panels[0]) > center(panels[1]));
            CHECK(center(panels[1]) > center(panels[2]));
            CHECK(abs(center(panels[2]) - center(panels[3])) <= 2);
            for (const auto panel : panels) CHECK(stripe(panel.Top) > 245);
        }
    }

    void Renderer_Glass_ClearPreservesMoreDetailOnLargePanes()
    {
        RendererTargetApp app;
        CHECK(UI::Settings::SetTheme(UI::Theme::Light));
        app.Begin({ 256, 256 }, 1, Color(0x202020));
        Renderer::FillRect({ 126, 0, 130, 256 }, Color(0xffffff));
        const auto glass = UI::Materials::Glass(UI::GlassStyle::Light());
        Renderer::DrawBackdropShader(glass, { 0, 0, 256, 64 });
        Renderer::DrawBackdropShader(glass, { 0, 64, 256, 256 });
        Renderer::EndFrame();

        const auto control = app.ReadRow(32, 256);
        const auto pane = app.ReadRow(160, 256);
        if (!control.Data || !pane.Data) return;
        CHECK(pane.Data[64 * 4] > 32 && pane.Data[64 * 4] + 30 < control.Data[64 * 4]);
        CHECK(pane.Data[128 * 4] > control.Data[128 * 4] + 30);
        CHECK(pane.Data[125 * 4] > pane.Data[64 * 4] + 10);
    }

    void Renderer_LightGlass_TracksCustomSurfaceUnlessTintIsFixed()
    {
        RendererTargetApp app;
        auto theme = UI::Theme::GetBuiltInDark();
        const Color surface(0x193a65);
        theme.Colors[(u8)UI::Theme::ColorToken::SurfaceRaised] = surface;
        CHECK(UI::Theme::Set(UI::Theme::Dark, theme, false));
        const auto preset = UI::Materials::GetGlassPreset(UI::MaterialVariant::Light);
        auto fixed = preset;
        fixed.TintColor = Color(0xffffff);
        const auto render = [&](UI::Theme::Id id, i32 height) {
            CHECK(UI::Settings::SetTheme(id));
            app.Begin({ 384, (u32)height }, 1, surface);
            Renderer::DrawBackdropShader(UI::Materials::Glass(preset), { 0, 0, 192, height });
            Renderer::DrawBackdropShader(UI::Materials::Glass(fixed), { 192, 0, 384, height });
            Renderer::EndFrame();
            return app.ReadRow(height / 2, 384);
        };
        for (const i32 height : { 48, 192 })
        {
            const auto light = render(UI::Theme::Light, height);
            const auto dark = render(UI::Theme::Dark, height);
            if (!light.Data || !dark.Data) return;
            // A matching backdrop and tint should stay unchanged without a brightness boost.
            const auto* tinted = dark.Data + 96 * 4;
            const auto* white = light.Data + 96 * 4;
            CHECK(abs(tinted[2] - surface.R) <= 2 && abs(tinted[1] - surface.G) <= 2 && abs(tinted[0] - surface.B) <= 2);
            CHECK(MatchRow(dark)(288, white[2], white[1], white[0]));
        }
    }

    void Renderer_Glass_ClearCapturesAtBlurResolutionUnlessUnblurred()
    {
        RendererTargetApp app;
        auto style = UI::GlassStyle::Light();
        for (const bool blurred : { true, false })
        {
            if (!blurred) style.BlurSigma = 0;
            app.Begin({ 768, 400 }, 2);
            const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
            const u32 start = commands.Count;
            Renderer::DrawBackdropShader(UI::Materials::Glass(style), { 0, 0, 384, 200 });
            CHECK(commands.Count == start + (blurred ? 4 : 2));
            if (commands.Count > start)
            {
                const auto* capture = commands.Data[start].Pass;
                if (CHECK(capture && capture->Backdrop && capture->Output))
                {
                    const auto size = capture->Output->Size;
                    if (blurred) CHECK(size.Width <= 384 && size.Height <= 200);
                    else CHECK(size.Width == 768 && size.Height == 400);
                }
            }
            Renderer::EndFrame();
        }
    }

    void Renderer_Glass_ClearBendTurnsSmoothlyAndLeavesTheCenterFlat()
    {
        RendererTargetApp app;
        const auto render = [&](f32 strength) {
            auto style = UI::GlassStyle::Light();
            style.Refraction = strength;
            style.TintOpacity = style.BlurSigma = style.Highlight = 0;
            app.Begin({ 200, 120 });
            Renderer::FillGradient({ 0, 0, 200, 120 }, { Color(0), Color(0xffffff), 0.0f }, 0, 0, 0, 0);
            Renderer::DrawBackdropShader(UI::Materials::Glass(style), { 0, 0, 200, 120 }, { .CornerRadii = Corners(20) });
            Renderer::EndFrame();
            return app.Read({ 0, 0, 200, 61 });
        };
        const auto flat = render(0);
        const auto half = render(0.5f);
        const auto full = render(1);
        if (!flat.Data || !half.Data || !full.Data) return;
        const auto shift = [&](const Image::Pixels& frame, u32 x, u32 y) {
            return frame.Data[y * frame.Stride + x * 4] - flat.Data[y * flat.Stride + x * 4];
        };
        CHECK(shift(full, 0, 60) > 60 && shift(full, 0, 60) > shift(full, 4, 60));
        CHECK(abs(shift(full, 4, 60) - 2 * shift(half, 4, 60)) <= 2);
        CHECK(shift(full, 19, 60) <= 1 && shift(full, 20, 60) == 0 && shift(full, 100, 60) == 0);
        CHECK(shift(full, 20, 0) > 12 && shift(full, 32, 0) == 0);
        for (u32 x = 21; x <= 32; ++x)
        {
            const auto step = shift(full, x - 1, 0) - shift(full, x, 0);
            CHECK(step >= -1 && step <= 4);
        }
    }

    struct RendererClearGlassPillsApp
    {
        static void Build()
        {
            const auto pill = [](const SChar* id, Color background, UI::Theme::Elevation elevation) {
                UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(64))
                    .Padding(UI::Padding(12)).BackgroundColor(background));
                UI::BeginContainer(S("pill"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill())
                    .BorderRadius(UI::BorderRadius(20)).Material(UI::GlassStyle::Light()).BoxShadow(UI::Theme::Shadow(elevation))
                    .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center));
                UI::Text(S("label"), SString_Literal(UI::GetArena(), S("H")), UI::TextOptions{}.FontSize(21));
                UI::EndContainer();
                UI::EndContainer();
            };
            UI::BeginContainer(S("row"), UI::ElementOptions{}.Row());
            pill(S("white"), Color(0xffffff), UI::Theme::Elevation::Raised);
            pill(S("black"), Color(0x000000), UI::Theme::Elevation::Raised);
            pill(S("gray"), Color(0x808080), UI::Theme::Elevation::Floating);
            pill(S("yellow"), Color(0xffee99), UI::Theme::Elevation::Floating);
            UI::EndContainer();
        }
    };

    void Renderer_ClearGlassPills_KeepEdgesAndLabelsDistinctAcrossBackdrops()
    {
        Session* app = OpenFor<RendererClearGlassPillsApp>({ 480, 64 });
        for (const auto* theme : { S("prefer theme light --wait"), S("prefer theme dark --wait") })
        {
            Do(app->Engine, theme, __LINE__);
            const auto scratch = SArena_BeginScratch();
            const auto frame = Host::ReadFrame(app->Host, { 0, 0, 480, 64 }, scratch.Arena);
            if (CHECK(frame.Data && frame.Width == 480 && frame.Height == 64))
            {
                constexpr u32 white = 60, black = 180, gray = 300, yellow = 420;
                const auto red = [&](u32 x, u32 y) -> int { return frame.Data[y * frame.Stride + x * 4 + 2]; };
                const auto rimContrast = [&](u32 x) { return red(x, 12) - red(x, 14); };
                CHECK(rimContrast(white) < -20 && rimContrast(yellow) < -15);
                CHECK(rimContrast(black) > 15 && rimContrast(gray) > 15);
                const bool dark = UI::Settings::IsEffectiveThemeDark();
                if (dark)
                {
                    CHECK(red(black, 14) < 15 && red(gray, 14) < 110);
                    CHECK(red(white, 14) > 180 && red(white, 14) < 200);
                }
                else CHECK(red(white, 14) == 255 && red(black, 14) < 90);
                CHECK(red(white, 53) < 253 && red(yellow, 53) < 253);

                const auto hasLabel = [&](u32 center, bool lightInk) {
                    for (u32 y = 22; y < 42; ++y)
                        for (u32 x = center - 10; x < center + 10; ++x)
                            if (lightInk ? red(x, y) > 200 : red(x, y) < 60) return true;
                    return false;
                };
                CHECK(hasLabel(white, false) && hasLabel(black, true));
                CHECK(hasLabel(gray, dark));
            }
            SArena_EndScratch(scratch);
        }
        Close(app);
    }

    void Renderer_Glass_ClearHighlightRetainsRefractedColor()
    {
        RendererTargetApp app;
        CHECK(UI::Settings::SetTheme(UI::Theme::Dark));
        app.Begin({ 384, 384 }, 2, Color(0x404040));
        Renderer::FillRect({ 0, 36, 192, 56 }, Color(0x285878));
        Renderer::DrawBackdropShader(UI::Materials::Glass(UI::GlassStyle::Light()), { 0, 0, 192, 192 });
        Renderer::EndFrame();
        const auto column = app.Read({ 192, 0, 193, 4 });
        if (!column.Data) return;
        const auto blue = [&](u32 y) { return column.Data[y * column.Stride]; };
        const auto red = [&](u32 y) { return column.Data[y * column.Stride + 2]; };
        CHECK(blue(0) > blue(1) + 12 && blue(1) > blue(2) + 12);
        CHECK(blue(0) - red(0) > blue(2) - red(2) + 40);
    }

    void Renderer_Glass_ScatteredHighlightStaysWithinOnePoint()
    {
        RendererTargetApp app;
        CHECK(UI::Settings::SetTheme(UI::Theme::Dark));
        for (const auto style : { UI::GlassStyle{}, UI::GlassStyle::Light() })
        {
            app.Begin({ 384, 384 }, 2, Color(0x404040));
            Renderer::DrawBackdropShader(UI::Materials::Glass(style), { 0, 0, 192, 192 });
            Renderer::EndFrame();
            const auto column = app.Read({ 192, 0, 193, 384 });
            if (!column.Data) return;
            const auto blue = [&](u32 y) { return column.Data[y * column.Stride]; };
            CHECK(blue(0) > blue(1) && blue(1) > blue(192) + 10);
            CHECK(abs(blue(2) - blue(192)) <= 2);
            CHECK(abs(blue(383) - blue(0)) <= 2);
        }
    }

    void Renderer_Glass_ThickerPanelsRefractMoreAtTheSameRimWidth()
    {
        RendererTargetApp app;
        app.Begin({ 256, 576 });
        Renderer::FillGradient({ 0, 0, 32, 576 }, { Color(0x000000), Color(0xff0000), 0.0f }, 0, 0, 0, 0);
        const auto glass = UI::Materials::Glass({ .BlurSigma = 0, .Highlight = 0 });
        Renderer::DrawBackdropShader(glass, { 0, 0, 256, 128 });
        Renderer::DrawBackdropShader(glass, { 0, 128, 256, 320 });
        Renderer::DrawBackdropShader(glass, { 0, 320, 256, 576 });
        Renderer::EndFrame();

        const auto column = app.Read({ 2, 0, 3, 576 });
        if (!column.Data) return;
        const auto redMinusGreen = [&](u32 y) {
            const auto* pixel = column.Data + y * column.Stride;
            return pixel[2] - pixel[1];
        };
        CHECK(redMinusGreen(224) > redMinusGreen(64) + 5);
        CHECK(abs(redMinusGreen(448) - redMinusGreen(224)) <= 1);
    }

    void Renderer_Glass_BlurScalesSmoothlyAcrossDownsampleBoundaries()
    {
        RendererTargetApp app;
        for (const f32 sigma : { 0.666f, 0.667f, 1.0f, 1.333f, 1.334f })
        {
            app.Begin({ 512, 512 }, 2);
            Renderer::FillRect({ 127, 0, 129, 256 }, Color(0xffffff));
            const auto& list = Renderer::Internal::CurrentDrawList();
            const u32 start = list.Commands.Count;
            Renderer::DrawBackdropShader(GlassLens(0.6f, sigma), { 0, 0, 256, 256 });
            // Exclude the sharp capture and final draw from the blur budget.
            const u32 maxPasses = sigma <= 1 ? 3u : 4u;
            const u32 maxSide = sigma < 1 ? 161u : 128u;
            CHECK(list.Commands.Count > start + 2 && list.Commands.Count <= start + 2 + maxPasses);
            for (u32 i = start + 1; i + 1 < list.Commands.Count; ++i)
            {
                const auto* pass = list.Commands.Data[i].Pass;
                if (!CHECK(pass && pass->Output)) break;
                CHECK(pass->Output->Size.Width <= maxSide && pass->Output->Size.Height <= maxSide);
            }
            Renderer::EndFrame();

            const auto row = app.ReadRow(256, 64, 224);
            if (!row.Data) return;
            for (u32 i = row.Width / 2 + 1; i < row.Width; ++i)
                CHECK(row.Data[i * 4] <= row.Data[(i - 1) * 4] + 1);
            const auto profile = MeasureBlur(row);
            if (!CHECK(fabsf(profile.Energy - 4 * 255) < 100)) return;
            // The 256-DIP panel triples the base sigma, then renders at 2x.
            CHECK(fabsf(profile.Sigma() - 6 * sigma) < 0.6f);
        }
    }

    void Renderer_Glass_WideBlurPreservesThinLinesAcrossTexelBoundaries()
    {
        RendererTargetApp app;
        CHECK(UI::Settings::SetTheme(UI::Theme::Dark));
        for (i32 offset = 0; offset < 8; ++offset)
        {
            app.Begin({ 768, 400 }, 2, Color(0x101010));
            Renderer::FillRect({ 192 + offset, 0, 193 + offset, 200 }, Color(0xffffff));
            const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
            const u32 start = commands.Count;
            Renderer::DrawBackdropShader(UI::Materials::Glass(), { 0, 0, 384, 200 });
            CHECK(commands.Count <= start + 5);
            Renderer::EndFrame();
            const i32 center = 2 * (192 + offset) + 1;
            const auto row = app.ReadRow(200, 256, center - 128);
            if (!row.Data) return;
            const auto profile = MeasureBlur(row, row.Data[0]);
            if (!CHECK(profile.Energy > 80)) return;
            CHECK(fabsf(profile.Sigma() - 24) < 4);
        }
    }

    void Renderer_PackedBlur_PreservesFrostAndGlassDetailAgainstFloatFallback()
    {
        RendererTargetApp app;
        const bool supported = Renderer::g_frameState->SupportsRGB10A2;
        const auto render = [&](UI::SurfaceMaterial material, bool packed, Size32& blurSize)
        {
            app.Begin({ 576, 320 }, 2);
            Renderer::FillGradient({ 0, 0, 144, 160 }, { Color(0x010101), Color(0x282832), 0.f }, 0, 0, 0, 0);
            for (i32 x = 144; x < 288; x += 7)
                Renderer::FillRect({ x, 0, x + 2, 160 }, Color(0xffac56));

            const bool frost = material == UI::SurfaceMaterial::Frost;
            const auto shader = frost ? UntintedFrost() : UI::Materials::Glass();
            const auto& list = Renderer::Internal::CurrentDrawList();
            const auto start = list.Commands.Count;
            Renderer::g_frameState->SupportsRGB10A2 = packed;
            Renderer::DrawBackdropShader(shader, { 0, 0, 288, 160 });
            Renderer::g_frameState->SupportsRGB10A2 = supported;
            CHECK(list.Commands.Count > start + 2);
            const auto format = packed ? Renderer::ShaderFormat::RGB10A2 : Renderer::ShaderFormat::RGBA16Float;
            for (u32 i = start; i + 1 < list.Commands.Count; ++i)
            {
                const auto* pass = list.Commands.Data[i].Pass;
                if (!CHECK(pass && pass->Output)) break;
                CHECK(pass->Output->Format == (pass->Backdrop && !frost ? Renderer::ShaderFormat::BGRA8 : format));
                const auto size = pass->Output->Size;
                if (pass->Backdrop && !frost) CHECK(size.Width == 288 && size.Height == 160);
                else if (pass->Backdrop) CHECK(size.Width == 144 && size.Height == 80);
                else if (frost && i == start + 1) CHECK(size.Width == 36 && size.Height == 20);
                else
                {
                    if (!blurSize.Width) blurSize = size;
                    CHECK(size.Width == blurSize.Width && size.Height == blurSize.Height);
                }
            }
            Renderer::EndFrame();
            return app.ReadRow(160, 576);
        };

        for (auto material : { UI::SurfaceMaterial::Frost, UI::SurfaceMaterial::Glass })
        {
            Size32 blurSize = {};
            const auto reference = render(material, false, blurSize);
            if (material == UI::SurfaceMaterial::Frost) CHECK(blurSize.Width == 15 && blurSize.Height == 8);
            if (!supported || !reference.Data) continue;
            const auto packed = render(material, true, blurSize);
            if (!packed.Data) continue;
            for (u32 i = 0; i < packed.Width * 4; ++i)
                if (!CHECK(abs(packed.Data[i] - reference.Data[i]) <= 1)) break;
        }
    }

    void Renderer_Glass_HighlightsAndReflectionsFollowTheRim()
    {
        RendererTargetApp app;
        const UI::GlassStyle style = { .TintOpacity = 0, .BlurSigma = 0, .Highlight = 0.5f };
        app.Begin({ 192, 128 }, 1, Color(0x333333));
        const auto glass = UI::Materials::Glass(style);
        Renderer::FillRect({ 24, 40, 29, 56 }, Color(0xff0000));
        Renderer::DrawBackdropShader(glass, { 0, 0, 192, 96 }, { .CornerRadii = { 32, 32, 32, 32 } });
        Renderer::DrawBackdropShader(glass, { 0, 96, 192, 128 });
        Renderer::EndFrame();

        const auto frame = app.Read({ 0, 0, 192, 128 });
        if (!frame.Data) return;
        const auto blue = [&](u32 x, u32 y) { return frame.Data[y * frame.Stride + x * 4]; };
        const auto redness = [&](u32 x) { return frame.Data[48 * frame.Stride + x * 4 + 2] - blue(x, 48); };
        CHECK(redness(0) == 0 && redness(3) > 24 && redness(9) == 0 && redness(96) == 0);
        CHECK(blue(48, 1) > blue(143, 1) + 8);
        CHECK(blue(143, 94) > blue(48, 94) + 8);
        CHECK(blue(96, 1) > blue(96, 94) + 24 && blue(96, 94) > blue(96, 89));
        CHECK(blue(96, 89) > blue(96, 76) && blue(96, 76) > blue(96, 48));
        CHECK(blue(96, 1) > blue(10, 10) && blue(10, 10) > blue(181, 10) + 40);
        CHECK(blue(96, 5) > blue(96, 6) && blue(96, 6) > blue(96, 8));
        CHECK(blue(96, 96) > blue(96, 97) && blue(96, 97) < blue(96, 1));

        app.Begin({ 576, 288 }, 3, Color(0x333333));
        Renderer::DrawBackdropShader(UI::Materials::Glass(style), { 0, 0, 192, 96 });
        Renderer::EndFrame();
        const auto scaled = app.Read({ 288, 0, 289, 6 });
        if (!scaled.Data) return;
        const auto top = [&](u32 y) { return scaled.Data[y * scaled.Stride]; };
        CHECK(abs(blue(96, 0) - top(1)) <= 1);
        CHECK(top(2) > top(0) + 16 && top(2) > top(5) + 16);
    }

    void Renderer_Glass_HighlightsPickUpColorDirectlyUnderTheLip()
    {
        RendererTargetApp app;
        app.Begin({ 192, 64 }, 1, Color(0x808080));
        // The refracted view misses the strips; only the lip sits over them.
        Renderer::FillRect({ 32, 0, 64, 2 }, Color(0xff0000));
        Renderer::FillRect({ 68, 0, 76, 2 }, Color(0x000000));
        Renderer::FillRect({ 80, 0, 112, 3 }, Color(0xffffff));
        Renderer::FillRect({ 128, 62, 160, 64 }, Color(0x0000ff));
        Renderer::DrawBackdropShader(UI::Materials::Glass({ .TintColor = Color(0x333333) }),
            { 0, 0, 192, 64 }, { .CornerRadii = { 32, 32, 32, 32 } });
        Renderer::EndFrame();

        const auto frame = app.Read({ 0, 0, 192, 64 });
        if (!frame.Data) return;
        const auto redness = [&](u32 x, u32 y) {
            const auto* pixel = frame.Data + y * frame.Stride + x * 4;
            return pixel[2] - pixel[0];
        };
        CHECK(redness(48, 0) > 64 && redness(144, 63) < -40);
        CHECK(redness(144, 0) == 0 && redness(48, 63) == 0);
        CHECK(redness(48, 4) == 0 && redness(144, 59) == 0);
        CHECK(frame.Data[96 * 4] > frame.Data[144 * 4] + 8);
        CHECK(frame.Data[144 * 4] > frame.Data[72 * 4] + 48);
        const auto* shoulder = frame.Data + 2 * frame.Stride;
        CHECK(shoulder[96 * 4] > shoulder[144 * 4] + 32);
    }

    void Renderer_Glass_RimConcentratesReflectedLightInsideTheCrest()
    {
        RendererTargetApp app;
        app.Begin({ 256, 256 }, 1, Color(0x333333));
        // The wide reflection reaches the stripe first, then the focused reflection.
        Renderer::FillRect({ 48, 36, 112, 48 }, Color(0xffffff));
        const auto glass = UI::Materials::Glass({ .TintOpacity = 0, .BlurSigma = 1.2f });
        Renderer::DrawBackdropShader(glass, { 0, 0, 256, 128 });
        Renderer::DrawBackdropShader(glass, { 0, 128, 256, 256 });
        Renderer::EndFrame();

        const auto frame = app.Read({ 80, 0, 81, 144 });
        if (!frame.Data) return;
        const auto lift = [&](u32 y) {
            return frame.Data[y * frame.Stride] - frame.Data[(128 + y) * frame.Stride];
        };
        CHECK(lift(9) > 24 && lift(9) > lift(6) && lift(9) > lift(13));
        CHECK(lift(3) > 4 && lift(3) < lift(9));
        CHECK(lift(1) == 0);
    }

    void Renderer_Glass_ThemeTintProtectsTextContrastWithoutOverridingCustomTint()
    {
        RendererTargetApp app;
        for (const auto theme : { UI::Theme::Dark, UI::Theme::Light })
        {
            CHECK(UI::Settings::SetTheme(theme));
            const Color text = UI::Theme::GetColor(UI::Theme::ColorToken::Text);
            const Color surface = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised);
            app.Begin({ 480, 96 }, 1, text);
            Renderer::FillRect({ 96, 0, 288, 96 }, surface);
            Renderer::FillRect({ 384, 0, 480, 96 }, Color(0x1a72ee));
            Renderer::DrawBackdropShader(UI::Materials::Glass({ .Highlight = 0 }), { 0, 0, 192, 96 });
            Renderer::DrawBackdropShader(UI::Materials::Glass({ .TintColor = surface, .Highlight = 0 }), { 192, 0, 384, 96 });
            Renderer::DrawBackdropShader(UI::Materials::Glass(), { 384, 0, 480, 96 });
            Renderer::EndFrame();

            const auto row = app.ReadRow(48, 480);
            if (!row.Data) return;
            const auto contrast = [&](u32 x) { return abs(row.Data[x * 4] - text.B); };
            CHECK(contrast(48) > contrast(336) + 25);
            CHECK(contrast(144) > contrast(48) + 40);
            CHECK(abs(row.Data[240 * 4] - surface.B) <= 2);
            CHECK(abs(contrast(0) - contrast(48)) <= 2);
            const auto* blue = row.Data + 432 * 4;
            CHECK(blue[0] > blue[2] + 90 && blue[0] > blue[1] && blue[1] > blue[2]);
        }
    }

    void Renderer_GlassVariants_HeavierPresetsReduceBackdropContrast()
    {
        RendererTargetApp app;
        for (const auto theme : { UI::Theme::Dark, UI::Theme::Light })
        {
            CHECK(UI::Settings::SetTheme(theme));
            const auto contrast = [&](UI::MaterialVariant variant) {
                app.Begin({ 256, 192 }, 1, Color(0x000000));
                Renderer::FillRect({ 128, 0, 256, 192 }, Color(0xffffff));
                Renderer::DrawBackdropShader(UI::Materials::Glass(UI::Materials::GetGlassPreset(variant)), { 0, 0, 256, 192 });
                Renderer::EndFrame();
                const auto row = app.ReadRow(96, 256);
                if (!CHECK(row.Data)) return 0;
                return row.Data[192 * 4] - row.Data[64 * 4];
            };
            const int light = contrast(UI::MaterialVariant::Light);
            const int regular = contrast(UI::MaterialVariant::Regular);
            const int heavy = contrast(UI::MaterialVariant::Heavy);
            CHECK(light > regular && regular > heavy && heavy > 0);
        }
    }

    void Renderer_Glass_BlurredTintSoftensBrightDarkAndSaturatedBackdrops()
    {
        RendererTargetApp app;
        app.Begin({ 288, 96 });
        Renderer::FillRect({ 0, 0, 96, 96 }, Color(0xffffff));
        Renderer::FillRect({ 192, 0, 288, 96 }, Color(0xff0000));
        const auto glass = [](Color tint) {
            return UI::Materials::Glass({ .TintColor = tint, .TintOpacity = 0.5f, .BlurSigma = 4, .Highlight = 0 });
        };
        Renderer::DrawBackdropShader(glass(Color(0x000000)), { 0, 0, 96, 96 });
        Renderer::DrawBackdropShader(glass(Color(0xffffff)), { 96, 0, 192, 96 });
        Renderer::DrawBackdropShader(glass(Color(0x808080)), { 192, 0, 288, 96 });
        Renderer::EndFrame();

        const auto row = app.ReadRow(48, 288);
        if (!row.Data) return;
        const auto dark = row.Data[48 * 4];
        const auto light = row.Data[144 * 4];
        const auto* red = row.Data + 240 * 4;
        CHECK(dark > 0 && dark < 100);
        CHECK(light > 155 && light < 255);
        CHECK(red[2] > red[1] + 80 && red[2] < red[1] + 120);
        const auto* rim = row.Data + 193 * 4;
        CHECK(rim[2] - rim[1] > red[2] - red[1] + 40);
        CHECK(rim[0] == rim[1]);
    }

    void Renderer_Glass_HighlightsAdaptToBackdropAndRollOffAtPeaks()
    {
        RendererTargetApp app;
        app.Begin({ 192, 128 }, 1, Color(0x101010));
        Renderer::FillRect({ 96, 0, 192, 128 }, Color(0x666666));
        Renderer::DrawBackdropShader(UI::Materials::Glass({ .TintOpacity = 0 }), { 0, 0, 192, 64 });
        Renderer::DrawBackdropShader(UI::Materials::Glass({ .TintOpacity = 0, .Highlight = 2 }), { 0, 64, 192, 128 });
        Renderer::EndFrame();

        const auto normal = app.ReadRow(0, 192);
        const auto peak = app.ReadRow(64, 192);
        if (!normal.Data || !peak.Data) return;
        const i32 darkLift = normal.Data[48 * 4] - 0x10;
        const i32 brightLift = normal.Data[144 * 4] - 0x66;
        CHECK(darkLift > 0 && darkLift < brightLift);
        CHECK(normal.Data[144 * 4] < peak.Data[144 * 4] && peak.Data[144 * 4] < 255);
    }

    void Renderer_Glass_TintPreservesEdgeHighlights()
    {
        RendererTargetApp app;
        app.Begin({ 192, 64 }, 1, Color(0x666666));
        Renderer::FillRect({ 96, 0, 192, 64 }, Color(0xffffff));
        const auto clear = UI::Materials::Glass({ .TintOpacity = 0, .BlurSigma = 0, .Highlight = 1 });
        Renderer::DrawBackdropShader(clear, { 0, 0, 96, 64 });
        const auto tinted = UI::Materials::Glass({
            .TintColor = Color(0, 0, 0, 128), .TintOpacity = 0.6f, .BlurSigma = 0, .Highlight = 1,
        });
        Renderer::DrawBackdropShader(tinted, { 96, 0, 192, 64 });
        Renderer::EndFrame();

        const auto row = app.ReadRow(32, 192);
        if (!row.Data) return;
        const auto brightness = [&](u32 x) { return (i32)row.Data[x * 4]; };
        CHECK(brightness(1) > brightness(48) + 64);
        CHECK(abs(brightness(97) - brightness(1)) <= 1);
        CHECK(abs(brightness(144) - brightness(48)) <= 1);
    }

    struct RendererMaterialApp
    {
        static void Build()
        {
            const auto green = UI::Materials::Glass({ .TintColor = Color(0x00ff00), .TintOpacity = 1 });
            const auto surface = UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(40))
                .BackgroundColor(Color(0xff0000)).BackdropShader(green).Material();
            UI::BeginContainer(S("base"), UI::ElementOptions{}.Row().BackgroundColor(Color(0x000000)));
            UI::BeginContainer(S("panel"), surface);
            UI::MakeElement(S("child"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizeFill()).BackgroundColor(Color(0xffffff)));
            UI::EndContainer();
            UI::MakeElement(S("solid"), UI::ElementOptions{}.BackgroundColor(Color(0xff0000)).WithDefaults(surface));
            UI::MakeElement(S("clear"), UI::ElementOptions{}.BackgroundColor(Color{}).WithDefaults(surface));
            UI::MakeElement(S("shader"), UI::ElementOptions{}.BackdropShader(green).WithDefaults(surface));
            UI::MakeElement(S("combined"), UI::ElementOptions{}.BackdropShader(green).BackgroundColor(Color(0, 0, 255, 128)).WithDefaults(surface));
            UI::MakeElement(S("fixed"), UI::ElementOptions{}.Material(UI::SurfaceMaterial::Glass)
                .BackgroundColor(Color(0xff0000)).Material(UI::FrostStyle{ .TintColor = Color(0xffff00), .TintOpacity = 1 })
                .WithDefaults(surface));
            UI::EndContainer();
        }

        static Image::Pixels Render(Session* app, UI::SurfaceMaterial material, SArena* arena)
        {
            UI::Settings::SetSurfaceMaterial(material);
            DO(app->Engine, "perf --reset");
            DO(app->Engine, "wait --frames 1");
            return Host::ReadFrame(app->Host, { 0, 20, 240, 21 }, arena);
        }
    };

    void Renderer_Material_RespectsChildOpacityAndExplicitFills()
    {
        Session* app = OpenFor<RendererMaterialApp>();
        auto theme = UI::Theme::GetBuiltInDark();
        theme.Colors[(u8)UI::Theme::ColorToken::SurfaceRaised] = Color(0x0000ff);
        CHECK(UI::Theme::Set(UI::Theme::Dark, theme, false));
        CHECK(UI::Settings::SetTheme(UI::Theme::Dark));
        for (auto material : { UI::SurfaceMaterial::Frost, UI::SurfaceMaterial::Glass, UI::SurfaceMaterial::Solid })
        {
            const auto scratch = SArena_BeginScratch();
            const auto row = RendererMaterialApp::Render(app, material, scratch.Arena);
            const bool solid = material == UI::SurfaceMaterial::Solid;
            if (solid) DO(app->Engine, "perf shader.snapshots == 0");
            else DO(app->Engine, "perf shader.snapshots == 1");
            if (CHECK(row.Data && row.Width == 240))
            {
                const auto pixel = MatchRow(row);
                CHECK(pixel(10, 255, 255, 255));
                const auto* tint = row.Data + 30 * 4;
                CHECK(solid ? pixel(30, 0, 0, 255) : tint[0] > tint[2] + 32);
                if (material == UI::SurfaceMaterial::Glass)
                {
                    CHECK(fabsf(tint[0] - 255 * UI::GlassStyle{}.TintOpacity) <= 3);
                    const u8 rimRed = row.Data[38 * 4 + 2];
                    CHECK(rimRed > tint[2] && rimRed < tint[2] + 16);
                }
                CHECK(pixel(60, 255, 0, 0));
                CHECK(pixel(100, 0, 0, 0));
                CHECK(pixel(140, 0, 255, 0));
                CHECK(pixel(180, 0, 127, 128));
                CHECK(pixel(220, 255, 255, 0));
            }
            SArena_EndScratch(scratch);
        }
        DO(app->Engine, "assert panel.style.backdropShader == false");
        Close(app);
    }

    void Renderer_SurfacePresets_ApplyOnlyToOptedInSurfaces()
    {
        Session* app = OpenFor<RendererMaterialApp>();
        constexpr auto variant = UI::MaterialVariant::Default;
        CHECK(UI::Materials::SetFrostPreset(variant, { .TintColor = Color(0xff0000), .TintOpacity = 1 }));
        CHECK(UI::Materials::SetGlassPreset(variant, { .TintColor = Color(0x0000ff), .TintOpacity = 1 }));
        CHECK(!UI::Materials::SetFrostPreset(variant, { .LuminosityOpacity = 1.1f }));
        CHECK(!UI::Materials::SetGlassPreset(variant, { .BlurSigma = -1 }));
        CHECK(!UI::Materials::SetGlassPreset(variant, { .Refraction = 1.01f }));
        CHECK(!UI::Materials::SetGlassPreset(variant, { .Highlight = 2.01f }));
        CHECK(!UI::Materials::SetGlassPreset(variant, { .Optics = (UI::GlassOptics)255 }));
        CHECK(!UI::Materials::SetGlassPreset(UI::MaterialVariant::Count, {}));

        for (auto material : { UI::SurfaceMaterial::Frost, UI::SurfaceMaterial::Glass })
        {
            const auto scratch = SArena_BeginScratch();
            const auto pixel = MatchRow(RendererMaterialApp::Render(app, material, scratch.Arena));
            DO(app->Engine, "perf shader.snapshots == 0");
            CHECK(material == UI::SurfaceMaterial::Frost ? pixel(30, 255, 0, 0) : pixel(30, 0, 0, 255));
            CHECK(pixel(140, 0, 255, 0));
            CHECK(pixel(220, 255, 255, 0));
            CHECK(UI::Settings::GetSurfaceMaterial() == material);
            CHECK(UI::Materials::GetFrostPreset().TintColor == Color(0xff0000));
            SArena_EndScratch(scratch);
        }
        Close(app);
    }

    struct MaterialVariantSwitchApp
    {
        static void Build()
        {
            using UI::MaterialVariant;
            using UI::SurfaceMaterial;
            const auto cell = [] { return UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(40)); };
            UI::BeginContainer(S("row"), UI::ElementOptions{}.Row());
            UI::MakeElement(S("light"), cell().Material(MaterialVariant::Light));
            UI::MakeElement(S("heavy"), cell().Material(MaterialVariant::Heavy));
            UI::MakeElement(S("fixed"), cell().Material(SurfaceMaterial::Glass, MaterialVariant::Light));
            UI::MakeElement(S("default"), cell().Material(SurfaceMaterial::Frost));
            UI::MakeElement(S("regular"), cell().Material(SurfaceMaterial::Frost, MaterialVariant::Regular));
            UI::EndContainer();
        }
    };

    void Material_VariantFollowsPreference_ExplicitMaterialsStayFixed()
    {
        using UI::MaterialVariant;
        using UI::SurfaceMaterial;
        Session* app = OpenFor<MaterialVariantSwitchApp>();
        CHECK(UI::Materials::SetFrostPreset(MaterialVariant::Light, { .TintColor = Color(0xff0000), .TintOpacity = 1 }));
        CHECK(UI::Materials::SetFrostPreset(MaterialVariant::Heavy, { .TintColor = Color(0x00ff00), .TintOpacity = 1 }));
        CHECK(UI::Materials::SetGlassPreset(MaterialVariant::Light, { .TintColor = Color(0x0000ff), .TintOpacity = 1 }));
        CHECK(UI::Materials::SetGlassPreset(MaterialVariant::Heavy, { .TintColor = Color(0xffff00), .TintOpacity = 1 }));
        CHECK(UI::Materials::SetFrostPreset(MaterialVariant::Default, { .TintColor = Color(0x123456), .TintOpacity = 1 }));
        CHECK(UI::Materials::SetFrostPreset(MaterialVariant::Regular, { .TintColor = Color(0x654321), .TintOpacity = 1 }));
        const auto check = [&](SurfaceMaterial material, Color light, Color heavy) {
            UI::Settings::SetSurfaceMaterial(material);
            DO(app->Engine, "wait --frames 1");
            CHECK(InkAt(app->Engine, 20, 20) == light);
            CHECK(InkAt(app->Engine, 60, 20) == heavy);
            CHECK(InkAt(app->Engine, 100, 20) == Color(0x0000ff));
            CHECK(InkAt(app->Engine, 140, 20) == Color(0x123456));
            CHECK(InkAt(app->Engine, 180, 20) == Color(0x654321));
            CHECK(UI::Settings::GetSurfaceMaterial() == material);
        };
        check(SurfaceMaterial::Frost, Color(0xff0000), Color(0x00ff00));
        check(SurfaceMaterial::Glass, Color(0x0000ff), Color(0xffff00));
        const auto solid = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised);
        check(SurfaceMaterial::Solid, solid, solid);
        DO(app->Engine, "assert light.style.backdropShader == false");
        CHECK(UI::Materials::ResetSurfacePreset(SurfaceMaterial::Glass, MaterialVariant::Heavy));
        CHECK(UI::Materials::GetGlassPreset(MaterialVariant::Heavy) == UI::GlassStyle::Heavy());
        check(SurfaceMaterial::Frost, Color(0xff0000), Color(0x00ff00));
        Close(app);
    }

    struct MaterialPresetResetApp
    {
        static void Build() { UI::Materials::ResetPresets(); }
    };

    void Materials_RepeatedReset_RedrawsOnlyWhenPresetsChange()
    {
        Session* app = OpenFor<MaterialPresetResetApp>();
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Heavy, { .TintOpacity = 1 }));
        CHECK(UI::Materials::SetWindowPreset(UI::WindowMaterial::Frost, { .TintOpacity = 1 }));
        CHECK(Host::Step(app->Host, 1).Reasons & UI::FrameReason::Window);
        CHECK(UI::Materials::GetGlassPreset(UI::MaterialVariant::Heavy) == UI::GlassStyle::Heavy());
        CHECK(UI::Materials::GetWindowPreset(UI::WindowMaterial::Frost) == UI::WindowMaterialStyle{});
        CHECK(!(Host::Step(app->Host, 1).Reasons & UI::FrameReason::Window));
        Close(app);
    }

    void Renderer_StandaloneMaterials_ShareDefaultsButIgnorePresetChanges()
    {
        RendererTargetApp app;
        auto render = [&](bool usePresets)
        {
            app.Begin({ 128, 64 }, 1, Color(0x335577));
            const auto frost = usePresets ? UI::Materials::Frost(UI::Materials::GetFrostPreset()) : UI::Materials::Frost();
            const auto glass = usePresets ? UI::Materials::Glass(UI::Materials::GetGlassPreset()) : UI::Materials::Glass();
            Renderer::DrawBackdropShader(frost, { 0, 0, 64, 64 });
            Renderer::DrawBackdropShader(glass, { 64, 0, 128, 64 });
            Renderer::EndFrame();
            return app.ReadRow(32, 128);
        };

        const auto defaults = render(true);
        CHECK(UI::Materials::SetFrostPreset(UI::MaterialVariant::Default, { .TintOpacity = 1 }));
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Default, { .TintOpacity = 1 }));
        const auto standalone = render(false);
        const auto customized = render(true);
        if (!defaults.Data || !standalone.Data || !customized.Data) return;
        CHECK(memcmp(defaults.Data, standalone.Data, 128 * 4) == 0);
        for (u32 x : { 32u, 96u })
            CHECK(memcmp(defaults.Data + x * 4, customized.Data + x * 4, 4) != 0);
    }

    struct RendererGlassShadowApp
    {
        static void Build()
        {
            const auto panel = UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(64))
                .Material().BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating));
            UI::BeginContainer(S("base"), UI::ElementOptions{}.Row().Gap(40).Height(UI::SizeFill()).BackgroundColor(Color(0xffffff)));
            UI::MakeElement(S("small"), panel);
            UI::MakeElement(S("large"), UI::ElementOptions{}.Height(UI::SizePixels(200)).WithDefaults(panel));
            UI::MakeElement(S("custom"), UI::ElementOptions{}.BoxShadow(Renderer::ShadowStyle{ .BlurRadius = 10 }).WithDefaults(panel));
            UI::EndContainer();
        }
    };

    void Renderer_Glass_ScalesThemeShadowsWithoutChangingOverrides()
    {
        Session* app = OpenFor<RendererGlassShadowApp>({ 680, 240 });
        DO(app->Engine, "prefer theme dark --wait");
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Glass);
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "assert small.style.boxShadow.ambient.blurRadius < 20");
        DO(app->Engine, "assert large.style.boxShadow.ambient.blurRadius > 20");
        DO(app->Engine, "assert custom.style.boxShadow.blurRadius == 10");
        const auto sample = [&] {
            struct Shadows { int Small, Large, Custom; };
            const auto below = [&](i32 x, i32 bottom) { return 255 - InkAt(app->Engine, x, bottom + 8).R; };
            return Shadows{ below(100, 64), below(340, 200), below(580, 64) };
        };
        const auto regular = sample();
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Default, UI::GlassStyle::Light()));
        DO(app->Engine, "wait --frames 2");
        const auto clear = sample();
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Solid);
        DO(app->Engine, "wait --frames 2");
        const auto solid = sample();
        CHECK(regular.Large > regular.Small + 12);
        CHECK(regular.Large * 2 < solid.Large);
        CHECK(clear.Large * 2 < regular.Large);
        CHECK(regular.Custom == solid.Custom && clear.Custom == solid.Custom);
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Frost);
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "assert small.style.boxShadow.ambient.blurRadius > 20");
        Close(app);
    }

    struct RendererMaterialContrastApp
    {
        static inline Color Background;

        static void Initialize(SArena*, SArena*, const SChar*) { Background = Color(0x202020); }

        struct Range { u8 Low = 255, High = 0; };
        static Range CellRange(const Image::Pixels& frame, u32 cell, u32 channel = 0)
        {
            Range result;
            for (u32 y = 6; y < 34; ++y)
                for (u32 x = cell * 48 + 6; x < cell * 48 + 42; ++x)
                {
                    const auto value = frame.Data[y * frame.Stride + x * 4 + channel];
                    if (value < result.Low) result.Low = value;
                    if (value > result.High) result.High = value;
                }
            return result;
        }

        struct Ink { u8 Label, Icon; };
        static Ink ReadInk(Session* app)
        {
            const auto scratch = SArena_BeginScratch();
            const auto frame = Host::ReadFrame(app->Host, { 0, 0, 240, 40 }, scratch.Arena);
            Ink ink = {};
            if (CHECK(frame.Data && frame.Width == 240 && frame.Height == 40))
                ink = { CellRange(frame, 0).High, CellRange(frame, 4).High };
            SArena_EndScratch(scratch);
            return ink;
        }

        static void Build()
        {
            const auto cell = UI::ElementOptions{}.Width(UI::SizePixels(48)).Height(UI::SizePixels(40))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
            const auto label = SString_Literal(UI::GetArena(), S("H"));
            const auto textCell = [&](const SChar* id, const UI::ElementOptions& options, const UI::TextOptions& text = {}) {
                UI::BeginContainer(id, options);
                UI::Text(S("text"), label, text);
                UI::EndContainer();
            };
            const auto paper = UI::ElementOptions{}.BackgroundColor(Color(0xffffff)).WithDefaults(cell);
            UI::BeginContainer(S("backdrop"), UI::ElementOptions{}.Row().BackgroundColor(Background));
            UI::BeginContainer(S("bar"), UI::ElementOptions{}.Row().Width(UI::SizePixels(240)).Height(UI::SizePixels(40))
                .Material().FontSize(21));
            textCell(S("label"), cell);
            textCell(S("custom"), cell, UI::TextOptions{}.FontColor(Color(0xff0000)));
            textCell(S("opaque"), paper);
            UI::BeginContainer(S("paper"), paper);
            textCell(S("nested"), UI::ElementOptions{}.Material(UI::GlassStyle{}).WithDefaults(cell));
            UI::EndContainer();
            UI::BeginContainer(S("icon"), cell);
            UI::Icon(S("search"), UI::IconId::Search, UI::IconOptions{}.FontSize(22));
            UI::EndContainer();
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Renderer_Glass_CompactControlSharesContrastWithTextAndIcons()
    {
        using App = RendererMaterialContrastApp;
        Session* app = OpenFor<App>({ 240, 40 });
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Glass);
        DO(app->Engine, "prefer theme light --wait");
        DO(app->Engine, "prefer scale 2 --wait");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf shader.snapshots == 4");
        DO(app->Engine, "perf shader.passes == 12");
        DO(app->Engine, "perf shader.surfaceCreates == 0");
        DO(app->Engine, "prefer scale 1 --wait");
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Default, { .BlurSigma = 0 }));
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf shader.snapshots == 4");
        DO(app->Engine, "perf shader.passes == 10");
        const auto scratch = SArena_BeginScratch();
        const auto frame = Host::ReadFrame(app->Host, { 0, 0, 240, 40 }, scratch.Arena);
        if (CHECK(frame.Data && frame.Width == 240 && frame.Height == 40))
        {
            const auto text = App::CellRange(frame, 0);
            const auto opaque = App::CellRange(frame, 2);
            const auto nested = App::CellRange(frame, 3);
            CHECK(text.Low < 60 && text.High > 200);
            CHECK(App::CellRange(frame, 1, 2).High > 200 && App::CellRange(frame, 1).High < 60);
            CHECK(opaque.Low < 60 && opaque.High == 255);
            CHECK(nested.Low < 60 && nested.High > 200);
            CHECK(App::CellRange(frame, 4).High > 180);
        }
        SArena_EndScratch(scratch);
        Close(app);
    }

    void Renderer_Glass_BackdropChange_EasesInkAndResistsThresholdJitter()
    {
        using App = RendererMaterialContrastApp;
        Session* app = OpenFor<App>({ 240, 40 }, false);
        auto* engine = app->Engine;
        auto& background = App::Background;
        background = Color(0xffffff);
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Glass);
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Default, UI::GlassStyle::Light()));
        DO(engine, "prefer theme light --wait");
        background = Color(0x000000);
        DO(engine, "wait --frames 1");
        const auto start = App::ReadInk(app);
        CHECK(start.Label < 100 && start.Icon < 100);
        DO(engine, "wait --frames 1 --delta-us 40000");
        const auto mid = App::ReadInk(app);
        CHECK(mid.Label > 165 && mid.Label < 215);
        CHECK(mid.Icon > 160 && mid.Icon < 215);
        DO(engine, "wait --frames 1 --delta-us 40000");
        const auto end = App::ReadInk(app);
        CHECK(end.Label > 230 && end.Icon > 220);

        // The Light preset's nominal cutoff is around 59/255. Keep the previous
        // choice on both sides of it until the backdrop leaves the dead band.
        DO(engine, "perf --reset");
        background = Color(0x3d3d3d);
        DO(engine, "wait --frames 7");
        DO(engine, "perf shader.surfaceCreates == 0");
        CHECK(App::ReadInk(app).Label > 230);
        background = Color(0x505050);
        DO(engine, "wait --frames 1");
        DO(engine, "wait --max-frames 6");
        CHECK(App::ReadInk(app).Label < 160);
        background = Color(0x383838);
        DO(engine, "wait --frames 7");
        CHECK(App::ReadInk(app).Label < 160);
        background = Color(0x000000);
        DO(engine, "prefer motion reduced");
        const auto reduced = App::ReadInk(app);
        CHECK(reduced.Label > 230 && reduced.Icon > 220);
        Close(app);
    }

    void Renderer_Frost_ReplacingGlass_StopsContrastAnimationAndKeepsThemeInk()
    {
        using App = RendererMaterialContrastApp;
        Session* app = OpenFor<App>({ 240, 40 }, false);
        auto* engine = app->Engine;
        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Glass);
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Default, UI::GlassStyle::Light()));
        CHECK(UI::Materials::SetFrostPreset(UI::MaterialVariant::Default, UI::FrostStyle::Light()));
        DO(engine, "prefer theme dark --wait");
        DO(engine, "perf --reset");
        App::Background = Color(0xffffff);
        DO(engine, "wait --frames 1");
        DO(engine, "perf requested.animation == 1");

        UI::Settings::SetSurfaceMaterial(UI::SurfaceMaterial::Frost);
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 2");
        DO(engine, "perf requested.animation == 0");
        const auto ink = App::ReadInk(app);
        CHECK(ink.Label > 230 && ink.Icon > 220);
        Close(app);
    }

    struct RendererGlassInteractionApp
    {
        static void Build()
        {
            UI::BeginContainer(S("base"), UI::ElementOptions{}.Row().BackgroundColor(Color(0x404040)));
            auto glass = UI::ElementOptions{}.Width(UI::SizePixels(180)).Height(UI::SizePixels(48))
                .Material(UI::GlassStyle{});
            UI::MakeElement(S("rest"), glass);
            UI::MakeElement(S("action"), glass.Hoverable().Clickable().SuppressInteractionOverlays());
            UI::EndContainer();
        }
    };

    void Renderer_Glass_PointerMovementAndPressLeaveLightingUnchanged()
    {
        Session* app = OpenFor<RendererGlassInteractionApp>({ 360, 48 }, false);
        auto* engine = app->Engine;
        DO(engine, "prefer theme dark --wait");
        DO(engine, "pointer move 204,12 --wait");
        CHECK(RenderedBoxesEqual(app, S("rest"), S("action")));
        DO(engine, "pointer down 204,12 --wait");
        CHECK(RenderedBoxesEqual(app, S("rest"), S("action")));
        DO(engine, "pointer up 204,12 --wait");
        DO(engine, "pointer move 336,12 --wait");
        CHECK(RenderedBoxesEqual(app, S("rest"), S("action")));
        Close(app);
    }

    struct RendererSnappedPillApp
    {
        static void Build()
        {
            UI::BeginContainer(S("base"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill())
                .BackgroundColor(Color(0xffffff)).Padding(UI::Padding(2)));
            UI::MakeElement(S("pill"), UI::ElementOptions{}.Width(UI::SizePixels(76)).Height(UI::SizePixels(28))
                .BorderRadius(UI::BorderRadius(14)).Material());
            UI::EndContainer();
        }
    };

    void Renderer_Backdrop_FillsSnappedPillAtFractionalScale()
    {
        Session* app = OpenFor<RendererSnappedPillApp>({ 80, 32 });
        CHECK(UI::Materials::SetGlassPreset(UI::MaterialVariant::Default, { .Highlight = 0 }));
        DO(app->Engine, "prefer theme dark");
        DO(app->Engine, "prefer scale 1.25");
        for (auto material : { UI::SurfaceMaterial::Frost, UI::SurfaceMaterial::Glass })
        {
            UI::Settings::SetSurfaceMaterial(material);
            DO(app->Engine, "wait --frames 2");
            const auto scratch = SArena_BeginScratch();
            const auto frame = Host::ReadFrame(app->Host, { 0, 0, 100, 40 }, scratch.Arena);
            if (CHECK(frame.Data && frame.Width == 100 && frame.Height == 40))
            {
                const auto red = [&](u32 x, u32 y) { return frame.Data[y * frame.Stride + x * 4 + 2]; };
                const auto center = red(50, 20);
                CHECK(center < 200);
                CHECK(abs(red(50, 37) - center) < 16 && red(50, 38) == 255);
                CHECK(abs(red(97, 20) - center) < 16 && red(98, 20) == 255);
                CHECK(red(50, 2) == 255 && red(2, 20) == 255 && red(3, 3) == 255);
            }
            SArena_EndScratch(scratch);
        }
        Close(app);
    }

    void Renderer_Blur_KeepsThinStripesCentered()
    {
        RendererTargetApp app;
        for (const f32 scale : { 1.0f, 1.25f, 1.5f, 2.0f })
        {
            app.Begin({ 256, 128 }, scale);
            Renderer::FillRect({ 60, 0, 68, 64 }, Color(255, 255, 255));
            Renderer::DrawBackdropShader(GlassLens(0, 8.8f), { 0, 0, 128, 64 });
            Renderer::EndFrame();

            const i32 center = (i32)(64 * scale);
            const auto row = app.ReadRow(center / 2, 32, center);
            if (row.Data)
                CHECK(row.Data[0] > row.Data[12 * 4] && row.Data[12 * 4] > row.Data[24 * 4]);
        }
    }

    void Renderer_Blur_HighRadiusFadesWithoutEchoes()
    {
        RendererTargetApp app;
        auto checkFade = [&](i32 center, i32 width)
        {
            const auto row = app.ReadRow(64, width, center);
            if (!row.Data) return;
            CHECK(row.Data[0] > row.Data[24 * 4] && row.Data[24 * 4] > row.Data[(row.Width - 1) * 4]);
            u8 lowest = row.Data[0];
            for (u32 i = 1; i < row.Width; ++i)
            {
                const u8 value = row.Data[i * 4];
                if (!CHECK(value <= lowest + 1)) break;
                lowest = min(lowest, value);
            }
        };

        app.Begin({ 320, 128 });
        Renderer::FillRect({ 160, 0, 164, 128 }, Color(255, 255, 255));
        Renderer::DrawBackdropShader(UntintedFrost(), { 0, 0, 320, 128 });
        Renderer::EndFrame();
        checkFade(162, 96);

        app.Begin({ 256, 128 }, 2);
        Renderer::FillRect({ 64, 0, 66, 64 }, Color(255, 255, 255));
        Renderer::DrawBackdropShader(GlassLens(0, 11.2f), { 0, 0, 128, 64 });
        Renderer::EndFrame();
        checkFade(130, 64);
    }

    void Renderer_Backdrop_ClampsToViewportAfterResize()
    {
        RendererTargetApp app;
        for (i32 size : { 64, 128, 64 })
        {
            app.Begin({ (u32)size, (u32)size });
            Renderer::FillRect({ 0, 0, size, size }, Color(255, 0, 0));
            Renderer::DrawBackdropShader(GlassLens(0, 1.6f), { 0, 0, size + 16, size + 16 });
            Renderer::EndFrame();

            const auto pixel = MatchRow(app.ReadRow(size - 1, size));
            CHECK(pixel(0, 255, 0, 0) && pixel(size - 1, 255, 0, 0));
        }
    }

    void Renderer_Backdrop_StaysAlignedWhenCaptureSizeRoundsUp()
    {
        RendererTargetApp app;
        app.Begin({ 128, 20 });
        const auto capture = [](f32 scale)
        {
            return Shaders::Photo({ .contrast = 1, .saturation = 1, .source = Renderer::ShaderSource().AtScale(scale) });
        };
        Renderer::FillRect({ 4, 8, 7, 11 }, Color(255, 0, 0));
        Renderer::DrawBackdropShader(capture(0.25f), { 1, 1, 10, 18 });
        const auto hundredth = capture(0.01f);
        Renderer::FillRect({ 11, 1, 61, 18 }, Color(0, 255, 0));
        Renderer::DrawBackdropShader(hundredth, { 11, 1, 112, 18 });
        Renderer::FillRect({ 112, 1, 120, 19 }, Color(64, 0, 0));
        Renderer::FillRect({ 120, 1, 128, 19 }, Color(0, 32, 0));
        Renderer::DrawBackdropShader(hundredth, { 112, 1, 128, 19 });
        Renderer::EndFrame();

        const auto pixel = MatchRow(app.ReadRow(9, 128));
        CHECK(pixel(5, 255, 0, 0));
        CHECK(pixel(11, 0, 255, 0) && pixel(111, 0, 0, 0));
        CHECK(pixel(120, 32, 16, 0));
    }

    void Renderer_Shaders_ComposeImagesAndSnapshotBackdrop()
    {
        RendererTargetApp app;
        for (u32 width : { 48u, 64u, 48u })
        {
            const u8 pixels[] = { 0, 0, 16, 255, 0, 16, 0, 128 };
            auto image = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
                { .GenerateMipmaps = false }).Image;
            CHECK(Image::IsValid(image));
            app.Begin({ width, 12 }, 1, Color(16, 0, 0));
            auto brighten = [](Renderer::ShaderInput source = Renderer::ShaderSource())
            {
                return Shaders::Photo({ .exposure = 2, .contrast = 1, .saturation = 1, .source = source });
            };
            const auto effect = brighten();
            Renderer::DrawBackdropShader(effect, { 0, 0, 4, 12 });
            Renderer::FillRect({ 4, 0, 12, 12 }, Color(32, 64, 128));
            Renderer::PushClipRect({ 6, 0, 12, 12 });
            Renderer::DrawBackdropShader(effect, { 4, 0, 12, 12 });
            Renderer::PopClipRect();
            Renderer::DrawImage(image, { 12, 0, 20, 12 }, { .Source = Rect32f{ 1, 0, 2, 1 },
                .Sampling = Image::Sampling::Nearest, .Shader = effect });
            const auto first = brighten(image);
            const auto& list = Renderer::Internal::CurrentDrawList();
            const u32 before = list.Commands.Count;
            Renderer::DrawShader(brighten(brighten(first)), { 20, 0, (i32)width - 12, 12 });
            CHECK(list.Commands.Count == before + 3);
            Renderer::DrawShader(first, { (i32)width - 12, 0, (i32)width - 6, 12 });
            const u32 beforeImage = list.Commands.Count;
            const u32 retained = list.RetainedTextures.Count;
            Renderer::DrawImage(image, { (f32)width - 6, 0, (f32)width, 12 }, { .Shader = effect });
            CHECK(list.Commands.Count == beforeImage && list.Commands.Data[beforeImage - 1].Count == 2);
            CHECK(list.RetainedTextures.Count == retained);
            Image::Release(&image);
            Renderer::ClearImageTextures();
            Renderer::FillRect({ 8, 0, 10, 12 }, Color(0, 255, 0));
            Renderer::EndFrame();

            const auto pixel = MatchRow(app.ReadRow(6, (i32)width));
            CHECK(pixel(1, 32, 0, 0));
            CHECK(pixel(5, 32, 64, 128) && pixel(7, 64, 128, 255) && pixel(9, 0, 255, 0));
            CHECK(pixel(16, 8, 32, 0));
            CHECK(pixel(21, 128, 0, 0) && pixel(width - 13, 8, 128, 0));
            CHECK(pixel(width - 11, 32, 0, 0) && pixel(width - 5, 32, 0, 0));
        }
    }

    void Renderer_ShaderBatches_PreserveClippingAndPainterOrder()
    {
        RendererTargetApp app;
        const u8 pixels[] = { 0, 0, 255, 255 };
        auto image = Image::LoadFromPixels({ 1, 1, 4, pixels, Image::PixelFormat::BGRA8Premultiplied }).Image;
        app.Begin({ 32, 12 });
        const auto shader = Shaders::ShaderProbe({ .mode = 12, .a = image, .b = image });
        Renderer::DrawShader(shader, { 0, 0, 12, 12 }, { .Hover = 1 });
        Renderer::FillRect({ 0, 0, 2, 12 }, Color(0, 255, 0));
        Renderer::PathBuilder line(app.Scratch.Arena);
        line.MoveTo(4, 0).LineTo(4, 12);
        Renderer::DrawPath(line.View(), Renderer::PathStyle{}.Stroke(Color(255, 255, 255), 2));

        Renderer::PushClipRect({ 12, 0, 24, 12 }, 6, 6, 6, 6);
        Renderer::DrawShader(shader, { 0, 0, 24, 12 }, { .PointerX = 255 });
        Renderer::PopClipRect();
        Renderer::PushOpacity(0.5f);
        Renderer::DrawShader(shader, { 8, 0, 20, 12 }, { .Time = 1 });
        Renderer::PopOpacity();

        const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
        CHECK(commands.Count == 3 && commands.Data[0].Count == 3);
        Renderer::DrawShader(shader, { 3, 8, 5, 12 }, { .Time = 1 });
        CHECK(commands.Count == 4);
        Renderer::FillRect({ 26, 0, 32, 12 }, Color(255, 0, 0));
        Renderer::DrawShader(shader, { 24, 0, 32, 12 }, { .Time = 1 });
        CHECK(commands.Count == 6 && commands.Data[5].Count == 1);
        Renderer::EndFrame();
        Image::Release(&image);

        const auto pixel = MatchRow(app.ReadRow(6, 32));
        CHECK(pixel(0, 0, 255, 0) && pixel(4, 255, 255, 255));
        CHECK(pixel(10, 128, 0, 127) && pixel(16, 0, 128, 127));
        CHECK(pixel(22, 0, 255, 0) && pixel(28, 0, 0, 255));
        CHECK(MatchRow(app.ReadRow(10, 32))(4, 0, 0, 255));
        CHECK(MatchRow(app.ReadRow(0, 32))(23, 0, 0, 0));
    }

    void Renderer_ShaderBatches_RespectTextureBindingsAndCaptureBarriers()
    {
        RendererTargetApp app;
        const u8 pixels[] = { 0, 0, 255, 255, 0, 255, 0, 255 };
        auto red = Image::LoadFromPixels({ 1, 1, 4, pixels, Image::PixelFormat::BGRA8Premultiplied }).Image;
        auto green = Image::LoadFromPixels({ 1, 1, 4, pixels + 4, Image::PixelFormat::BGRA8Premultiplied }).Image;
        app.Begin({ 20, 4 });
        Shaders::ShaderProbeParams p = { .transform = { { 1, 0, 0 }, { 0, 1, 0 } }, .a = red, .b = green };
        const auto first = Shaders::ShaderProbe(p);
        Renderer::DrawShader(first, { 0, 0, 4, 4 });
        p.a = green;
        p.b = red;
        Renderer::DrawShader(Shaders::ShaderProbe(p), { 4, 0, 8, 4 });
        Renderer::DrawShader(first, { 8, 0, 12, 4 });
        const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
        CHECK(commands.Count == 2 && commands.Data[0].Count == 2);
        Renderer::DrawBackdropShader(Shaders::Photo({ .contrast = 1, .saturation = 1 }), { 12, 0, 16, 4 });
        Renderer::DrawShader(first, { 16, 0, 20, 4 });
        CHECK(commands.Count == 5);
        Renderer::EndFrame();
        Image::Release(&red);
        Image::Release(&green);
        const auto pixel = MatchRow(app.ReadRow(2, 20));
        CHECK(pixel(2, 255, 0, 0) && pixel(6, 0, 255, 0) && pixel(10, 255, 0, 0));
        CHECK(pixel(14, 0, 0, 0) && pixel(18, 255, 0, 0));
    }

    void Renderer_Shaders_ScaleSampleAndTransform()
    {
        RendererTargetApp app;
        const u8 pixels[] = { 0, 0, 128, 255, 0, 128, 0, 255 };
        auto image = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false }).Image;
        CHECK(Image::IsValid(image));
        app.Begin({ 62, 7 }, 1, Color(4, 5, 6));
        Shaders::ShaderProbeParams p = { .transform = { { 0, 0, 1 }, { 1, 0, 0 } },
            .coordinates = { 1.375f, 1.875f }, .a = image, .b = image };
        for (i32 i = 0; i < 6; ++i)
        {
            p.mode = (u32)i;
            Renderer::DrawShader(Shaders::ShaderProbe(p), { i * 4, 0, i * 4 + 4, 7 });
        }
        const auto& list = Renderer::Internal::CurrentDrawList();
        CHECK(list.Commands.Count == 1 && list.Commands.Data[0].Count == 6);
        p.mode = 6;
        const auto probe = Shaders::ShaderProbe(p);
        Renderer::DrawShader(probe.AtScale(0.5f), { 24, 0, 31, 7 });
        p.mode = 7;
        p.a = probe.AtScale(0.5f);
        p.b = probe.AtScale(1.5f);
        const auto before = list.Commands.Count;
        Renderer::DrawShader(Shaders::ShaderProbe(p), { 31, 0, 38, 7 });
        CHECK(list.Commands.Count == before + 3);
        p.b = p.a;
        Renderer::DrawShader(Shaders::ShaderProbe(p), { 38, 0, 45, 7 });
        CHECK(list.Commands.Count == before + 5);
        p.mode = 8;
        p.a = p.b = image;
        const auto discard = Shaders::ShaderProbe(p);
        Renderer::DrawShader(discard, { 45, 0, 48, 7 });
        Renderer::DrawShader(discard.AtScale(0.5f), { 48, 0, 55, 7 });
        const auto mixed = Shaders::ShaderProbe({ .mode = 7, .a = Renderer::ShaderSource(), .b = Renderer::ShaderSource().AtScale(0.5f) });
        Renderer::DrawImage(image, { 55, 0, 62, 7 }, { .Shader = mixed });
        Renderer::EndFrame();
        const auto pixel = MatchRow(app.ReadRow(3, 62));
        CHECK(pixel(0, 128, 0, 0) && pixel(4, 128, 0, 0));
        CHECK(pixel(8, 0, 0, 128) && pixel(11, 128, 0, 0));
        CHECK(pixel(12, 32, 0, 96) && pixel(15, 96, 0, 32));
        CHECK(pixel(16, 128, 0, 0) && pixel(19, 0, 0, 128));
        CHECK(pixel(20, 96, 0, 32) && pixel(23, 0, 0, 128));
        CHECK(pixel(27, 4, 4, 64));
        CHECK(pixel(34, 4, 4, 11) && pixel(41, 4, 4, 4));
        CHECK(pixel(46, 4, 5, 6) && pixel(51, 4, 5, 6));
        CHECK(pixel(58, 2, 1, 4));
        Image::Release(&image);
    }

    void Renderer_Shaders_FitTextureBudget()
    {
        Renderer::ShaderOutput bgra{ .Scale = 2 };
        const auto wide = Renderer::ShaderSurface::FitSize(8192, 4096, 16384, bgra);
        CHECK(wide.Width == 8192 && wide.Height == 4096 && bgra.Scale == 1);

        Renderer::ShaderOutput fp16{ .Format = Renderer::ShaderFormat::RGBA16Float };
        const auto square = Renderer::ShaderSurface::FitSize(8192, 8192, 16384, fp16);
        CHECK(square.Width == 4096 && square.Height == 4096 && fp16.Scale == 0.5f);

        fp16.Scale = 1;
        const auto rounded = Renderer::ShaderSurface::FitSize(6000, 4000, 16384, fp16);
        CHECK(rounded.Width == 5016 && rounded.Height == 3344 && fp16.Scale == 0.836f);
    }

    void Renderer_Shaders_DownscaleOversizedPassesAndCaptures()
    {
        RendererTargetApp app;
        app.Begin({ 64, 16 }, 2, Color(4, 5, 6));
        const auto limit = Renderer::Backend::MaxImageTextureDimension();
        const auto& list = Renderer::Internal::CurrentDrawList();
        const auto start = list.Commands.Count;
        const auto source = Renderer::ShaderSource();
        const auto probe = Shaders::ShaderProbe({ .mode = 6, .a = source, .b = source });
        Renderer::DrawBackdropShader(probe.AtScale(1e38f), { 0, 0, (i32)limit * 2, 8 });
        CHECK(list.Commands.Count == start + 3);
        const auto& capture = list.Commands.Data[start];
        CHECK(capture.Pass->Output->Size.Width == limit && capture.Pass->Output->Size.Height == 4);
        CHECK((list.Instances.Data[capture.Start].Flags & LoopUIDrawFlagDownsample) != 0);
        Renderer::EndFrame();

        const auto pixel = MatchRow(app.ReadRow(8, 64));
        CHECK(pixel(0, 255, 4, 64) && pixel(63, 255, 4, 64));
    }

    void Renderer_Shaders_ShareCapturesByScaleAndFormat()
    {
        RendererTargetApp app;
        app.Begin({ 96, 24 }, 2, Color(4, 5, 6));
        const auto fp16 = Renderer::ShaderFormat::RGBA16Float;
        const auto half = Renderer::ShaderSource().AtScale(0.5f);
        const auto quarter = Renderer::ShaderSource().WithFormat(fp16).AtScale(0.25f);
        const auto& list = Renderer::Internal::CurrentDrawList();
        const auto start = list.Commands.Count;
        Renderer::DrawBackdropShader(Shaders::ShaderProbe({ .mode = 7, .a = quarter, .b = half }), { 1, 1, 10, 10 });
        CHECK(list.Commands.Count == start + 3);
        Renderer::DrawBackdropShader(Shaders::ShaderProbe({ .mode = 9, .a = half, .b = half }).AtScale(0.5f),
            { 10, 1, 19, 10 }, { .CornerRadii = { 1, 2, 3, 20 } });
        CHECK(list.Commands.Count == start + 6);
        const auto faint = Shaders::ShaderProbe({ .mode = 10, .a = half, .b = half.WithFormat(fp16) });
        Renderer::DrawBackdropShader(Shaders::ShaderProbe({ .mode = 11, .a = faint.AtScale(0.5f),
            .b = faint.WithFormat(fp16).AtScale(0.5f) }), { 19, 1, 28, 10 });
        CHECK(list.Commands.Count == start + 11);
        Renderer::FillRect({ 28, 1, 33, 10 }, Color(32, 64, 0));
        Renderer::FillRect({ 33, 1, 38, 10 }, Color(0, 32, 64));
        Renderer::DrawBackdropShader(Shaders::Photo({ .exposure = 2, .contrast = 1, .saturation = 1, .source = quarter }),
            { 28, 1, 38, 10 });
        Renderer::EndFrame();

        const auto pixel = MatchRow(app.ReadRow(10, 96));
        CHECK(pixel(10, 5, 5, 9));
        CHECK(pixel(28, 22, 36, 64));
        CHECK(pixel(46, 0, 255, 0));
        CHECK(pixel(58, 64, 128, 0) && pixel(73, 0, 64, 128));
    }

    void Renderer_Shaders_UseElementCornersForBackdrop()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []()
        {
            const auto probe = Shaders::ShaderProbe({ .mode = 9, .b = Renderer::ShaderSource() });
            UI::BeginContainer(S("host"), UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(30))
                .BorderRadius(UI::BorderRadius(1, 2, 3, 4)).BackdropShader(probe.AtScale(0.5f)));
            UI::EndContainer();
        };
        Session* app = OpenApp(config);
        DO(app->Engine, "wait --frames 2");
        const auto* ink = Automation::Result(DO(app->Engine, "ink --at 20,15"));
        CHECK(ink && IsText(Json::Get(ink, S("color")), S("#00461eff")));
        Close(app);
    }

    void Renderer_FlatAlphaFills_RespectClippingAndBlendOrder()
    {
        RendererTargetApp app;
        app.Begin({ 1024, 640 });
        const Rect32 viewport = { 0, 0, 1024, 640 };
        Renderer::FillRect(viewport, Color(255, 0, 0));
        Renderer::PushClipRect({ 0, 0, 320, 256 });
        Renderer::FillRect(viewport, Color(0, 255, 0, 128));
        Renderer::PopClipRect();
        Renderer::FillRect({ 160, 0, 480, 256 }, Color(0, 0, 255, 128));

        const Color white(255, 255, 255, 128);
        Renderer::PushClipRect({ 0, 300, 319, 556 });
        Renderer::FillRect(viewport, white);
        Renderer::PopClipRect();

        const Rect32 lower = { 0, 300, 500, 600 };
        Renderer::PushOpacity(0.5f);
        Renderer::FillRect(lower, white);
        Renderer::PopOpacity();
        const bool snapping = Renderer::SetPixelSnapping(false);
        Renderer::FillRect(lower, white);
        Renderer::SetPixelSnapping(snapping);

        Renderer::PushClipRect({ 600, 0, 1000, 400 }, 200, 200, 200, 200);
        Renderer::FillRect({ 600, 0, 1000, 400 }, white);
        Renderer::PopClipRect();

        const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
        CHECK(commands.Count == 3);
        CHECK(commands.Data[0].Mode == Renderer::QuadMode::Opaque);
        CHECK(commands.Data[1].Mode == Renderer::QuadMode::FlatAlpha && commands.Data[1].Count == 2);
        CHECK(commands.Data[2].Mode == Renderer::QuadMode::Standard && commands.Data[2].Count == 4);
        Renderer::EndFrame();

        const auto pixel = MatchRow(app.ReadRow(0, 1024));
        CHECK(pixel(159, 127, 128, 0));
        CHECK(pixel(319, 63, 64, 128));
        CHECK(pixel(320, 127, 0, 128));
        CHECK(pixel(600, 255, 0, 0));
    }

    void Image_RecordedDraws_PreserveSamplingAndRetainReusedTextures()
    {
        RendererTargetApp app;
        const u8 pixels[] = { 255, 255, 255, 255, 0, 0, 0, 255 };
        Image::Handle image = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false }).Image;
        CHECK(Image::IsValid(image));
        app.Begin({ 32, 16 });
        Renderer::PushClipRect({ 2, 0, 8, 8 });
        Renderer::DrawImage(image, { 0, 0, 12, 8 },
            { .Source = Rect32f{ -1, 0, 1, 1 }, .Sampling = Image::Sampling::Nearest, .Tint = Color(128, 128, 128) });
        Renderer::PopClipRect();
        Renderer::DrawImage(image, { 8, 0, 24, 8 }, { .Repeat = Renderer::ImageTile{ 10, 0, 8, 8 } });
        Renderer::DrawImage(image, { 0, 8, 16, 16 });
        Renderer::DrawImage(image, { 0, 0, 8, 8 }, { .Source = Rect32f{ 2, 0, 3, 1 } });
        const auto& list = Renderer::Internal::CurrentDrawList();
        CHECK(list.Instances.Count == 3 && list.Commands.Count == 1);

        // A recorded draw owns its texture even when a new image reuses the slot.
        const Image::Handle old = image;
        Image::Release(&image);
        image = Image::LoadFromPixels({ 1, 1, 4, pixels, Image::PixelFormat::BGRA8Premultiplied }).Image;
        CHECK(image.Index == old.Index && image.Generation != old.Generation);
        const auto stale = Image::GetInfo(old);
        CHECK(stale.Status == Image::Status::Invalid && stale.Error == Image::Error::InvalidArgument);
        CHECK(stale.Width == 0 && stale.Height == 0);
        Renderer::DrawImage(image, { 24, 0, 32, 8 });
        Renderer::DrawImage(old, { 24, 8, 32, 16 });
        CHECK(list.Instances.Count == 4 && list.Commands.Count == 2);
        Renderer::EndFrame();

        const auto frame = Renderer::ReadTarget(app.Target, { 0, 0, 32, 16 }, app.Scratch.Arena);
        Image::Release(&image);
        if (!CHECK(frame.Data && frame.Width == 32 && frame.Height == 16)) return;
        auto value = [&](u32 x, u32 y) { return frame.Data[y * frame.Stride + x * 4]; };
        CHECK(value(1, 4) == 0 && value(7, 4) == 128);
        CHECK(value(9, 4) == 0 && value(11, 4) == 255 && value(15, 4) == 0 && value(19, 4) == 255);
        CHECK(value(7, 12) > 0 && value(7, 12) < 255);
        CHECK(value(28, 4) == 255 && value(28, 12) == 0);
    }

    void Renderer_PixelSnapping_ControlsQuadAndPathAntialiasing()
    {
        Host::Config config = {};
        config.AppName = S("LoopUIUiTests");
        config.Build = []()
        {
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color{ 0, 0, 0, 255 }));
            {
                UI::Element& unsnapped = UI::BeginContainer(S("unsnapped"),
                    UI::ElementOptions{}
                        .Position(UI::Position::Absolute)
                        .Inset(UI::Inset(0))
                        .Width(UI::SizeFill())
                        .Height(UI::SizeFill())
                        .PixelSnapping(false));
                unsnapped.VisualTransform.TranslateX = 0.5f;

                UI::MakeElement(S("aa_box"),
                    UI::ElementOptions{}
                        .Position(UI::Position::Absolute)
                        .Inset(UI::Inset(10, UI::InsetAuto, UI::InsetAuto, 10))
                        .Width(UI::SizePixels(10))
                        .Height(UI::SizePixels(10))
                        .BackgroundColor(Color{ 255, 255, 255, 255 }));

                UI::MakeElement(S("snapped_override"),
                    UI::ElementOptions{}
                        .Position(UI::Position::Absolute)
                        .Inset(UI::Inset(40, UI::InsetAuto, UI::InsetAuto, 10))
                        .Width(UI::SizePixels(10))
                        .Height(UI::SizePixels(10))
                        .BackgroundColor(Color{ 255, 255, 255, 255 })
                        .PixelSnapping(true));

                UI::EndContainer();
            }
            UI::EndContainer();
        };
        Session* app = OpenApp(config, { 200, 200 });
        DO(app->Engine, "wait --frames 1");

        auto pixelR = [](const Image::Pixels& frame, u32 x, u32 y) -> u8
        {
            return frame.Data[y * frame.Stride + x * 4 + 0];
        };

        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 200, 200 }, readArena.Arena);
            CHECK(frame.Width == 200 && frame.Height == 200);

            const u8 aaLeft = pixelR(frame, 10, 15);
            const u8 aaMid = pixelR(frame, 15, 15);
            const u8 aaRight = pixelR(frame, 20, 15);
            CHECK(pixelR(frame, 9, 15) == 0);
            CHECK(aaLeft >= 110 && aaLeft <= 145);
            CHECK(aaMid == 255);
            CHECK(aaRight >= 110 && aaRight <= 145);
            CHECK(abs((i32)aaLeft - (i32)aaRight) <= 4);
            CHECK(pixelR(frame, 21, 15) == 0);

            for (u32 x = 9; x <= 22; ++x)
            {
                const u8 v = pixelR(frame, x, 45);
                CHECK(v == 0 || v == 255);
            }
            CHECK(pixelR(frame, 15, 45) == 255);
            SArena_EndScratch(readArena);
        }

        const u32 pixels[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
        const Image::LoadResult img = Image::LoadFromPixels({ 2, 2, 8, pixels, Image::PixelFormat::RGBA8Premultiplied });
        CHECK(img.Succeeded());

        Renderer::Target* target = Renderer::CreateTarget();
        Renderer::BeginFrame(target, { 200, 200 }, 1.0f, {});

        auto nearF = [](f32 a, f32 b) { return fabsf(a - b) < 0.001f; };
        const Rect32f fractional = { 10.3f, 20.4f, 30.8f, 40.9f };
        const auto& instances = Renderer::Internal::CurrentDrawList().Instances;

        Renderer::DrawImage(img.Image, fractional);
        CHECK(instances.Count == 1);
        CHECK(nearF(instances.Data[0].PosX, 10.3f) && nearF(instances.Data[0].PosY, 20.4f));
        CHECK(nearF(instances.Data[0].SizeW, 20.5f) && nearF(instances.Data[0].SizeH, 20.5f));
        CHECK((instances.Data[0].Flags & LoopUIDrawFlagExpandAA) == 0);

        Renderer::FillEllipse(25.3f, 30.4f, 10.25f, 8.75f, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 2);
        CHECK(nearF(instances.Data[1].PosX, 15.05f) && nearF(instances.Data[1].PosY, 21.65f));
        CHECK(nearF(instances.Data[1].SizeW, 20.5f) && nearF(instances.Data[1].SizeH, 17.5f));
        CHECK((instances.Data[1].Flags & LoopUIDrawFlagExpandAA) != 0);

        Renderer::DrawEllipse(25.3f, 30.4f, 10.25f, 8.75f, Color{ 255, 255, 255, 255 }, 1.5f);
        CHECK(instances.Count == 3);
        CHECK(nearF(instances.Data[2].PosX, 15.05f) && nearF(instances.Data[2].SizeW, 20.5f));
        CHECK((instances.Data[2].Flags & LoopUIDrawFlagExpandAA) != 0);

        Renderer::PushMatrix(Matrix3x2::Translation(0.4f, 0.0f));
        Renderer::FillRect({ 10, 20, 30, 40 }, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 4);
        CHECK(nearF(instances.Data[3].PosX, 10.0f) && nearF(instances.Data[3].SizeW, 20.0f));
        CHECK((instances.Data[3].Flags & LoopUIDrawFlagNoSDF) != 0);
        CHECK((instances.Data[3].Flags & LoopUIDrawFlagExpandAA) == 0);

        const bool prev = Renderer::SetPixelSnapping(false);
        CHECK(prev == true);
        Renderer::FillRect({ 10, 20, 30, 40 }, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 5);
        CHECK(nearF(instances.Data[4].PosX, 10.4f) && nearF(instances.Data[4].SizeW, 20.0f));
        CHECK((instances.Data[4].Flags & LoopUIDrawFlagNoSDF) == 0);
        CHECK((instances.Data[4].Flags & LoopUIDrawFlagExpandAA) != 0);

        const u32 beforeLarge = instances.Count;
        Renderer::FillRect({ 0, 0, 300, 300 }, Color{ 255, 255, 255, 255 }, 8, 8, 8, 8);
        CHECK(instances.Count == beforeLarge + 1);
        CHECK((instances.Data[beforeLarge].Flags & LoopUIDrawFlagExpandAA) != 0);

        const u32 beforeBorder = instances.Count;
        Renderer::DrawBorder({ 10, 20, 40, 50 }, Color{}, Color{ 255, 255, 255, 255 }, 2, 1, 3, 2);
        CHECK(instances.Count == beforeBorder + 1);
        CHECK((instances.Data[beforeBorder].Flags & LoopUIShadingTypeMask) == LoopUIShadingTypeAsymmetricBorder);
        CHECK((instances.Data[beforeBorder].Flags & LoopUIDrawFlagExpandAA) != 0);
        Renderer::PopMatrix();

        const SArenaTemp pathArena = SArena_BeginScratch();
        Renderer::PathBuilder horiz(pathArena.Arena, 4);
        horiz.MoveTo(10.0f, 50.0f).LineTo(90.0f, 50.0f);
        const Renderer::PathStyle alignedStroke = Renderer::PathStyle{}.Stroke(Color(255, 255, 255, 255), 1.0f).AlignStrokeToPixelGrid();
        auto pathSpanY = [&]()
        {
            const auto& vertices = Renderer::Internal::CurrentDrawList().PathVertices;
            const u32 before = vertices.Count;
            Renderer::DrawPath(horiz.View(), alignedStroke);
            f32 minY = 1e9f, maxY = -1e9f;
            for (u32 i = before; i < vertices.Count; ++i)
            {
                const f32 y = vertices.Data[i].Y;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
            return maxY - minY;
        };
        CHECK(fabsf(pathSpanY() - 2.01f) < 0.01f);
        CHECK(Renderer::SetPixelSnapping(true) == false);
        CHECK(fabsf(pathSpanY() - 1.0f) < 0.01f);

        Renderer::SetPixelSnapping(false);
        Renderer::EndFrame();

        Renderer::BeginFrame(target, { 200, 200 }, 1.0f, {});
        Renderer::PushMatrix(Matrix3x2::Translation(0.4f, 0.0f));
        Renderer::FillRect({ 10, 20, 30, 40 }, Color{ 255, 255, 255, 255 });
        CHECK(instances.Count == 1);
        CHECK(nearF(instances.Data[0].PosX, 10.0f));
        Renderer::PopMatrix();

        Renderer::FillEllipse(100.0f, 100.0f, 10.0f, 10.0f, Color{ 255, 255, 255, 255 });
        Renderer::EndFrame();
        {
            const SArenaTemp readArena = SArena_BeginScratch(pathArena.Arena);
            const Image::Pixels frame = Renderer::ReadTarget(target, { 0, 0, 200, 200 }, readArena.Arena);
            const u8 poleOutTop = pixelR(frame, 100, 89);
            const u8 poleOutBot = pixelR(frame, 100, 110);
            CHECK(poleOutTop > 0 && poleOutTop < 255);
            CHECK(poleOutBot > 0 && poleOutBot < 255);
            CHECK(abs((i32)poleOutTop - (i32)poleOutBot) <= 4);
            SArena_EndScratch(readArena);
        }
        SArena_EndScratch(pathArena);

        Renderer::DestroyTarget(target);
        Image::Handle imageHandle = img.Image;
        Image::Release(&imageHandle);
        Close(app);
    }
}
