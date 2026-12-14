#include "tests/ui/support.h"
#include "loopui/platform/clipboard/clipboard.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/draw_list.h"
#include "loopui/platform/text/text.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    struct RichTextSelectionApp
    {
        static inline Opt<u32> LastHoveredLink = {};
        static inline Opt<u32> LastClickedLink = {};
        static inline u32 LinkClickCount = 0;
        static inline u32 LastSelStart = 0;
        static inline u32 LastSelEnd = 0;

        static void Reset()
        {
            LastHoveredLink = {};
            LastClickedLink = {};
            LinkClickCount = 0;
            LastSelStart = 0;
            LastSelEnd = 0;
        }

        static void Build()
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(12)).Gap(12));
            {
                UI::BeginContainer(S("fit_box"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                {
                    const SChar* fitStr = S("Status: ready inline_code ok");
                    const UI::RichText::Span fitSpans[] = {
                        { .Start = 0, .Length = 7, .FontStyle = Renderer::FontStyle_Bold },
                        { .Start = 8, .Length = 5, .TextColor = Color(40, 180, 90) },
                        { .Start = 14, .Length = 11, .BackgroundColor = Color(60, 60, 75), .FontFamily = Font::Monospace, .CornerRadius = 4, .HorizontalPadding = 3 },
                    };
                    UI::RichText::Build(S("fit_multi"), SString_FromCStr(arena, fitStr), fitSpans, 3,
                        UI::RichText::Options{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                }
                UI::EndContainer();

                UI::Text(S("sel_plain"), SString_Literal(arena, S("Selectable plain text")),
                    UI::TextOptions{}.Selectable().Width(UI::SizeFit()));

                const SChar* docStr = S("Open link now\nSecond paragraph has bold colored words that wrap cleanly");
                const UI::RichText::Span docSpans[] = {
                    { .Start = 5, .Length = 4, .LinkId = 42u },
                    { .Start = 35, .Length = 12, .FontStyle = Renderer::FontStyle_Bold },
                    { .Start = 40, .Length = 13, .TextColor = Color(220, 80, 60) },
                };
                const UI::RichText::Result r = UI::RichText::Build(S("wrapped"), SString_FromCStr(arena, docStr), docSpans, 3,
                    UI::RichText::Options{}.Width(UI::SizePixels(180)).Selectable());
                LastHoveredLink = r.HoveredLink;
                if (r.ClickedLink)
                {
                    LastClickedLink = r.ClickedLink;
                    LinkClickCount++;
                }
                LastSelStart = r.SelectionStart;
                LastSelEnd = r.SelectionEnd;

                const UI::RichText::Span blockSpans[] = {
                    { .Start = 0, .Length = 2, .TextColor = Color(255, 0, 0), .FontSize = 36 },
                    { .Start = 2, .Length = 2, .TextColor = Color(0, 0, 255), .FontSize = 36 },
                };
                UI::RichText::Build(S("blocks"), SString_Literal(arena, S("\u2588\u2588\u2588\u2588")), blockSpans, 2);

                const UI::RichText::Span pillSpans[] = {
                    { .Start = 0, .Length = 12, .BackgroundColor = Color(0, 0, 255, 128), .CornerRadius = 4, .HorizontalPadding = 3 },
                    { .Start = 4, .Length = 2, .TextColor = Color(255, 0, 0) },
                };
                UI::RichText::Build(S("pill"), SString_Literal(arena, S("            ")), pillSpans, 2);

                const UI::RichText::Span spaceLink[] = { { .Start = 0, .Length = 8, .LinkId = 7u } };
                UI::RichText::Build(S("space_link"), SString_Literal(arena, S("        ")), spaceLink, 1);
                UI::Text(S("underlined_spaces"), SString_Literal(arena, S("        ")), UI::TextOptions{}.Underline());

                const UI::RichText::Span twoColors[] = {
                    { .Start = 0, .Length = 6, .TextColor = Color(255, 0, 0), .Decorations = Renderer::TextDecoration_Underline },
                    { .Start = 6, .Length = 6, .TextColor = Color(0, 0, 255), .Decorations = Renderer::TextDecoration_Underline },
                };
                UI::RichText::Build(S("two_color_underline"), SString_Literal(arena, S("            ")), twoColors, 2);
            }
            UI::EndContainer();
        }
    };

    void RichText_StyledLinks_SupportSelectionAndPaintDecorations()
    {
        RichTextSelectionApp::Reset();
        Session* app = OpenFor<RichTextSelectionApp>({ 480, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        DO(engine, "assert fit_multi.lineCount == 1");
        DO(engine, "assert fit_multi.spanCount == 3");

        const u64 lines = QueryNumber(engine, S("query wrapped --fields data.lineCount"), { S("data"), S("lineCount") });
        CHECK(lines >= 3 && lines != UINT64_MAX);

        DO(engine, "hover wrapped --offset 48,8");
        CHECK(RichTextSelectionApp::LastHoveredLink && RichTextSelectionApp::LastHoveredLink.Value == 42u);
        CHECK(Host::Offscreen::GetLastOutput(app->Host).Cursor == UI::Cursor::Hand);
        DO(engine, "assert wrapped.hoveredLink == 42");

        DO(engine, "hover wrapped --offset 12,8");
        CHECK(!RichTextSelectionApp::LastHoveredLink);
        CHECK(Host::Offscreen::GetLastOutput(app->Host).Cursor == UI::Cursor::IBeam);

        DO(engine, "hover sel_plain");
        CHECK(Host::Offscreen::GetLastOutput(app->Host).Cursor == UI::Cursor::IBeam);

        DO(engine, "hover wrapped --offset 48,8");

        DO(engine, "click wrapped --offset 48,8");
        CHECK(RichTextSelectionApp::LinkClickCount == 1);
        CHECK(RichTextSelectionApp::LastClickedLink && RichTextSelectionApp::LastClickedLink.Value == 42u);

        DO(engine, "wait --frames 60");
        DO(engine, "click wrapped --offset 12,8 --count 2");
        CHECK(RichTextSelectionApp::LastSelStart == 0 && RichTextSelectionApp::LastSelEnd == 4);

        DO(engine, "key --action edit.copy");
        {
            SArena* scratch = SArena_Create({ .Name = "clip" });
            u32 clipLen = 0;
            const SChar* clip = Clipboard::GetText(scratch, &clipLen);
            CHECK(clip && clipLen == 4 && SStr_Compare(clip, S("Open")) == 0);
            SArena_Release(scratch);
        }

        DO(engine, "key --action edit.selectAll");
        CHECK(RichTextSelectionApp::LastSelStart == 0 && RichTextSelectionApp::LastSelEnd > 50);

        DO(engine, "key Escape");
        CHECK(RichTextSelectionApp::LastSelStart == RichTextSelectionApp::LastSelEnd);

        const u32 clicksBeforeDrag = RichTextSelectionApp::LinkClickCount;
        DO(engine, "drag wrapped --offset 48,8 --by 52,0");
        CHECK(RichTextSelectionApp::LinkClickCount == clicksBeforeDrag);
        CHECK(RichTextSelectionApp::LastSelEnd > RichTextSelectionApp::LastSelStart);

        const Json::Value* blocks = Json::Get(Automation::Result(DO(engine, "ink blocks")), S("bounds"));
        const u32 blocksX = Json::AsUInt(Json::Get(blocks, S("x")), 0);
        const u32 blocksY = Json::AsUInt(Json::Get(blocks, S("y")), 0);
        const u32 blocksWidth = Json::AsUInt(Json::Get(blocks, S("width")), 0);
        const u32 blocksHeight = Json::AsUInt(Json::Get(blocks, S("height")), 0);
        CHECK(blocksWidth > 40 && blocksHeight > 24);
        auto channelsAt = [&](u32 x, u32 y, u32* red, u32* blue)
        {
            SChar command[64];
            SStr_Format(command, S("ink --at %u,%u"), x, y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, command)), S("color"));
            const SChar* hex = color && Json::IsString(color) ? Json::AsString(color) : S("#00000000");
            auto channel = [hex](u32 at)
            {
                u32 value = 0;
                for (u32 i = at; i < at + 2; i++) value = value * 16 + (u32)(hex[i] <= u'9' ? hex[i] - u'0' : (hex[i] | 0x20) - u'a' + 10);
                return value;
            };
            *red = channel(1);
            *blue = channel(5);
        };
        u32 red = 0;
        u32 blue = 0;
        channelsAt(blocksX + blocksWidth / 4, blocksY + blocksHeight / 2, &red, &blue);
        CHECK(red > 200 && blue < 60);
        channelsAt(blocksX + blocksWidth * 3 / 4, blocksY + blocksHeight / 2, &red, &blue);
        CHECK(blue > 200 && red < 60);

        const Json::Value* pill = Json::Get(Automation::Result(DO(engine, "ink pill")), S("bounds"));
        const u32 pillX = Json::AsUInt(Json::Get(pill, S("x")), 0);
        const u32 pillY = Json::AsUInt(Json::Get(pill, S("y")), 0) + Json::AsUInt(Json::Get(pill, S("height")), 0) / 2;
        const u32 pillWidth = Json::AsUInt(Json::Get(pill, S("width")), 0);
        CHECK(pillWidth > 30);
        u32 firstRed = 0;
        u32 firstBlue = 0;
        channelsAt(pillX + 1, pillY, &firstRed, &firstBlue);
        bool uniform = firstBlue > 0;
        for (u32 x = pillX + 2; uniform && x + 1 < pillX + pillWidth; x++)
        {
            channelsAt(x, pillY, &red, &blue);
            uniform = red == firstRed && blue == firstBlue;
        }
        CHECK(uniform);

        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(engine, "ink underlined_spaces")), S("bounds"))));

        const Json::Value* bar = Json::Get(Automation::Result(DO(engine, "ink two_color_underline")), S("bounds"));
        const u32 barX = Json::AsUInt(Json::Get(bar, S("x")), 0);
        const u32 barY = Json::AsUInt(Json::Get(bar, S("y")), 0);
        const u32 barWidth = Json::AsUInt(Json::Get(bar, S("width")), 0);
        CHECK(barWidth > 20);
        channelsAt(barX + barWidth / 4, barY, &red, &blue);
        CHECK(red > 200 && blue < 60);
        channelsAt(barX + barWidth * 3 / 4, barY, &red, &blue);
        CHECK(blue > 200 && red < 60);

        DO(engine, "hover fit_multi");
        CHECK(Json::IsNull(Json::Get(Automation::Result(DO(engine, "ink space_link")), S("bounds"))));
        DO(engine, "perf --reset");
        DO(engine, "hover space_link --offset 8,9");
        DO(engine, "assert space_link.hoveredLink == 7");
        const Json::Value* underline = Json::Get(Automation::Result(DO(engine, "ink space_link")), S("bounds"));
        CHECK(Json::IsObject(underline) && Json::AsUInt(Json::Get(underline, S("height")), 99) <= 3
            && Json::AsUInt(Json::Get(underline, S("width")), 0) > 10);
        DO(engine, "perf text.shaped == 0");

        Close(app);
    }

    struct RichTextViewportApp
    {
        static inline SArena* StateArena = nullptr;
        static inline UI::RichText::State* Retained = nullptr;
        static inline bool ShowStateless = true;
        static inline bool ShowRetained = false;
        static inline bool ShowPlainText = false;
        static inline bool ShowTwoLinks = false;
        static inline SChar BigDoc[4096] = {};
        static inline u32 BigDocLen = 0;
        static inline u32 MarkerStart = 0;
        static inline u32 MarkerLen = 0;

        static void InitDoc()
        {
            BigDocLen = 0;
            for (u32 line = 0; line < 120; line++)
            {
                SChar buf[40];
                if (line == 100)
                {
                    MarkerStart = BigDocLen;
                    SStr_Format(buf, S("\u2588\u2588\u2588\u2588\u2588\u2588\u2588\u2588 line %03u\n"), line);
                    MarkerLen = 8;
                }
                else
                {
                    SStr_Format(buf, S("Alpha beta gamma line %03u\n"), line);
                }
                const u32 n = SStr_Length(buf);
                memcpy(BigDoc + BigDocLen, buf, (size_t)n * sizeof(SChar));
                BigDocLen += n;
            }
            BigDoc[BigDocLen] = 0;
        }

        static void Initialize(SArena* perm, SArena*, const SChar*)
        {
            StateArena = perm;
            InitDoc();
            Retained = UI::RichText::MakeState();
            const UI::RichText::Span spans[] = {
                { .Start = 0, .Length = 5, .FontStyle = Renderer::FontStyle_Bold },
                { .Start = MarkerStart, .Length = MarkerLen, .TextColor = Color(0, 220, 40) },
            };
            UI::RichText::Set(Retained, SString_Make(perm, BigDocLen + 1, BigDoc, BigDocLen), spans, 2);
        }

        static void Shutdown()
        {
            UI::RichText::ReleaseState(Retained);
            Retained = nullptr;
        }

        static void Build()
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(8)).Gap(8));
            {
                UI::BeginContainer(S("scroll_box"),
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(100))
                        .MaxHeight(UI::SizePixels(100))
                        .Overflow(UI::Overflow::Auto));
                {
                    const SString doc = SString_Make(arena, BigDocLen + 1, BigDoc, BigDocLen);
                    const UI::RichText::Span spans[] = {
                        { .Start = 0, .Length = 5, .FontStyle = Renderer::FontStyle_Bold },
                        { .Start = MarkerStart, .Length = MarkerLen, .TextColor = Color(0, 220, 40) },
                    };
                    if (ShowStateless)
                    {
                        UI::RichText::Build(S("rt_scroll"), doc, spans, 2,
                            UI::RichText::Options{}.Width(UI::SizeFill()).Height(UI::SizeFit()));
                    }
                    if (ShowRetained && Retained)
                    {
                        UI::RichText::Build(S("rt_retained"), Retained,
                            UI::RichText::Options{}.Width(UI::SizeFill()).Height(UI::SizeFit()));
                    }
                    if (ShowPlainText)
                    {
                        UI::Text(S("txt_scroll"), doc, UI::TextOptions{}.Width(UI::SizeFill()).Height(UI::SizeFit()));
                    }
                }
                UI::EndContainer();

                if (ShowTwoLinks)
                {
                    const UI::RichText::Span linkSpans[] = { { .Start = 0, .Length = 8, .LinkId = 9u } };
                    UI::RichText::Build(S("link_a"), SString_Literal(arena, S("        ")), linkSpans, 1);
                    UI::RichText::Build(S("link_b"), SString_Literal(arena, S("        ")), linkSpans, 1);
                }
            }
            UI::EndContainer();
        }
    };

    void RichText_ViewportChanges_CullDrawsAndReuseShapes()
    {
        RichTextViewportApp::ShowStateless = true;
        RichTextViewportApp::ShowRetained = false;
        RichTextViewportApp::ShowPlainText = false;
        RichTextViewportApp::ShowTwoLinks = false;

        Session* app = OpenFor<RichTextViewportApp>({ 360, 260 });
        Automation::Engine* engine = app->Engine;

        DO(engine, "wait --frames 2");
        DO(engine, "assert rt_scroll.lineCount >= 120");

        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf text.requests == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 500");

        DO(engine, "perf --reset");
        DO(engine, "resize 240x260");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf draw.instances < 500");

        DO(engine, "resize 360x260");
        DO(engine, "wait --frames 1");
        const u64 overflowH = QueryNumber(engine, S("query scroll_box --fields scroll"), { S("scroll"), S("overflowHeight") });
        CHECK(overflowH > 1000 && overflowH != UINT64_MAX);
        {
            const u64 targetY = ((overflowH + 100) * 100) / 121;
            const u64 scrollDelta = targetY > 30 ? targetY - 30 : 0;
            SChar scrollCmd[96];
            SStr_Format(scrollCmd, S("scroll scroll_box --by 0,%llu --unit pixel --wait"), (unsigned long long)scrollDelta);
            Do(engine, scrollCmd, __LINE__);
        }
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 500");
        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 8, 8, 352, 108 }, readArena.Arena);
            u32 greenPixels = 0;
            for (u32 y = 0; y < frame.Height; y++)
            {
                const u8* row = frame.Pixels + y * frame.Stride;
                for (u32 x = 0; x < frame.Width; x++)
                {
                    if (row[x * 4 + 1] > 180 && row[x * 4 + 0] < 60 && row[x * 4 + 2] < 80) greenPixels++;
                }
            }
            CHECK(greenPixels > 20);
            SArena_EndScratch(readArena);
        }

        RichTextViewportApp::ShowStateless = false;
        RichTextViewportApp::ShowPlainText = true;
        DO(engine, "scroll scroll_box --by 0,-10000 --unit pixel --wait");
        DO(engine, "wait --frames 2");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 1");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf text.requests == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 500");

        RichTextViewportApp::ShowPlainText = false;
        RichTextViewportApp::ShowRetained = true;
        DO(engine, "wait --frames 2");
        DO(engine, "assert rt_retained.lineCount >= 120");
        DO(engine, "perf --reset");
        DO(engine, "wait --frames 2");
        DO(engine, "perf text.shaped == 0");
        DO(engine, "perf text.requests == 0");
        DO(engine, "perf draw.instances > 30");
        DO(engine, "perf draw.instances < 1000");

        UI::RichText::Set(RichTextViewportApp::Retained, SString_Literal(RichTextViewportApp::StateArena, S("Short updated text")));
        DO(engine, "wait --frames 2");
        DO(engine, "assert rt_retained.lineCount == 1");
        DO(engine, "assert rt_retained.text == 'Short updated text'");

        RichTextViewportApp::ShowRetained = false;
        RichTextViewportApp::ShowTwoLinks = true;
        DO(engine, "wait --frames 2");
        DO(engine, "perf --reset");
        DO(engine, "hover link_a --offset 8,9");
        DO(engine, "assert link_a.hoveredLink == 9");
        DO(engine, "perf text.shaped == 0");
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(engine, "ink link_a")), S("bounds"))));
        CHECK(Json::IsNull(Json::Get(Automation::Result(DO(engine, "ink link_b")), S("bounds"))));

        {
            Renderer::Target* target = Renderer::CreateTextureTarget();
            Renderer::BeginFrame(target, { 200, 200 }, 1.0f, Color{ 0, 0, 0, 255 });
            Renderer::PushClipRect({ 0, 50, 200, 100 });
            const auto& instances = Renderer::Internal::CurrentDrawList().Instances;
            const u32 before = instances.Count;
            const SArenaTemp scratch = SArena_BeginScratch();
            const SString sample = SString_Literal(scratch.Arena, S("Vertically culled line of text"));
            Renderer::DrawString(sample, { 0, 0, 200, 20 }, Color{ 255, 255, 255, 255 }, { nullptr, 14 });
            Renderer::DrawString(sample, { 0, 140, 200, 160 }, Color{ 255, 255, 255, 255 }, { nullptr, 14 });
            CHECK(instances.Count == before);
            Renderer::DrawString(sample, { 0, 60, 200, 80 }, Color{ 255, 255, 255, 255 }, { nullptr, 14 });
            CHECK(instances.Count > before);
            SArena_EndScratch(scratch);
            Renderer::PopClipRect();
            Renderer::EndFrame();
            Renderer::DestroyTarget(target);
        }

        Close(app);
    }
}
