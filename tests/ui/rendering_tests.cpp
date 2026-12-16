#include "tests/ui/support.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/renderer/internal/image_cache.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui_shaders/Adjust.h"
#include "loopui_shaders/Grayscale.h"
#include <string.h>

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

    struct RendererTestApp
    {
        static void Build() {}
    };

    static Color PixelAt(const Image::Pixels& frame, u32 x, u32 y)
    {
        const u8* bgra = frame.Data + y * frame.Stride + x * 4;
        return Color(bgra[2], bgra[1], bgra[0], bgra[3]);
    }

    void Image_TextureCacheReset_ReloadsEncodedImagesAndLosesDiscardedPixels()
    {
        Session* app = OpenFor<RendererTestApp>();
        Renderer::Target* target = Renderer::CreateTextureTarget();
        const u8 pixels[] = { 255, 255, 255, 255, 0, 0, 0, 255 };
        const SArenaTemp scratch = SArena_BeginScratch();
        u8* png = nullptr;
        u32 size = 0;
        CHECK(Image::EncodePng(scratch.Arena, { 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied }, &png, &size));
        CHECK(Image::LoadFromMemory(png, size, { .Decode = { .MaxDecodedBytes = 7 } }).Error == Image::Error::DecodedDataTooLarge);
        Image::Handle encoded = Image::LoadFromMemory(png, size).Image;
        SArena_EndScratch(scratch);
        Image::Handle discarded = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false, .DiscardPixels = true }).Image;
        CHECK(Image::IsValid(encoded) && Image::IsValid(discarded));
        CHECK(Image::UpdatePixels(encoded, { 2, 1, 8, pixels }) == Image::Error::InvalidArgument);

        auto draw = [&]()
        {
            Renderer::BeginFrame(target, { 16, 8 }, 1.0f, Color(0, 0, 0));
            Renderer::DrawImage(encoded, { 0, 0, 8, 8 });
            Renderer::DrawImage(discarded, { 8, 0, 16, 8 });
            const u32 count = Renderer::Internal::CurrentDrawList().Instances.Count;
            Renderer::EndFrame();
            return count;
        };
        CHECK(draw() == 2);
        CHECK(draw() == 2);
        Renderer::ClearImageResources();
        CHECK(draw() == 1);
        CHECK(Image::GetInfo(encoded).Status == Image::Status::Ready);
        CHECK(Image::GetInfo(discarded).Status == Image::Status::Lost);
        CHECK(Image::UpdatePixels(discarded, { 2, 1, 8, pixels }) == Image::Error::None);
        CHECK(draw() == 2 && Image::GetInfo(discarded).Status == Image::Status::Ready);
        Image::Release(&discarded);
        Image::Release(&encoded);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void Renderer_MaterialBackdrop_ClampsSamplingToRegion()
    {
        Session* app = OpenFor<RendererTestApp>();
        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 32, 24 }, 1.0f, Color(255, 0, 0));
        const Rect32 region = { 11, 7, 14, 10 };
        Renderer::FillRect(region, Color(0, 255, 0));
        Renderer::FillRect({ 13, 7, 14, 10 }, Color(0, 0, 255));
        Renderer::DrawMaterial(region,
            { .TintColor = {}, .TintOpacity = 0.0f, .LuminosityOpacity = 0.0f, .NoiseStrength = 0.0f });
        Renderer::FillRect({ 15, 7, 16, 10 }, Color(255, 255, 255));
        Renderer::EndFrame();

        const SArenaTemp scratch = SArena_BeginScratch();
        const auto row = Renderer::ReadTarget(target, { 12, 8, 16, 9 }, scratch.Arena);
        CHECK(row.Width == 4 && row.Height == 1);
        const u8* bgra = row.Data;
        CHECK(bgra[0] >= 127 && bgra[0] <= 128 && bgra[1] >= 127 && bgra[1] <= 128 && bgra[2] == 0);
        CHECK(bgra[8] == 0 && bgra[9] == 0 && bgra[10] == 255);
        CHECK(bgra[12] == 255 && bgra[13] == 255 && bgra[14] == 255);
        SArena_EndScratch(scratch);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void Renderer_FlatAlphaFills_RespectClippingAndBlendOrder()
    {
        Session* app = OpenFor<RendererTestApp>();
        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 1024, 640 }, 1.0f, Color(0, 0, 0));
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

        const SArenaTemp scratch = SArena_BeginScratch();
        const auto frame = Renderer::ReadTarget(target, { 0, 0, 1024, 1 }, scratch.Arena);
        CHECK(frame.Width == 1024 && frame.Height == 1);
        CHECK(PixelAt(frame, 159, 0) == Color(127, 128, 0));
        CHECK(PixelAt(frame, 319, 0) == Color(63, 64, 128));
        CHECK(PixelAt(frame, 320, 0) == Color(127, 0, 128));
        CHECK(PixelAt(frame, 600, 0) == Color(255, 0, 0));
        SArena_EndScratch(scratch);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void Image_UpdatePixels_ReusesTextureAcrossFrames()
    {
        Session* app = OpenFor<RendererTestApp>();
        Renderer::Target* target = Renderer::CreateTextureTarget();
        const u32 redPixels[] = { 0xffff0000, 0xffff0000, 0xffff0000, 0xffff0000 };
        const u32 bluePixels[] = { 0xff0000ff, 0xff0000ff, 0xff0000ff, 0xff0000ff };
        const Image::PixelView red = { 2, 2, 8, redPixels };
        const Image::PixelView blue = { 2, 2, 8, bluePixels };
        auto checkFrame = [&](const Image::PixelView& expected)
        {
            Renderer::EndFrame();
            const SArenaTemp scratch = SArena_BeginScratch();
            const auto frame = Renderer::ReadTarget(target, { 0, 0, 2, 1 }, scratch.Arena);
            CHECK(frame.Data && frame.Width == 2 && frame.Height == 1 && !memcmp(frame.Data, expected.Data, expected.Stride));
            SArena_EndScratch(scratch);
        };
        for (bool mipmaps : { false, true })
        {
            auto image = Image::LoadFromPixels(red, { .GenerateMipmaps = mipmaps, .DiscardPixels = !mipmaps }).Image;
            auto draw = [&]()
            {
                Renderer::BeginFrame(target, { 2, 1 }, 1.0f, Color(0, 0, 0));
                Renderer::DrawImage(image, { 0, 0, 2, 1 });
            };

            Renderer::BeginFrame(target, { 2, 1 }, 1.0f, Color(0, 0, 0));
            Renderer::DrawImage(image, { 0, 0, 1, 1 });
            const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
            CHECK(commands.Count == 1);
            auto original = Renderer::Backend::RetainTexture(commands.Data[0].Texture);
            CHECK(Image::UpdatePixels(image, blue) == Image::Error::None);
            Renderer::DrawImage(image, { 1, 0, 2, 1 });
            checkFrame(red);

            draw();
            CHECK(commands.Count == 1 && commands.Data[0].Texture == original);
            checkFrame(blue);
            for (const auto& next : { red, blue, red })
            {
                CHECK(Image::UpdatePixels(image, next) == Image::Error::None);
                draw();
                CHECK(commands.Count == 1 && commands.Data[0].Texture == original);
                checkFrame(next);
            }
            Renderer::Backend::ReleaseTexture(&original);

            CHECK(Image::UpdatePixels(image, red) == Image::Error::None);
            CHECK(Image::UpdatePixels(image, blue) == Image::Error::None);
            draw();
            Renderer::CancelFrame();
            if (mipmaps) Renderer::ClearImageResources();
            draw();
            checkFrame(blue);
            Image::Release(&image);
        }
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void Image_AffineTransforms_PreserveCornersAndClip()
    {
        Session* app = OpenFor<RendererTestApp>();
        auto* target = Renderer::CreateTextureTarget();
        const u32 pixels[] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffff00 };
        auto image = Image::LoadFromPixels({ 2, 2, 8, pixels }).Image;
        Renderer::BeginFrame(target, { 64, 48 }, 2, Color(0, 0, 0));
        Renderer::ImageDrawOptions draw = { .Sampling = Image::Sampling::Nearest };
        draw.Transform = Matrix3x2::Rotation(LoopUI::HALF_PI);
        Renderer::DrawImage(image, { 0, 0, 8, 8 }, draw);
        draw.Transform = Matrix3x2::Scale(-1, 1);
        Renderer::PushMatrix(Matrix3x2::Translation(8, 0));
        Renderer::DrawImage(image, { 0, 0, 8, 8 }, draw);
        Renderer::PopMatrix();
        draw.Transform = { 1, 0, 1, 1 };
        Renderer::PushClipRect({ 28, 0, 32, 8 });
        Renderer::DrawImage(image, { 20, 0, 28, 8 }, draw);
        Renderer::PopClipRect();
        draw.Transform = {};
        Renderer::PushMatrix(Matrix3x2::Rotation(LoopUI::PI / 4) * Matrix3x2::Translation(8, 16));
        Renderer::DrawImage(image, { -4, -4, 4, 4 }, draw);
        Renderer::PopMatrix();
        draw.Transform = { 1, 1, 1, 1 };
        Renderer::DrawImage(image, { 16, 8, 24, 16 }, draw);
        CHECK(Renderer::Internal::CurrentDrawList().Instances.Count == 4);
        Renderer::EndFrame();

        const auto scratch = SArena_BeginScratch();
        const auto frame = Renderer::ReadTarget(target, { 0, 0, 64, 48 }, scratch.Arena);
        CHECK(frame.Data && frame.Width == 64 && frame.Height == 48);
        auto pixel = [&](u32 x, u32 y) { return PixelAt(frame, x * 2, y * 2); };
        CHECK(pixel(1, 1) == Color(0, 0, 255) && pixel(6, 1) == Color(255, 0, 0));
        CHECK(pixel(9, 1) == Color(0, 255, 0) && pixel(14, 1) == Color(255, 0, 0));
        CHECK(pixel(29, 6) == Color(255, 255, 0) && pixel(27, 6) == Color(0, 0, 0));
        CHECK(pixel(8, 11) == Color(255, 0, 0) && pixel(4, 12) == Color(0, 0, 0));
        SArena_EndScratch(scratch);
        Image::Release(&image);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void Image_CustomShaders_BatchByProgramAndParameters()
    {
        Session* app = OpenFor<RendererTestApp>();
        auto* target = Renderer::CreateTextureTarget();
        const u32 pixels[] = { 0xffff0000, 0x80008000 };
        auto image = Image::LoadFromPixels({ 2, 1, 8, pixels }).Image;
        Renderer::BeginFrame(target, { 48, 8 }, 1, Color(0, 0, 0));
        Renderer::ImageDrawOptions draw = { .Sampling = Image::Sampling::Nearest, .Effect = { ImageShaders::Grayscale, { 1 } } };
        Renderer::DrawImage(image, { 0, 0, 8, 8 }, draw);
        Renderer::DrawImage(image, { 8, 0, 16, 8 }, draw);
        draw.Effect.Params.Values[0] = 0;
        Renderer::DrawImage(image, { 16, 0, 24, 8 }, draw);
        draw.Effect = { ImageShaders::Adjust, { 1, 1, 1 } };
        draw.Effect.Params.Values[15] = 1;
        draw.Transform = Matrix3x2::Scale(-1, 1);
        Renderer::PushClipRect({ 24, 0, 32, 8 }, 4, 4, 4, 4);
        Renderer::DrawImage(image, { 24, 0, 32, 8 }, draw);
        Renderer::PopClipRect();
        draw.Effect.Shader = ImageShaders::Grayscale;
        Renderer::DrawImage(image, { 32, 0, 40, 8 }, draw);
        Renderer::DrawImage(image, { 40, 0, 48, 8 }, { .Sampling = Image::Sampling::Nearest });
        const auto& commands = Renderer::Internal::CurrentDrawList().Commands;
        CHECK(commands.Count == 5 && commands.Data[0].Count == 2);
        Renderer::EndFrame();

        const auto scratch = SArena_BeginScratch();
        const auto frame = Renderer::ReadTarget(target, { 0, 0, 48, 8 }, scratch.Arena);
        CHECK(frame.Data && frame.Width == 48 && frame.Height == 8);
        auto pixel = [&](u32 x) { return PixelAt(frame, x, 4); };
        CHECK(pixel(1) == Color(54, 54, 54) && pixel(9) == pixel(1));
        CHECK(pixel(17) == Color(255, 0, 0));
        CHECK(pixel(25) == Color(0, 128, 0) && pixel(30) == Color(0, 0, 255));
        CHECK(PixelAt(frame, 24, 0) == Color(0, 0, 0));
        CHECK(pixel(38) == pixel(1) && pixel(41) == pixel(17));
        SArena_EndScratch(scratch);
        Image::Release(&image);
        Renderer::DestroyTarget(target);
        Close(app);
    }

    void Image_RecordedDraws_PreserveSamplingAndRetainReusedTextures()
    {
        Session* app = OpenFor<RendererTestApp>();
        Renderer::Target* target = Renderer::CreateTextureTarget();
        const u8 pixels[] = { 255, 255, 255, 255, 0, 0, 0, 255 };
        Image::Handle image = Image::LoadFromPixels({ 2, 1, 8, pixels, Image::PixelFormat::BGRA8Premultiplied },
            { .GenerateMipmaps = false }).Image;
        CHECK(Image::IsValid(image));
        Renderer::BeginFrame(target, { 32, 16 }, 1.0f, Color(0, 0, 0));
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

        const SArenaTemp scratch = SArena_BeginScratch();
        const auto frame = Renderer::ReadTarget(target, { 0, 0, 32, 16 }, scratch.Arena);
        CHECK(frame.Width == 32 && frame.Height == 16);
        auto value = [&](u32 x, u32 y) { return frame.Data[y * frame.Stride + x * 4]; };
        CHECK(value(1, 4) == 0 && value(7, 4) == 128);
        CHECK(value(9, 4) == 0 && value(11, 4) == 255 && value(15, 4) == 0 && value(19, 4) == 255);
        CHECK(value(7, 12) > 0 && value(7, 12) < 255);
        CHECK(value(28, 4) == 255 && value(28, 12) == 0);
        SArena_EndScratch(scratch);
        Image::Release(&image);
        Renderer::DestroyTarget(target);
        Close(app);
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
            const Image::Pixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 200, 200 }, readArena.Arena);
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

        Renderer::Target* target = Renderer::CreateTextureTarget();
        Renderer::BeginFrame(target, { 200, 200 }, 1.0f, Color{ 0, 0, 0, 255 });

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

        Renderer::BeginFrame(target, { 200, 200 }, 1.0f, Color{ 0, 0, 0, 255 });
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
