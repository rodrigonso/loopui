#include "tests/ui/support.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/primitives/container.h"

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

        auto pixelR = [](const Renderer::FramePixels& frame, u32 x, u32 y) -> u8
        {
            return frame.Pixels[y * frame.Stride + x * 4 + 0];
        };

        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 200, 200 }, readArena.Arena);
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
        const Image::LoadResult img = Image::LoadFromPixels(2, 2, 8, pixels, Image::PixelFormat::RGBA8Premultiplied);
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
            const Renderer::FramePixels frame = Renderer::ReadTarget(target, { 0, 0, 200, 200 }, readArena.Arena);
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
