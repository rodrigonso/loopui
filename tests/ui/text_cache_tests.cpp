#include "tests/ui/support.h"
#include "loopui/renderer/internal/text.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct GlyphCacheColorClusterApp
    {
        static constexpr u32 c_selectors = 254;
        static inline SString Long = {};
        static inline bool ShowFresh = false;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            SChar units[2 + c_selectors];
            units[0] = 0xD83D;
            units[1] = 0xDE00;
            for (u32 i = 0; i < c_selectors; ++i) units[2 + i] = 0xFE0F;
            Long = SString_Make(permanentArena, 2 + c_selectors + 1, units, 2 + c_selectors);
            ShowFresh = false;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            UI::Text(S("long"), Long, UI::TextOptions{}.FontSize(24));
            if (ShowFresh) UI::Text(S("fresh"), SString_Literal(frame, S("\U0001F389")), UI::TextOptions{}.FontSize(24));
            UI::EndContainer();
        }
    };

    void GlyphCache_ColorCluster_AvoidsRepeatedRasterization()
    {
        Session* app = OpenFor<GlyphCacheColorClusterApp>({ 320, 200 });

        DO(app->Engine, "step 2");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "step 130");
        DO(app->Engine, "perf glyphs.rasterized == 0");

        GlyphCacheColorClusterApp::ShowFresh = true;
        DO(app->Engine, "step 1");
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(app->Engine, "ink fresh")), S("bounds"))));
        Close(app);
    }

    struct ShapeCacheResetApp
    {
        static constexpr u32 c_stressCount = 1100;
        static constexpr i32 c_left = 10;
        static inline const SChar* Blocks = S("\u2588\u2588\u2588\u2588");
        static inline f32 CellWidth = 0.0f;
        static inline f32 LineHeight = 0.0f;

        static void DrawBlocks(i32 top, Color first, Color second)
        {
            const Renderer::TextSpan spans[] = {
                { .Start = 0, .Length = 2, .TextColor = first },
                { .Start = 2, .Length = 2, .TextColor = second },
            };
            Renderer::DrawString(SString_FromCStr(UI::GetArena(), Blocks), { c_left, top, c_left + 400, top + 60 }, first, spans, 2, { nullptr, 40 },
                Renderer::TextAlign::TopLeft);
        }

        static inline bool KeptShapeIntact = false;

        static u64 Checksum(const Renderer::Text::ShapedText& shaped)
        {
            u64 hash = Hash64Bytes(shaped.Glyphs, shaped.GlyphCount * (u32)sizeof(Renderer::Text::ShapedGlyph));
            hash = Hash64Bytes(shaped.Clusters, shaped.ClusterCount * (u32)sizeof(Renderer::Text::ShapedCluster), hash);
            return Hash64Bytes(shaped.CaretOffsets, (shaped.TextLength + 1) * (u32)sizeof(f32), hash);
        }

        static void Render(UI::Element*)
        {
            const Physical::Size size = Renderer::MeasureString(Blocks, 4, { nullptr, 40 });
            CellWidth = size.Width / 4.0f;
            LineHeight = size.Height;
            DrawBlocks(10, Color(255, 0, 0), Color(0, 0, 255));
            DrawBlocks(80, Color(0, 0, 255), Color(255, 0, 0));

            const SChar* keptText = S("Borrowed until the frame ends");
            Renderer::Text::ShapedText kept = {};
            Renderer::Text::Shape({ keptText, SStr_Length(keptText), { nullptr, 14 }, nullptr, 0 }, UI::GetArena(), &kept);
            const u64 before = Checksum(kept);

            SChar line[64];
            for (u32 i = 0; i < c_stressCount; i++)
            {
                SStr_Format(line, S("Row %u of a list long enough to be cut"), i);
                Renderer::DrawString(SString_FromCStr(UI::GetArena(), line), { c_left, 300, c_left + 60, 320 }, Color(200, 200, 200), { nullptr, 14 },
                    Renderer::TextAlign::MiddleLeft, Renderer::TextOverflow::Ellipsis);
            }

            KeptShapeIntact = kept.GlyphCount > 0 && Checksum(kept) == before;
            Renderer::Text::Release(&kept);
        }

        static void Build()
        {
            UI::MakeElement(S("canvas"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).RenderForeground(Render));
        }
    };

    void ShapeCache_MidFrameReset_PreservesLiveShapesAndColors()
    {
        Session* app = OpenFor<ShapeCacheResetApp>();
        Automation::Engine* engine = app->Engine;

        DO(engine, "step 1");
        DO(engine, "perf --reset");
        DO(engine, "step 3");
        DO(engine, "perf text.cacheResets >= 2");
        CHECK(ShapeCacheResetApp::KeptShapeIntact);

        const f32 firstX = ShapeCacheResetApp::c_left + ShapeCacheResetApp::CellWidth * 0.5f;
        const f32 lastX = ShapeCacheResetApp::c_left + ShapeCacheResetApp::CellWidth * 3.5f;
        const auto red = [&](f32 x, f32 y)
        {
            const Color ink = InkAt(engine, (i32)x, (i32)(y + ShapeCacheResetApp::LineHeight * 0.5f));
            return ink.R > 200 && ink.B < 60;
        };
        const auto blue = [&](f32 x, f32 y)
        {
            const Color ink = InkAt(engine, (i32)x, (i32)(y + ShapeCacheResetApp::LineHeight * 0.5f));
            return ink.B > 200 && ink.R < 60;
        };
        CHECK(red(firstX, 10));
        CHECK(blue(lastX, 10));
        CHECK(blue(firstX, 80));
        CHECK(red(lastX, 80));
        Close(app);
    }

    struct ShapeCacheTruncatedLabelsApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("labels"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().FlexWrap());
            for (u32 i = 0; i < 6000; i++)
            {
                const SChar text[] = { (SChar)('a' + i % 26), (SChar)('a' + i / 26 % 26), (SChar)('a' + i / 676 % 26), 0 };
                UI::Text(UI::KeyedID(S("label"), i), SString_FromCStr(frame, text),
                    UI::TextOptions{}.Width(UI::SizePixels(14)).TextOverflow(Renderer::TextOverflow::Ellipsis).TextWrap(UI::TextWrap::NoWrap));
            }
            UI::EndContainer();
        }
    };

    void ShapeCache_TruncatedLabels_ReuseShapes()
    {
        Session* app = OpenFor<ShapeCacheTruncatedLabelsApp>({ 1600, 1000 });
        DO(app->Engine, "wait");
        DO(app->Engine, "assert label:0 truncated == true");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "step 3");
        DO(app->Engine, "perf text.shaped == 0");
        Close(app);
    }

    struct ShapeCacheChangingLabelsApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("labels"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().FlexWrap());
            for (u32 i = 0; i < 2000; i++)
            {
                SChar text[32];
                SStr_Format(text, S("%u.%u"), i, UI::GetCurrentFrame());
                UI::Text(UI::KeyedID(S("label"), i), SString_FromCStr(frame, text));
            }
            UI::EndContainer();
        }
    };

    void ShapeCache_ChangingLabels_BoundsCommittedMemory()
    {
        Session* app = OpenFor<ShapeCacheChangingLabelsApp>({ 1600, 1000 });
        const auto committed = [app]
        {
            const Json::Value* report = Automation::Result(DO(app->Engine, "perf"));
            const Json::Value* memory = report ? Json::Get(report, S("memory")) : nullptr;
            const Json::Value* value = memory ? Json::Get(memory, S("committed")) : nullptr;
            return value ? Json::AsUInt(value) : UINT64_MAX;
        };
        DO(app->Engine, "step 10");
        const u64 before = committed();
        DO(app->Engine, "step 300");
        const u64 after = committed();
        CHECK(before != UINT64_MAX && after < before + (64ull << 20));
        if (after >= before + (64ull << 20)) printf("  arenas grew from %llu MB to %llu MB\n", before >> 20, after >> 20);
        Close(app);
    }

    struct ShapeCacheHiddenLabelsApp
    {
        static inline bool Show = true;

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("labels"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().FlexWrap());
            if (UI::Button::Build(S("toggle"), SString_Literal(frame, S("Toggle"))).MouseClicked(Input::PointerButton::Left)) Show = !Show;
            if (Show)
            {
                for (u32 i = 0; i < 6000; i++)
                {
                    const SChar text[] = { (SChar)('a' + i % 26), (SChar)('a' + i / 26 % 26), (SChar)('a' + i / 676 % 26), 0 };
                    UI::Text(UI::KeyedID(S("label"), i), SString_FromCStr(frame, text));
                }
            }
            UI::EndContainer();
        }
    };

    void ShapeCache_HiddenLabels_RetainShapesAcrossRemount()
    {
        ShapeCacheHiddenLabelsApp::Show = true;
        Session* app = OpenFor<ShapeCacheHiddenLabelsApp>({ 1600, 1000 });
        DO(app->Engine, "wait");
        DO(app->Engine, "click toggle");
        DO(app->Engine, "step 5");
        DO(app->Engine, "perf --reset");
        DO(app->Engine, "click toggle");
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf text.shaped == 0");
        Close(app);
    }
}
