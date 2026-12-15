#include "tests/ui/support.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/renderer/internal/text.h"
#include "loopui/platform/text/text.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UiTests
{
    static u32 BuildMinimalTrueTypeFont(const char* familyAscii, u8* out, u32 capacity, u16 glyphChar = 0x0041, u16 advanceWidth = 500)
    {
        auto put16 = [](u8* p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)(v & 0xFF); };
        auto put32 = [](u8* p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)(v & 0xFF); };
        auto checksum = [](const u8* data, u32 len) -> u32
        {
            u32 sum = 0;
            const u32 padded = (len + 3u) & ~3u;
            for (u32 i = 0; i < padded; i += 4)
            {
                u32 w = 0;
                for (u32 b = 0; b < 4; ++b) w = (w << 8) | (i + b < len ? data[i + b] : 0u);
                sum += w;
            }
            return sum;
        };

        const u32 famLen = (u32)strlen(familyAscii);

        u8 os2[96] = {};
        put16(os2 + 0, 3);
        put16(os2 + 2, advanceWidth);
        put16(os2 + 4, 400);
        put16(os2 + 6, 5);
        put16(os2 + 62, 0x0040);
        put16(os2 + 64, 0x0020);
        put16(os2 + 66, glyphChar);
        put16(os2 + 68, 800);
        put16(os2 + 70, (u16)(i16)-200);
        put16(os2 + 74, 800);
        put16(os2 + 76, 200);
        put32(os2 + 78, 1);
        put16(os2 + 86, 500);
        put16(os2 + 88, 700);
        put16(os2 + 92, 0x0020);
        put16(os2 + 94, 1);

        u8 cmap[52] = {};
        put16(cmap + 0, 0);
        put16(cmap + 2, 1);
        put16(cmap + 4, 3);
        put16(cmap + 6, 1);
        put32(cmap + 8, 12);
        u8* sub = cmap + 12;
        put16(sub + 0, 4);
        put16(sub + 2, 40);
        put16(sub + 4, 0);
        put16(sub + 6, 6);
        put16(sub + 8, 4);
        put16(sub + 10, 1);
        put16(sub + 12, 2);
        put16(sub + 14, 0x0020); put16(sub + 16, glyphChar); put16(sub + 18, 0xFFFF);
        put16(sub + 20, 0);
        put16(sub + 22, 0x0020); put16(sub + 24, glyphChar); put16(sub + 26, 0xFFFF);
        put16(sub + 28, (u16)(i16)(1 - 0x0020));
        put16(sub + 30, (u16)(i16)(1 - (i32)glyphChar));
        put16(sub + 32, 1);

        u8 glyf[4] = {};

        u8 head[54] = {};
        put32(head + 0, 0x00010000);
        put32(head + 4, 0x00010000);
        put32(head + 12, 0x5F0F3CF5);
        put16(head + 16, 0x000B);
        put16(head + 18, 1000);
        put16(head + 40, advanceWidth);
        put16(head + 42, 800);
        put16(head + 46, 8);
        put16(head + 48, 2);
        put16(head + 50, 0);

        u8 hhea[36] = {};
        put32(hhea + 0, 0x00010000);
        put16(hhea + 4, 800);
        put16(hhea + 6, (u16)(i16)-200);
        put16(hhea + 10, advanceWidth);
        put16(hhea + 34, 2);

        u8 hmtx[8] = {};
        put16(hmtx + 0, advanceWidth);
        put16(hmtx + 4, advanceWidth);

        u8 loca[6] = {};

        u8 maxp[32] = {};
        put32(maxp + 0, 0x00010000);
        put16(maxp + 4, 2);
        put16(maxp + 14, 2);

        u8 nameBuf[512] = {};
        const char* subFam = "Regular";
        const u32 subLen = 7;
        const u16 recCount = 8;
        const u16 strOffset = (u16)(6 + recCount * 12);
        put16(nameBuf + 0, 0);
        put16(nameBuf + 2, recCount);
        put16(nameBuf + 4, strOffset);
        u32 strPos = 0;
        const u16 famMacOff = (u16)strPos;
        memcpy(nameBuf + strOffset + strPos, familyAscii, famLen); strPos += famLen;
        const u16 subMacOff = (u16)strPos;
        memcpy(nameBuf + strOffset + strPos, subFam, subLen); strPos += subLen;
        const u16 famWinOff = (u16)strPos;
        for (u32 i = 0; i < famLen; ++i) { nameBuf[strOffset + strPos++] = 0; nameBuf[strOffset + strPos++] = (u8)familyAscii[i]; }
        const u16 subWinOff = (u16)strPos;
        for (u32 i = 0; i < subLen; ++i) { nameBuf[strOffset + strPos++] = 0; nameBuf[strOffset + strPos++] = (u8)subFam[i]; }
        struct NameRec { u16 plat, enc, lang, id, len, off; };
        const NameRec recs[8] = {
            { 1, 0, 0,      1, (u16)famLen,       famMacOff },
            { 1, 0, 0,      2, (u16)subLen,       subMacOff },
            { 1, 0, 0,      4, (u16)famLen,       famMacOff },
            { 1, 0, 0,      6, (u16)famLen,       famMacOff },
            { 3, 1, 0x0409, 1, (u16)(famLen * 2), famWinOff },
            { 3, 1, 0x0409, 2, (u16)(subLen * 2), subWinOff },
            { 3, 1, 0x0409, 4, (u16)(famLen * 2), famWinOff },
            { 3, 1, 0x0409, 6, (u16)(famLen * 2), famWinOff },
        };
        for (u32 i = 0; i < 8; ++i)
        {
            u8* r = nameBuf + 6 + i * 12;
            put16(r + 0, recs[i].plat); put16(r + 2, recs[i].enc); put16(r + 4, recs[i].lang);
            put16(r + 6, recs[i].id);   put16(r + 8, recs[i].len); put16(r + 10, recs[i].off);
        }
        const u32 nameLen = strOffset + strPos;

        u8 post[32] = {};
        put32(post + 0, 0x00030000);

        struct Table { const char tag[4]; const u8* data; u32 len; };
        const Table tables[10] = {
            { { 'O', 'S', '/', '2' }, os2, sizeof(os2) },
            { { 'c', 'm', 'a', 'p' }, cmap, sizeof(cmap) },
            { { 'g', 'l', 'y', 'f' }, glyf, sizeof(glyf) },
            { { 'h', 'e', 'a', 'd' }, head, sizeof(head) },
            { { 'h', 'h', 'e', 'a' }, hhea, sizeof(hhea) },
            { { 'h', 'm', 't', 'x' }, hmtx, sizeof(hmtx) },
            { { 'l', 'o', 'c', 'a' }, loca, sizeof(loca) },
            { { 'm', 'a', 'x', 'p' }, maxp, sizeof(maxp) },
            { { 'n', 'a', 'm', 'e' }, nameBuf, nameLen },
            { { 'p', 'o', 's', 't' }, post, sizeof(post) },
        };

        const u32 headerBytes = 12 + 10 * 16;
        u32 total = headerBytes;
        for (u32 i = 0; i < 10; ++i) total += (tables[i].len + 3u) & ~3u;
        if (total > capacity) return 0;

        memset(out, 0, total);
        put32(out + 0, 0x00010000);
        put16(out + 4, 10);
        put16(out + 6, 128);
        put16(out + 8, 3);
        put16(out + 10, 32);

        u32 offset = headerBytes;
        u32 headOffset = 0;
        for (u32 i = 0; i < 10; ++i)
        {
            u8* dir = out + 12 + i * 16;
            memcpy(dir, tables[i].tag, 4);
            put32(dir + 4, checksum(tables[i].data, tables[i].len));
            put32(dir + 8, offset);
            put32(dir + 12, tables[i].len);
            if (memcmp(tables[i].tag, "head", 4) == 0) headOffset = offset;
            memcpy(out + offset, tables[i].data, tables[i].len);
            offset += (tables[i].len + 3u) & ~3u;
        }
        put32(out + headOffset + 8, 0xB1B0AFBAu - checksum(out, total));
        return total;
    }

    struct FontRegistrationApp
    {
        static constexpr u32 c_internCount = 48;
        static inline u32 Phase = 0;
        static inline Font::Family Interned[c_internCount] = {};
        static inline UI::TextCore::State* TextState = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Phase = 0;
            TextState = UI::TextCore::MakeState();
            UI::TextCore::SetText(TextState, S("Font cache invalidation check"), 29);
        }

        static void Shutdown()
        {
            UI::TextCore::ReleaseState(TextState);
            TextState = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Text(S("sample"), SString_Literal(frame, S("Sample")));
            UI::EndContainer();

            if (Phase == 0)
            {
                for (u32 i = 0; i < c_internCount; ++i)
                {
                    SChar name[32];
                    SStr_Format(name, S("InternedFamily_%02u"), i);
                    Interned[i] = Font::FamilyOf(name);
                }
                Phase = 1;
            }
            else if (Phase == 1)
            {
                for (u32 i = 0; i < c_internCount; ++i)
                {
                    SChar expected[32];
                    SStr_Format(expected, S("InternedFamily_%02u"), i);
                    CHECK(Interned[i] == Font::FamilyOf(expected));
                    CHECK(SStr_Compare(Font::GetName(Interned[i]), expected) == 0);
                }

                const UI::TextCore::Layout* before = UI::TextCore::ResolveLayout(TextState, frame, 200.0f, { nullptr, 14 });
                CHECK(before && UI::TextCore::GetLayout(TextState) == before);
                const Renderer::FontSpec originalDefault = Renderer::Text::ResolveFont({});
                Renderer::SetDefaultFont(Font::Monospace, originalDefault.Size);
                CHECK(UI::TextCore::GetLayout(TextState) == nullptr);
                Renderer::SetDefaultFont(originalDefault.Family, originalDefault.Size);
                Phase = 2;
            }
        }
    };

    void Fonts_Registration_InvalidatesMetricsAndUpdatesFamilies()
    {
        Session* app = OpenFor<FontRegistrationApp>({ 640, 480 });
        DO(app->Engine, "wait --frames 3");
        CHECK(FontRegistrationApp::Phase == 2);

        constexpr u32 c_fontCount = 12;
        u8 ttf[2048] = {};
        for (u32 i = 0; i < c_fontCount; ++i)
        {
            char familyAscii[32];
            snprintf(familyAscii, sizeof(familyAscii), "LoopUICustom%02u", i);
            const u32 size = BuildMinimalTrueTypeFont(familyAscii, ttf, (u32)sizeof(ttf));
            CHECK(size > 0);
            const u32 genBefore = Renderer::GetFontMetricsGeneration();
            const bool registered = Renderer::RegisterFontData(ttf, size);
            CHECK(registered);
            CHECK(Renderer::GetFontMetricsGeneration() != genBefore);
        }

        const Renderer::Typography::FontFamily* families = nullptr;
        const u32 familyCount = Renderer::Typography::GetInstalledFamilies(&families);
        CHECK(families != nullptr && familyCount >= c_fontCount);
        for (u32 i = 1; i < familyCount; ++i)
        {
            CHECK(SStr_CompareIgnoreCaseAscii(families[i - 1].Name, families[i].Name) < 0);
        }
        for (u32 i = 0; i < c_fontCount; ++i)
        {
            SChar expected[32];
            SStr_Format(expected, S("LoopUICustom%02u"), i);
            bool found = false;
            for (u32 j = 0; j < familyCount; ++j)
            {
                if (SStr_CompareIgnoreCaseAscii(families[j].Name, expected) == 0)
                {
                    found = true;
                    break;
                }
            }
            CHECK(found);
        }

        Close(app);
    }

    struct FontDecorationFallbackApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState();
            UI::TextEditor::SetText(Editor, S("Diagnostic"), 10);
        }

        static void Shutdown()
        {
            if (Editor) UI::TextEditor::ReleaseState(Editor);
            Editor = nullptr;
        }

        static void Highlights(void*, const UI::TextVisibleRange&, UI::TextHighlightSink* sink)
        {
            UI::TextHighlight h = {};
            h.Start = 0;
            h.Length = 10;
            h.Decorations = Renderer::TextDecoration_WavyUnderline;
            h.DecorationColor = Color::Rgb(0xFF0000);
            h.DecorationThickness = 2.0f;
            sink->Add(h);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Column().AlignItems(UI::AlignItems::Start).Gap(8).Padding(12)
                    .BackgroundColor(Color::Rgb(0xFFFFFF)).Width(UI::SizeFill()).Height(UI::SizeFill()));

            const Color black = Color::Rgb(0x000000);
            const Color red = Color::Rgb(0xFF0000);
            const Color blue = Color::Rgb(0x0000FF);

            UI::Text(S("deco_default"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_red"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().DecorationColor(red).TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_thick1"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().DecorationColor(red).DecorationThickness(1.0f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_thick4"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).Underline().DecorationColor(red).DecorationThickness(4.0f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_wavy_red"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).WavyUnderline().DecorationColor(red).DecorationThickness(2.5f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_wavy_sub1"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).WavyUnderline().DecorationColor(red).DecorationThickness(0.4f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_wavy_1"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(black).WavyUnderline().DecorationColor(red).DecorationThickness(1.0f)
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::Text(S("deco_transparent_text"), SString_Literal(frame, S("Underline")),
                UI::TextOptions{}.FontSize(18).FontColor(Color::Rgba(0x00000000)).Underline().DecorationColor(red)
                    .TextWrap(UI::TextWrap::NoWrap));

            const UI::RichText::Span richSpans[] = {
                { .Start = 0, .Length = 4, .DecorationColor = red, .DecorationThickness = 1.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
                { .Start = 5, .Length = 4, .DecorationColor = blue, .DecorationThickness = 4.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
            };
            UI::RichText::Build(S("deco_rich"), SString_Literal(frame, S("Left Blue")), richSpans, 2,
                UI::RichText::Options{}.FontSize(18).FontColor(black).TextWrap(UI::TextWrap::NoWrap));

            UI::BeginContainer(S("ed_inherit"), UI::ElementOptions{}.LineHeightPixels(32.0f).LetterSpacing(2.0f).TabWidth(6));
            UI::TextEditor::Build(S("deco_editor"), Editor,
                UI::TextEditor::Options{}.FontSize(18).FontColor(black).Highlights(Highlights)
                    .Width(UI::SizePixels(220)).Height(UI::SizePixels(48)));
            UI::EndContainer();

            const UI::RichText::Span tightSpans[] = {
                { .Start = 0, .Length = 4, .FontWeight = Renderer::FontWeight::Bold },
            };
            UI::RichText::Build(S("rt_tight_lh"), SString_Literal(frame, S("Line1\nLine2")), tightSpans, 1,
                UI::RichText::Options{}.FontSize(18).FontColor(black).LineHeightPixels(14.0f));

            const UI::RichText::Span resetLsSpans[] = {
                { .Start = 0, .Length = 4, .LetterSpacing = 0.0f },
            };
            UI::RichText::Build(S("rt_ls_plain"), SString_Literal(frame, S("ABCD")), nullptr, 0,
                UI::RichText::Options{}.FontSize(16).FontColor(black).TextWrap(UI::TextWrap::NoWrap));
            UI::RichText::Build(S("rt_ls_reset"), SString_Literal(frame, S("ABCD")), resetLsSpans, 1,
                UI::RichText::Options{}.FontSize(16).FontColor(black).LetterSpacing(8.0f).TextWrap(UI::TextWrap::NoWrap));

            static const Font::Family smcpFamily = Font::FamilyOf(S("Calibri, Baskerville, Palatino, system-ui"));
            const UI::RichText::Span resetFeatSpans[] = {
                { .Start = 0, .Length = 5, .FontFeatures = Renderer::FontFeature_None },
            };
            UI::RichText::Build(S("rt_feat_reset"), SString_Literal(frame, S("Hello")), resetFeatSpans, 1,
                UI::RichText::Options{}.FontFamily(smcpFamily).FontSize(22).FontColor(black).SmallCaps()
                    .TextWrap(UI::TextWrap::NoWrap));
            UI::RichText::Build(S("rt_feat_plain"), SString_Literal(frame, S("Hello")), nullptr, 0,
                UI::RichText::Options{}.FontFamily(smcpFamily).FontSize(22).FontColor(black).TextWrap(UI::TextWrap::NoWrap));
            UI::RichText::Build(S("rt_feat_on"), SString_Literal(frame, S("Hello")), nullptr, 0,
                UI::RichText::Options{}.FontFamily(smcpFamily).FontSize(22).FontColor(black).SmallCaps()
                    .TextWrap(UI::TextWrap::NoWrap));

            UI::EndContainer();
        }
    };

    void Fonts_FallbackChains_ResolveGlyphsAndSpanDecorations()
    {
        {
            CHECK(Renderer::SanitizeDecorationThickness(0.0f) == 0.0f);
            CHECK(Renderer::SanitizeDecorationThickness(-2.0f) == 0.0f);
            CHECK(Renderer::SanitizeDecorationThickness(0.1f) == 0.25f);
            CHECK(Renderer::SanitizeDecorationThickness(99.0f) == 32.0f);
            CHECK(Renderer::SanitizeDecorationThickness(3.0f) == 3.0f);

            const SChar* request = S("  'Custom Font' , , \"Consolas\" , serif  ");
            const Font::Family chain = Font::FamilyOf(request);
            CHECK(SStr_Compare(Font::GetName(chain), request) == 0);
            const auto names = Font::GetNames(chain);
            CHECK(names.Count == 3);
            CHECK(SStr_Compare(names.Data[0], S("Custom Font")) == 0);
            CHECK(SStr_Compare(names.Data[1], S("Consolas")) == 0);
            CHECK(SStr_Compare(names.Data[2], Renderer::Typography::FamilyName(Renderer::Typography::FontRole::Serif)) == 0);
            CHECK(Font::GetNames(Font::FamilyOf(request)).Data == names.Data);

            const auto sans = Font::GetNames(Font::FamilyOf(S("sans-serif")));
            const auto system = Font::GetNames(Font::SystemUI);
            CHECK(sans.Count == 1 && system.Count == 1 && SStr_Compare(sans.Data[0], system.Data[0]) == 0);
            CHECK(Font::FamilyOf(S("monospace")) == Font::Monospace);

            const SChar* longChainA = S(
                "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
                "MissingFamilyNameFive, MissingFamilyNameSix, FontAlpha");
            const SChar* longChainB = S(
                "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
                "MissingFamilyNameFive, MissingFamilyNameSix, FontBeta");
            const Font::Family a = Font::FamilyOf(longChainA);
            CHECK(a == Font::FamilyOf(longChainA));
            CHECK(a != Font::FamilyOf(longChainB));
            CHECK(SStr_Compare(Font::GetName(a), longChainA) == 0);
            const auto longNames = Font::GetNames(a);
            CHECK(longNames.Count == 7 && SStr_Compare(longNames.Data[6], S("FontAlpha")) == 0);

            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput spans[] = {
                { .Start = 0, .Length = 4, .DecorationColor = Color::Rgb(0xFF0000), .DecorationThickness = 1.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
                { .Start = 4, .Length = 4, .DecorationColor = Color::Rgb(0xFF0000), .DecorationThickness = 4.0f,
                  .Decorations = Renderer::TextDecoration_Underline },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 8, { nullptr, 14 }, {}, spans, 2, false, &flat);
            CHECK(flat.PaintCount == 2);
            CHECK(flat.Paints[0].DecorationThickness == 1.0f);
            CHECK(flat.Paints[1].DecorationThickness == 4.0f);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<FontDecorationFallbackApp>({ 480, 760 });
        DO(app->Engine, "wait --frames 2");

        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            auto countColor = [&](const SChar* id, bool redChannel) -> u32
            {
                const u64 x = QueryBorderDim(app->Engine, id, S("x")), y = QueryBorderDim(app->Engine, id, S("y"));
                const u64 w = QueryBorderDim(app->Engine, id, S("width")), h = QueryBorderDim(app->Engine, id, S("height"));
                u32 count = 0;
                for (u64 dy = 0; dy < h; ++dy)
                {
                    const byte* row = frame.Pixels + (y + dy) * frame.Stride + x * 4;
                    for (u64 dx = 0; dx < w; ++dx)
                    {
                        const byte b = row[dx * 4 + 0];
                        const byte g = row[dx * 4 + 1];
                        const byte r = row[dx * 4 + 2];
                        if (redChannel ? (r > 180 && g < 80 && b < 80) : (b > 180 && r < 80 && g < 80)) count++;
                    }
                }
                return count;
            };

            CHECK(countColor(S("deco_default"), true) == 0);
            CHECK(countColor(S("deco_red"), true) > 20);
            const u32 thinRed = countColor(S("deco_thick1"), true);
            const u32 thickRed = countColor(S("deco_thick4"), true);
            CHECK(thinRed > 20);
            CHECK(thickRed > thinRed * 2);
            CHECK(countColor(S("deco_wavy_red"), true) > 20);
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_wavy_sub1"), S("deco_wavy_1")));
            CHECK(countColor(S("deco_transparent_text"), true) > 20);
            CHECK(countColor(S("deco_rich"), true) > 10);
            CHECK(countColor(S("deco_rich"), false) > 40);
            CHECK(countColor(S("deco_editor"), true) > 20);
            CHECK(UI::TextEditor::Viewport(FontDecorationFallbackApp::Editor).LineHeight == 32.0f);

            CHECK(QueryBorderDim(app->Engine, S("rt_tight_lh"), S("height")) == 28);
            CHECK(QueryBorderDim(app->Engine, S("rt_ls_reset"), S("width")) == QueryBorderDim(app->Engine, S("rt_ls_plain"), S("width")));
            CHECK(FrameBoxesEqual(app->Engine, frame, S("rt_feat_reset"), S("rt_feat_plain")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("rt_feat_reset"), S("rt_feat_on")));
            SArena_EndScratch(pixels);
        }

        {
            const SChar* monoName = Renderer::Typography::FamilyName(Renderer::Typography::FontRole::Monospace);
            const SChar* serifName = Renderer::Typography::FamilyName(Renderer::Typography::FontRole::Serif);
            SChar monoChain[128] = {};
            SStr_Format(monoChain, S("NonExistentFontXYZ, %s, monospace"), monoName);
            const Size16 directMono = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(monoName), 16 });
            const Size16 chainMono = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(monoChain), 16 });
            CHECK(chainMono.Width == directMono.Width && chainMono.Height == directMono.Height);

            const Size16 directSerif = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(serifName), 16 });
            const Size16 genericSerif = Renderer::MeasureString(S("Hello 0123"), 10, { Font::Serif, 16 });
            const Size16 quotedSerif = Renderer::MeasureString(S("Hello 0123"), 10, { Font::FamilyOf(S(" 'MissingOne' , \"serif\" ")), 16 });
            CHECK(genericSerif.Width == directSerif.Width && genericSerif.Height == directSerif.Height);
            CHECK(quotedSerif.Width == directSerif.Width && quotedSerif.Height == directSerif.Height);

            u8 ttfA[2048] = {}, ttfB[2048] = {}, ttfC[2048] = {}, ttfD[2048] = {};
            const u32 sizeA = BuildMinimalTrueTypeFont("LoopUIFallbackA", ttfA, (u32)sizeof(ttfA), 0x0041, 400);
            const u32 sizeB = BuildMinimalTrueTypeFont("LoopUIFallbackB", ttfB, (u32)sizeof(ttfB), 0x0042, 1200);
            const u32 sizeC = BuildMinimalTrueTypeFont("LoopUIFallbackC", ttfC, (u32)sizeof(ttfC), 0x0043, 500);
            const u32 sizeD = BuildMinimalTrueTypeFont("LoopUIFallbackD", ttfD, (u32)sizeof(ttfD), 0x0044, 1500);
            CHECK(sizeA > 0 && sizeB > 0 && sizeC > 0 && sizeD > 0);
            CHECK(Renderer::RegisterFontData(ttfA, sizeA));
            CHECK(Renderer::RegisterFontData(ttfB, sizeB));
            CHECK(Renderer::RegisterFontData(ttfC, sizeC));
            CHECK(Renderer::RegisterFontData(ttfD, sizeD));

            const Font::Family chainAB = Font::FamilyOf(S("LoopUIFallbackA, LoopUIFallbackB"));
            const Font::Family singleC = Font::FamilyOf(S("LoopUIFallbackC"));
            const Size16 wChain = Renderer::MeasureString(S("AB"), 2, { chainAB, 20 });
            const Size16 wSingle = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(S("LoopUIFallbackA")), 20 });
            const Size16 wSkipped = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(S("MissingXYZ, LoopUIFallbackA, LoopUIFallbackB")), 20 });
            const Size16 wQuoted = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(S(" 'LoopUIFallbackA' , \"LoopUIFallbackB\" ")), 20 });
            const SChar* longChain = S(
                "MissingFamilyNameOne, MissingFamilyNameTwo, MissingFamilyNameThree, MissingFamilyNameFour, "
                "MissingFamilyNameFive, LoopUIFallbackA, LoopUIFallbackB");
            const Size16 wLong = Renderer::MeasureString(S("AB"), 2, { Font::FamilyOf(longChain), 20 });
            CHECK(wChain.Width == 32);
            CHECK(wSingle.Width < wChain.Width);
            CHECK(wSkipped.Width == wChain.Width);
            CHECK(wQuoted.Width == wChain.Width);
            CHECK(wLong.Width == wChain.Width);

            const SArenaTemp scratch = SArena_BeginScratch();
            {
                const Renderer::Text::StyleSpan spans[] = {
                    { 2, 2, { Font::FamilyOf(S("LoopUIFallbackC, LoopUIFallbackD")), 20 } },
                };
                Renderer::Text::ShapedText shaped = {};
                const Renderer::Text::ShapeRequest req = { S("ABCD"), 4, { chainAB, 20 }, spans, 1 };
                CHECK(Renderer::Text::Shape(req, scratch.Arena, &shaped));
                CHECK((i32)lroundf(shaped.Width) == 72);
                Renderer::Text::Release(&shaped);
            }
            {
                const Renderer::Text::StyleSpan spans[] = {
                    { 2, 2, { chainAB, 20 } },
                };
                Renderer::Text::ShapedText shaped = {};
                const Renderer::Text::ShapeRequest req = { S("CBAB"), 4, { singleC, 20 }, spans, 1 };
                CHECK(Renderer::Text::Shape(req, scratch.Arena, &shaped));

                Renderer::Text::ShapedText baseCB = {};
                const Renderer::Text::ShapeRequest baseReq = { S("CB"), 2, { singleC, 20 } };
                CHECK(Renderer::Text::Shape(baseReq, scratch.Arena, &baseCB));
                CHECK(fabsf(shaped.Width - (baseCB.Width + 32.0f)) < 0.5f);
                CHECK(shaped.Width < 60.0f);
                Renderer::Text::Release(&baseCB);
                Renderer::Text::Release(&shaped);
            }
            SArena_EndScratch(scratch);
        }

        Close(app);
    }
}
