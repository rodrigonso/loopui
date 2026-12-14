#include "tests/ui/support.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/platform/text/text.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/card.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UiTests
{
    struct TextLabelOptionsApp
    {
        static inline bool Selectable = false;
        static inline u32 Clicks = 0;

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Example"));
            const TextOptions part = TextOptions{}.Selectable().FontSize(17);
            BeginContainer(S("parts"), ElementOptions{}.Column().Gap(6));
            Card::BuildHeader(S("card"), label, {}, Card::HeaderOptions{}.Title(part));
            Checkbox::Build(S("check"), false, label, Checkbox::Options{}.Label(part));
            Toggle::Build(S("toggle"), false, label, Toggle::Options{}.Label(part));
            Button::Build(S("snap"), label, Button::Options{}.Label(TextOptions{}.PixelSnapping(false)));
            Button::Build(S("padded"), label, Button::Options{}.Label(TextOptions(part).Padding(Padding(2))));
            const TextOptions overrideLabel = TextOptions(part).FontFamily(Font::Monospace).Selectable(Selectable);
            if (Button::Build(S("button"), label, Button::Options{}.FontSize(21).Bold().Label(overrideLabel)).Activated()) ++Clicks;
            Button::Build(S("explicit_font"), label, Button::Options{}.FontFamily(Font::Monospace).FontSize(17).Bold());
            EndContainer();
        }
    };

    void Text_LabelOverrides_PreserveInlineAndSelectableBehavior()
    {
        const auto defaults = UI::ElementOptions{}.KeyboardActivatable().PixelSnapping(true).Opacity(1.0f);
        const auto part = UI::ElementOptions{}.KeyboardFocusable(false).PixelSnapping(false).Opacity(0.0f).WithDefaults(defaults);
        CHECK(part.Style.PixelSnapping.Set && !part.Style.PixelSnapping.Value);
        CHECK(part.Style.Opacity.Set && part.Style.Opacity.Value == 0.0f);
        CHECK(part.Behavior.KeyboardActivatable.Set && !part.Behavior.KeyboardActivatable.Value);
        CHECK(UI::ElementOptions{}.KeyboardFocusable(false).KeyboardActivatable().WithDefaults(defaults).Behavior.KeyboardActivatable.Or(false));

        TextLabelOptionsApp::Clicks = 0;
        TextLabelOptionsApp::Selectable = false;
        Session* app = OpenFor<TextLabelOptionsApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        DO(engine, "assert --path parts/card/__title .data.selectable == true");
        DO(engine, "assert --path parts/check/__label .data.selectable == true");
        DO(engine, "assert --path parts/toggle/__label .data.selectable == true");
        DO(engine, "assert --path parts/padded/__label .data.selectable == true");
        const auto* parts = UI::FindChild(UI::GetRootElement(), S("parts"));
        const auto* snap = UI::FindChild(UI::FindChild(parts, S("snap")), S("__label"));
        CHECK(snap && snap->Style.PixelSnapping == 1);

        const auto* button = UI::FindChild(parts, S("button"));
        CHECK(button && !UI::FirstChildOf(button));
        CHECK(RenderedBoxesEqual(app, S("button"), S("explicit_font")));
        DO(engine, "click button --wait");
        CHECK(TextLabelOptionsApp::Clicks == 1);
        TextLabelOptionsApp::Selectable = true;
        DO(engine, "wait --frames 2");
        DO(engine, "assert --path parts/button/__label .data.selectable == true");
        DO(engine, "assert --path parts/button/__label .fontSize == 17");
        DO(engine, "assert --path parts/button/__label .data.fontFamily == monospace");
        DO(engine, "assert --path parts/button/__label .data.style contains bold");
        DO(engine, "click --path parts/button/__label --wait");
        DO(engine, "key --action edit.selectAll");
        DO(engine, "assert --path parts/button/__label .data.selectionEnd == 7");
        CHECK(TextLabelOptionsApp::Clicks == 1);
        TextLabelOptionsApp::Selectable = false;
        DO(engine, "wait --frames 2");
        CHECK(QueryCount(engine, S("query __label --in button")) == 0);
        Close(app);
    }

    struct TextInheritanceApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                UI::BeginContainer(S("styled"), UI::ElementOptions{}.FontColor(Color(0xFF0000)).FontSize(20).Bold().TextWrap(UI::TextWrap::NoWrap));
                UI::Text(S("plain"), SString_Literal(frame, S("Plain")));
                UI::Text(S("own"), SString_Literal(frame, S("Own")), UI::TextOptions{}.FontColor(Color(0x0000FF)).FontSize(12));
                UI::Text(S("underlined"), SString_Literal(frame, S("Underlined")), UI::TextOptions{}.Underline());
                UI::BeginContainer(S("inner"), UI::ElementOptions{}.FontSize(16));
                UI::Text(S("nested"), SString_Literal(frame, S("Nested")));
                UI::EndContainer();
                UI::Icon(S("glyph"), Icons::Icon(Icons::Id::Save));
                UI::Badge::Build(S("badge"), SString_Literal(frame, S("Badge")));
                UI::Card::Begin(S("card"), UI::Card::Options{}.FontColor(Color(0x00FF00)));
                UI::Text(S("in_card"), SString_Literal(frame, S("In card")));
                UI::Card::End();
                UI::EndContainer();

                UI::Text(S("outside"), SString_Literal(frame, S("Outside")));
            }
            UI::EndContainer();
        }
    };

    void Text_InheritedStyle_RespectsLocalOverrides()
    {
        Session* app = OpenFor<TextInheritanceApp>({ 640, 600 });
        DO(app->Engine, "wait --frames 2");

        DO(app->Engine, "assert plain.color == #ff0000ff");
        DO(app->Engine, "assert plain.fontSize == 20");
        DO(app->Engine, "assert plain.data.style contains bold");
        DO(app->Engine, "assert plain.wrap == false");

        DO(app->Engine, "assert own.color == #0000ffff");
        DO(app->Engine, "assert own.fontSize == 12");
        DO(app->Engine, "assert own.data.style contains bold");

        DO(app->Engine, "assert underlined.data.style contains bold");
        DO(app->Engine, "assert underlined.data.style contains underline");

        {
            const Renderer::FontSpec a = { nullptr, 14, Renderer::FontStyle_Bold };
            const Renderer::FontSpec b = { Font::FamilyOf(S("")), 14, (u8)(Renderer::FontStyle_Bold | 0xF0) };
            const Renderer::FontSpec c = { nullptr, 14, Renderer::FontStyle_Italic };
            CHECK(a == b);
            CHECK(Renderer::Text::HashFontSpec(a) == Renderer::Text::HashFontSpec(b));
            CHECK(a != c);
        }

        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput inputs[] = {
                { .Start = 0, .Length = 4, .Decorations = Renderer::TextDecoration_Underline },
                { .Start = 5, .Length = 4, .FontStyle = Renderer::FontStyle_Italic },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 10, { nullptr, 0, Renderer::FontStyle_Bold }, {}, inputs, 2, true, &flat);
            CHECK(flat.StyleCount == 1);
            CHECK(flat.Styles[0].Start == 5 && flat.Styles[0].Length == 4);
            CHECK(flat.Styles[0].Font.Style == Renderer::FontStyle_Italic);
            CHECK(flat.PaintCount == 1);
            CHECK(flat.Paints[0].Start == 0 && flat.Paints[0].Length == 4);
            CHECK(flat.Paints[0].Decorations.Set && flat.Paints[0].Decorations.Value == Renderer::TextDecoration_Underline);

            const UI::TextCore::SpanInput boldOnItalic[] = {
                { .Start = 0, .Length = 4, .FontStyle = Renderer::FontStyle_Bold },
                { .Start = 4, .Length = 4, .FontStyle = Renderer::FontStyle_None },
            };
            UI::TextCore::FlattenedSpans flat2 = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 8, { nullptr, 0, Renderer::FontStyle_Italic, Renderer::FontWeight::Bold }, {},
                boldOnItalic, 2, true, &flat2);
            CHECK(flat2.StyleCount == 1);
            CHECK(flat2.Styles[0].Start == 4 && flat2.Styles[0].Length == 4);
            CHECK(flat2.Styles[0].Font.Style == Renderer::FontStyle_None);
            CHECK(flat2.Styles[0].Font.Weight == Renderer::FontWeight::Regular);

            UI::TextCore::FlattenedSpans flat3 = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 4, { nullptr, 0, Renderer::FontStyle_Italic }, {}, boldOnItalic, 1, true, &flat3);
            CHECK(flat3.StyleCount == 1);
            CHECK(flat3.Styles[0].Font.Style == Renderer::FontStyle_Italic);
            CHECK(flat3.Styles[0].Font.Weight == Renderer::FontWeight::Bold);
            SArena_EndScratch(scratch);

            const UI::ElementOptions parent = UI::ElementOptions{}.TabularNums().FontWeight(Renderer::FontWeight::Light).Italic();
            const UI::ElementText merged1 = UI::TextOptions{}.SmallCaps().Text.WithDefaults(parent.Text);
            CHECK(merged1.ResolvedFontFeatures() == (Renderer::FontFeature_TabularNums | Renderer::FontFeature_SmallCaps));
            const UI::ElementText merged2 = UI::TextOptions{}.TabularNums(false).Text.WithDefaults(parent.Text);
            CHECK(merged2.ResolvedFontFeatures() == Renderer::FontFeature_None);
            const UI::ElementText merged3 = UI::TextOptions{}.FontFeatures(Renderer::FontFeature_None).Text.WithDefaults(parent.Text);
            CHECK(merged3.ResolvedFontFeatures() == Renderer::FontFeature_None);
            const Renderer::FontSpec boldChild = UI::TextOptions{}.FontStyle(Renderer::FontStyle_Bold).Text.WithDefaults(parent.Text).ToFontSpec(14);
            CHECK(boldChild.Weight == Renderer::FontWeight::Bold && boldChild.IsItalic());
        }

        DO(app->Engine, "assert nested.fontSize == 16");
        DO(app->Engine, "assert nested.color == #ff0000ff");

        DO(app->Engine, "assert glyph.color == #ff0000ff");
        DO(app->Engine, "assert glyph.fontSize == 20");

        DO(app->Engine, "assert in_card.color == #00ff00ff");
        DO(app->Engine, "assert in_card.fontSize == 20");

        const u64 themeSize = QueryNumber(app->Engine, S("query outside --fields data.fontSize"), { S("data"), S("fontSize") });
        CHECK(themeSize != UINT64_MAX && themeSize != 20);
        FAILS(app->Engine, "assert outside.color == #ff0000ff", "assertion_failed");
        CHECK(QueryNumber(app->Engine, S("query --path root/styled/badge/__label --fields data.fontSize"), { S("data"), S("fontSize") }) != 20);
        FAILS(app->Engine, "assert --path root/styled/badge/__label .color == #ff0000ff", "assertion_failed");
        Close(app);
    }

    struct FontWeightComparisonApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color(0xFFFFFF)).Padding(UI::Padding(8)).Gap(4));
            {
                UI::BeginContainer(S("bold_scope"), UI::ElementOptions{}.Bold());
                UI::Text(S("bold_italic"), SString_Literal(frame, S("Bold italic")), UI::TextOptions{}.Italic());
                UI::Text(S("light_override"), SString_Literal(frame, S("Light")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Light));
                UI::Text(S("regular_override"), SString_Literal(frame, S("Regular")), UI::TextOptions{}.Bold(false));
                UI::Text(S("numeric_weight"), SString_Literal(frame, S("Numeric")), UI::TextOptions{}.FontWeight(550));
                UI::EndContainer();

                UI::BeginContainer(S("semibold_scope"), UI::ElementOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
                UI::Text(S("inherited_semibold"), SString_Literal(frame, S("SemiBold")));
                UI::EndContainer();

                const SString sample = SString_Literal(frame, S("HHHMMM"));
                const auto sampleOpts = [](Renderer::FontWeight w)
                {
                    return UI::TextOptions{}
                        .Width(UI::SizePixels(220))
                        .Height(UI::SizePixels(40))
                        .FontSize(24)
                        .FontColor(Color(0x000000))
                        .FontWeight(w);
                };
                UI::Text(S("w_light"), sample, sampleOpts(Renderer::FontWeight::Light));
                UI::Text(S("w_regular"), sample, sampleOpts(Renderer::FontWeight::Regular));
                UI::Text(S("w_semibold"), sample, sampleOpts(Renderer::FontWeight::SemiBold));
                UI::Text(S("w_bold"), sample, sampleOpts(Renderer::FontWeight::Bold));
            }
            UI::EndContainer();
        }
    };

    void FontWeight_NumericAndNamedWeights_ProduceConsistentInk()
    {
        {
            const Renderer::FontSpec boldByFlag = { nullptr, 14, Renderer::FontStyle_Bold };
            const Renderer::FontSpec boldByWeight = { nullptr, 14, Renderer::FontStyle_None, Renderer::FontWeight::Bold };
            const Renderer::FontSpec semiBold = { nullptr, 14, Renderer::FontStyle_None, Renderer::FontWeight::SemiBold };
            const Renderer::FontSpec clampedLow = { nullptr, 14, Renderer::FontStyle_None, (Renderer::FontWeight)10 };
            const Renderer::FontSpec clampedHigh = { nullptr, 14, Renderer::FontStyle_None, (Renderer::FontWeight)1200 };
            const Renderer::FontSpec defaultSpec = { nullptr, 14 };
            CHECK(boldByFlag == boldByWeight);
            CHECK(Renderer::Text::HashFontSpec(boldByFlag) == Renderer::Text::HashFontSpec(boldByWeight));
            CHECK(boldByFlag.ResolvedWeight() == 700 && boldByWeight.IsBold());
            CHECK(semiBold != boldByWeight && !semiBold.IsBold() && semiBold.ResolvedWeight() == 600);
            CHECK(Renderer::ClampFontWeight(10) == 100 && Renderer::ClampFontWeight(1200) == 900);
            CHECK(clampedLow.ResolvedWeight() == 100 && clampedHigh.ResolvedWeight() == 900);
            CHECK(defaultSpec.ResolvedWeight() == 400);
        }

        {
            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput inputs[] = {
                { .Start = 0, .Length = 4, .FontStyle = Renderer::FontStyle_Italic },
                { .Start = 5, .Length = 4, .FontWeight = Renderer::FontWeight::Black },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 10, { nullptr, 0, Renderer::FontStyle_None, Renderer::FontWeight::SemiBold }, {}, inputs,
                2, true, &flat);
            CHECK(flat.StyleCount == 2);
            CHECK(flat.Styles[0].Font.Style == Renderer::FontStyle_Italic && flat.Styles[0].Font.Weight == Renderer::FontWeight::SemiBold);
            CHECK(flat.Styles[1].Font.Style == Renderer::FontStyle_None && flat.Styles[1].Font.Weight == Renderer::FontWeight::Black);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<FontWeightComparisonApp>({ 400, 400 });
        DO(app->Engine, "wait --frames 2");

        DO(app->Engine, "assert bold_italic.fontWeight == 700");
        DO(app->Engine, "assert bold_italic.data.style contains bold");
        DO(app->Engine, "assert bold_italic.data.style contains italic");
        DO(app->Engine, "assert light_override.fontWeight == 300");
        DO(app->Engine, "assert regular_override.fontWeight == 400");
        DO(app->Engine, "assert numeric_weight.fontWeight == 550");
        DO(app->Engine, "assert inherited_semibold.fontWeight == 600");
        FAILS(app->Engine, "assert inherited_semibold.data.style contains bold", "assertion_failed");

        const SArenaTemp pixels = SArena_BeginScratch();
        const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
        auto inkMass = [&](const SChar* id) -> u64
        {
            SChar cmd[128];
            SStr_Format(cmd, S("query %s --fields geometry.border"), id);
            const u64 x = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("x") });
            const u64 y = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("y") });
            const u64 w = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("width") });
            const u64 h = QueryNumber(app->Engine, cmd, { S("geometry"), S("border"), S("height") });
            u64 mass = 0;
            for (u64 py = y; py < y + h && py < frame.Height; ++py)
            {
                const byte* row = frame.Pixels + py * frame.Stride;
                for (u64 px = x; px < x + w && px < frame.Width; ++px)
                    mass += (u64)(255 - row[px * 4]);
            }
            return mass;
        };
        const u64 lightMass = inkMass(S("w_light"));
        const u64 regularMass = inkMass(S("w_regular"));
        const u64 semiboldMass = inkMass(S("w_semibold"));
        const u64 boldMass = inkMass(S("w_bold"));
        CHECK(lightMass > 0);
        CHECK(lightMass < regularMass);
        CHECK(regularMass < semiboldMass);
        CHECK(semiboldMass < boldMass);
        SArena_EndScratch(pixels);

        Close(app);
    }

    struct TextLineLimitApp
    {
        static void Initialize(SArena*, SArena*, const SChar*) {}

        static void Build()
        {
            SArena* frame = UI::GetArena();
            const SString prose = SString_Literal(frame,
                S("One two three four five six seven eight nine ten eleven twelve"));
            const SString hardBreaks = SString_Literal(frame, S("First\nSecond\nThird"));
            const SString emptySecond = SString_Literal(frame, S("First\n\nThird"));
            const u16 lineH = Renderer::MeasureInlineFaceMetrics({ nullptr, 14 }).LineBox.Height;

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Color(0xFFFFFF)).Padding(UI::Padding(8)).Gap(4));
            {
                const auto base = [] { return UI::TextOptions{}.FontSize(14).FontColor(Color(0x000000)); };
                UI::Text(S("single"), SString_Literal(frame, S("Single")), base().Width(UI::SizePixels(120)));
                UI::Text(S("clamped_2"), prose, base().Width(UI::SizePixels(120)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("clamped_2_hidden"), prose, base().Width(UI::SizePixels(120)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Hidden));
                UI::Text(S("height_clamped"), prose,
                    base().Width(UI::SizePixels(120)).Height(UI::SizePixels((u16)(lineH * 2))).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("fits_2"), SString_Literal(frame, S("Short line")),
                    base().Width(UI::SizePixels(120)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("hard_2"), hardBreaks,
                    base().Width(UI::SizePixels(200)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Text(S("hard_2_hidden"), hardBreaks,
                    base().Width(UI::SizePixels(200)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Hidden));
                UI::Text(S("empty_2"), emptySecond,
                    base().Width(UI::SizePixels(200)).MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis));

                const UI::RichText::Span richSpans[] = {
                    { .Start = 0, .Length = 7, .TextColor = Color(0x0000FF) },
                    { .Start = 45, .Length = 10, .LinkId = 1u },
                };
                UI::RichText::Build(S("rich_2"), prose, richSpans, 2,
                    UI::RichText::Options{}
                        .Width(UI::SizePixels(120))
                        .FontSize(14)
                        .FontColor(Color(0x000000))
                        .MaxLines(2)
                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            UI::EndContainer();
        }
    };

    void Text_LineLimit_TruncatesAtParagraphBoundaries()
    {
        Session* app = OpenFor<TextLineLimitApp>({ 320, 480 });
        DO(app->Engine, "wait --frames 2");

        const u64 singleH = QueryBorderDim(app->Engine, S("single"), S("height"));
        const u64 clampedH = QueryBorderDim(app->Engine, S("clamped_2"), S("height"));
        const u64 fitsH = QueryBorderDim(app->Engine, S("fits_2"), S("height"));
        const u64 hardH = QueryBorderDim(app->Engine, S("hard_2"), S("height"));
        const u64 richH = QueryBorderDim(app->Engine, S("rich_2"), S("height"));
        CHECK(singleH > 0);
        CHECK(clampedH == singleH * 2);
        CHECK(fitsH == singleH);
        CHECK(hardH == singleH * 2);
        CHECK(richH == singleH * 2);

        DO(app->Engine, "assert clamped_2.data.maxLines == 2");
        DO(app->Engine, "assert clamped_2.data.truncated == true");
        DO(app->Engine, "assert clamped_2_hidden.data.truncated == true");
        DO(app->Engine, "assert height_clamped.data.truncated == true");
        DO(app->Engine, "assert fits_2.data.truncated == false");
        DO(app->Engine, "assert hard_2.data.truncated == true");
        DO(app->Engine, "assert empty_2.data.truncated == true");
        DO(app->Engine, "assert rich_2.data.lineCount == 2");
        DO(app->Engine, "assert rich_2.data.maxLines == 2");
        DO(app->Engine, "assert rich_2.data.truncated == true");

        const SArenaTemp pixels = SArena_BeginScratch();
        const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
        auto rowInkMass = [&](const SChar* id, u64 yStart, u64 yEnd) -> u64
        {
            const u64 x = QueryBorderDim(app->Engine, id, S("x"));
            const u64 y = QueryBorderDim(app->Engine, id, S("y"));
            const u64 w = QueryBorderDim(app->Engine, id, S("width"));
            const u64 h = QueryBorderDim(app->Engine, id, S("height"));
            u64 mass = 0;
            for (u64 dy = yStart; dy < yEnd && dy < h; ++dy)
            {
                const byte* row = frame.Pixels + (y + dy) * frame.Stride + x * 4;
                for (u64 dx = 0; dx < w; ++dx) mass += (u64)(255 - row[dx * 4]);
            }
            return mass;
        };

        CHECK(!FrameBoxesEqual(app->Engine, frame, S("clamped_2"), S("clamped_2_hidden")));
        CHECK(FrameBoxesEqual(app->Engine, frame, S("clamped_2"), S("height_clamped")));

        const u64 hardEllipsisLine2 = rowInkMass(S("hard_2"), singleH, singleH * 2);
        const u64 hardHiddenLine2 = rowInkMass(S("hard_2_hidden"), singleH, singleH * 2);
        CHECK(hardEllipsisLine2 > hardHiddenLine2);

        CHECK(rowInkMass(S("empty_2"), singleH, singleH * 2) > 0);
        SArena_EndScratch(pixels);

        Close(app);
    }

    struct TypographyFeaturesApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline UI::TextInput::State* PasteTarget = nullptr;
        static inline bool TextSelectable = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            TextSelectable = true;
            Editor = UI::TextEditor::MakeState();
            UI::TextEditor::SetText(Editor, S("first\tline\nsecond line"), 22);
            PasteTarget = UI::TextInput::MakeState(64);
        }

        static void Shutdown()
        {
            UI::TextEditor::ReleaseState(Editor);
            UI::TextInput::ReleaseState(PasteTarget);
            Editor = nullptr;
            PasteTarget = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).AlignItems(UI::AlignItems::Start).BackgroundColor(Color(0xFFFFFF)).Padding(UI::Padding(8)).Gap(4));
            {
                const auto base = [] { return UI::TextOptions{}.FontSize(16).FontColor(Color(0x000000)).TextWrap(UI::TextWrap::NoWrap); };

                UI::Text(S("lh_two_lines"), SString_Literal(frame, S("Line A\nLine B")), base().LineHeightPixels(32.0f));
                UI::Text(S("lh_mult"), SString_Literal(frame, S("Line A\nLine B")), base().LineHeight(2.5f));
                UI::RichText::Build(S("lh_rich"), SString_Literal(frame, S("Rich A\nRich B")), nullptr, 0,
                    UI::RichText::Options{}.FontSize(16).FontColor(Color(0x000000)).LineHeightPixels(30.0f));

                UI::Text(S("ls_tight"), SString_Literal(frame, S("Typography")), base().LetterSpacing(-1.0f));
                UI::Text(S("ls_normal"), SString_Literal(frame, S("Typography")), base());
                UI::Text(S("ls_wide"), SString_Literal(frame, S("Typography")), base().LetterSpacing(5.0f));

                UI::BeginContainer(S("ls_inherited_box"),
                    UI::ElementOptions{}.AlignItems(UI::AlignItems::Start).LetterSpacing(4.0f).LineHeightPixels(36.0f));
                UI::Text(S("ls_inherited"), SString_Literal(frame, S("Typography")), base());
                UI::EndContainer();

                static const Font::Family smcpFamily = Font::FamilyOf(S("Calibri, Baskerville, Palatino, system-ui"));
                UI::Text(S("ot_smcp_plain"), SString_Literal(frame, S("Hello")), base().FontFamily(smcpFamily).FontSize(22));
                UI::Text(S("ot_smcp_on"), SString_Literal(frame, S("Hello")), base().FontFamily(smcpFamily).FontSize(22).SmallCaps());
                UI::Text(S("ot_tnum_1"), SString_Literal(frame, S("1111")), base().TabularNums());
                UI::Text(S("ot_tnum_8"), SString_Literal(frame, S("8888")), base().TabularNums());

                UI::Text(S("deco_none"), SString_Literal(frame, S("Spelling")), base());
                UI::Text(S("deco_solid"), SString_Literal(frame, S("Spelling")), base().Underline());
                UI::Text(S("deco_wavy"), SString_Literal(frame, S("Spelling")), base().WavyUnderline());
                UI::Text(S("deco_dashed"), SString_Literal(frame, S("Spelling")), base().DashedUnderline());

                UI::Text(S("sel_text"), SString_Literal(frame, S("Hello world")), base().Selectable(TextSelectable));
                UI::TextInput::Build(S("paste_target"), PasteTarget, UI::TextInput::Options{}.Width(UI::SizePixels(180)));

                UI::Text(S("tab_2"), SString_Literal(frame, S("a\tb")), base().TabWidth(2));
                UI::Text(S("tab_8"), SString_Literal(frame, S("a\tb")), base().TabWidth(8));
                UI::TextEditor::Build(S("ed"), Editor,
                    UI::TextEditor::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(80)).FontSize(16).LineHeightPixels(34.0f).TabWidth(4));

                UI::BeginContainer(S("lh_top_row"), UI::ElementOptions{}.Row().Gap(8));
                UI::Text(S("lh_top_single"), SString_Literal(frame, S("Top")),
                    base().LineHeightPixels(40.0f).TextAlign(Renderer::TextAlign::TopLeft).Width(UI::SizePixels(60)).Height(UI::SizePixels(80)));
                UI::Text(S("lh_top_multi"), SString_Literal(frame, S("Top\nBot")),
                    base().LineHeightPixels(40.0f).TextAlign(Renderer::TextAlign::TopLeft).Width(UI::SizePixels(60)).Height(UI::SizePixels(80)));
                UI::EndContainer();

                UI::Text(S("maxlines_narrow"), SString_Literal(frame, S("Hi\nSuperLongHiddenLineThatShouldNotInflateWidth")),
                    base().MaxLines(1));
                UI::Text(S("wrap_unbreakable"), SString_Literal(frame, S("Supercalifragilisticexpialidocious")),
                    UI::TextOptions{}.FontSize(16).FontColor(Color(0x000000)).Width(UI::SizePixels(80))
                        .TextWrap(UI::TextWrap::Wrap).TextOverflow(Renderer::TextOverflow::Ellipsis));

                UI::BeginContainer(S("rt_ellipsis_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(80)));
                UI::RichText::Build(S("rt_ellipsis"), SString_Literal(frame, S("Very long rich text content that should shrink")), nullptr, 0,
                    UI::RichText::Options{}.FontSize(16).FontColor(Color(0x000000)).TextWrap(UI::TextWrap::NoWrap)
                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void Typography_CustomMetricsAndFeatures_ShapeAndPaintText()
    {
        {
            const Renderer::FontSpec negZero = { nullptr, 14, 0, Renderer::FontWeight::Default, Renderer::FontFeature_None, 0, -0.0f };
            const Renderer::FontSpec posZero = { nullptr, 14, 0, Renderer::FontWeight::Default, Renderer::FontFeature_None, 0, 0.0f };
            const Renderer::FontSpec withFeatures = { nullptr, 14, 0, Renderer::FontWeight::Default, Renderer::FontFeature_TabularNums, 4, 2.0f };
            CHECK(negZero == posZero);
            CHECK(Renderer::Text::HashFontSpec(negZero) == Renderer::Text::HashFontSpec(posZero));
            CHECK(withFeatures != posZero);
            CHECK(Renderer::SanitizeTabSpaces(99) == 16);
            CHECK(Renderer::SanitizeLetterSpacing(999.0f) == 256.0f);
            CHECK(Renderer::SanitizeLetterSpacing(-999.0f) == -64.0f);

            const SArenaTemp scratch = SArena_BeginScratch();
            const UI::TextCore::SpanInput spans[] = {
                { .Start = 0, .Length = 4, .FontFeatures = Renderer::FontFeature_TabularNums, .LetterSpacing = 3.0f },
            };
            UI::TextCore::FlattenedSpans flat = {};
            UI::TextCore::FlattenSpans(scratch.Arena, 0, 8, { nullptr, 14 }, {}, spans, 1, true, &flat);
            CHECK(flat.StyleCount == 1);
            CHECK(flat.Styles[0].Font.Features == Renderer::FontFeature_TabularNums);
            CHECK(flat.Styles[0].Font.LetterSpacing == 3.0f);
            SArena_EndScratch(scratch);
        }

        Session* app = OpenFor<TypographyFeaturesApp>({ 480, 1120 });
        DO(app->Engine, "wait --frames 2");

        CHECK(QueryBorderDim(app->Engine, S("lh_two_lines"), S("height")) == 64);
        CHECK(QueryBorderDim(app->Engine, S("lh_mult"), S("height")) == 80);
        CHECK(QueryBorderDim(app->Engine, S("lh_rich"), S("height")) == 60);
        CHECK(UI::TextEditor::Viewport(TypographyFeaturesApp::Editor).LineHeight == 34.0f);

        const u64 tightW = QueryBorderDim(app->Engine, S("ls_tight"), S("width"));
        const u64 normalW = QueryBorderDim(app->Engine, S("ls_normal"), S("width"));
        const u64 wideW = QueryBorderDim(app->Engine, S("ls_wide"), S("width"));
        const u64 inheritedW = QueryBorderDim(app->Engine, S("ls_inherited"), S("width"));
        CHECK(tightW < normalW);
        CHECK(normalW < wideW);
        CHECK(inheritedW > normalW);
        CHECK(QueryBorderDim(app->Engine, S("ls_inherited"), S("height")) == 36);

        CHECK(QueryBorderDim(app->Engine, S("ot_tnum_1"), S("width")) == QueryBorderDim(app->Engine, S("ot_tnum_8"), S("width")));

        DO(app->Engine, "assert deco_wavy.data.style contains wavyUnderline");
        DO(app->Engine, "assert deco_dashed.data.style contains dashedUnderline");
        {
            const SArenaTemp pixels = SArena_BeginScratch();
            const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_wavy"), S("deco_none")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_wavy"), S("deco_solid")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_dashed"), S("deco_none")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_dashed"), S("deco_solid")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("deco_dashed"), S("deco_wavy")));
            CHECK(!FrameBoxesEqual(app->Engine, frame, S("ot_smcp_plain"), S("ot_smcp_on")));

            const u64 sx = QueryBorderDim(app->Engine, S("lh_top_single"), S("x"));
            const u64 sy = QueryBorderDim(app->Engine, S("lh_top_single"), S("y"));
            const u64 mx = QueryBorderDim(app->Engine, S("lh_top_multi"), S("x"));
            const u64 my = QueryBorderDim(app->Engine, S("lh_top_multi"), S("y"));
            const u64 sw = QueryBorderDim(app->Engine, S("lh_top_single"), S("width"));
            bool topRowMatches = true;
            for (u64 dy = 0; dy < 40; ++dy)
            {
                const byte* ra = frame.Pixels + (sy + dy) * frame.Stride + sx * 4;
                const byte* rb = frame.Pixels + (my + dy) * frame.Stride + mx * 4;
                if (memcmp(ra, rb, (size_t)sw * 4) != 0) { topRowMatches = false; break; }
            }
            CHECK(topRowMatches);
            SArena_EndScratch(pixels);
        }

        DO(app->Engine, "assert sel_text.data.selectable == true");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");
        DO(app->Engine, "click sel_text --offset 12,8 --count 2 --wait");
        DO(app->Engine, "assert sel_text.data.selectionStart == 0");
        DO(app->Engine, "assert sel_text.data.selectionEnd == 5");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click paste_target --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert paste_target.value == Hello");
        DO(app->Engine, "click sel_text --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "assert sel_text.data.selectionStart == 0");
        DO(app->Engine, "assert sel_text.data.selectionEnd == 11");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");

        DO(app->Engine, "click sel_text --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "assert sel_text.data.selectionEnd == 11");
        TypographyFeaturesApp::TextSelectable = false;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");
        TypographyFeaturesApp::TextSelectable = true;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "assert sel_text.data.selectionStart == null");

        CHECK(QueryBorderDim(app->Engine, S("tab_8"), S("width")) > QueryBorderDim(app->Engine, S("tab_2"), S("width")));
        {
            const Size16 s2 = Renderer::MeasureString(S("a\tb"), 3, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 2, 0.0f });
            const Size16 s8 = Renderer::MeasureString(S("a\tb"), 3, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 8, 0.0f });
            CHECK(s8.Width > s2.Width);
        }

        CHECK(QueryBorderDim(app->Engine, S("maxlines_narrow"), S("width")) < 60);
        DO(app->Engine, "assert wrap_unbreakable.data.truncated == true");
        CHECK(QueryBorderDim(app->Engine, S("rt_ellipsis"), S("width")) <= 80);
        DO(app->Engine, "assert rt_ellipsis.data.truncated == true");
        {
            const SChar surrogate[3] = { 0xD83D, 0xDE00, 0 };
            const SChar combining[3] = { u'e', 0x0301, 0 };
            const Size16 sur0 = Renderer::MeasureString(surrogate, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 0.0f });
            const Size16 sur12 = Renderer::MeasureString(surrogate, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 12.0f });
            const Size16 comb0 = Renderer::MeasureString(combining, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 0.0f });
            const Size16 comb12 = Renderer::MeasureString(combining, 2, { nullptr, 16, 0, Renderer::FontWeight::Default, 0, 0, 12.0f });
            CHECK(sur0.Width == sur12.Width);
            CHECK(comb0.Width == comb12.Width);
        }

        Close(app);
    }

    struct TextCapHeightApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(16)).Gap(16));
            {
                UI::Text(S("sans_cap"), SString_Literal(frame, S("H")),
                    UI::TextOptions{}
                        .Width(UI::SizePixels(80))
                        .Height(UI::SizePixels(80))
                        .FontSize(48)
                        .TextAlign(Renderer::TextAlign::Center));
                UI::Text(S("mono_cap"), SString_Literal(frame, S("H")),
                    UI::TextOptions{}
                        .Width(UI::SizePixels(80))
                        .Height(UI::SizePixels(80))
                        .FontFamily(UI::Theme::MonoFontFamily())
                        .FontSize(48)
                        .TextAlign(Renderer::TextAlign::Center));
            }
            UI::EndContainer();
        }
    };

    void Text_CapitalLetters_CenterInkVertically()
    {
        Session* app = OpenFor<TextCapHeightApp>({ 240, 120 });
        DO(app->Engine, "wait --frames 2");

        const SChar* ids[] = { S("sans_cap"), S("mono_cap") };
        for (const SChar* id : ids)
        {
            SChar q[64], inkCmd[64];
            SStr_Format(q, S("query %s --fields geometry.border"), id);
            SStr_Format(inkCmd, S("ink %s"), id);
            const i64 boxY = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("y") });
            const i64 boxH = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("height") });

            const Json::Value* bounds = Json::Get(Automation::Result(Automation::Run(app->Engine, inkCmd)), S("bounds"));
            CHECK(Json::IsObject(bounds));
            const i64 inkY = (i64)Json::AsUInt(Json::Get(bounds, S("y")), 0);
            const i64 inkH = (i64)Json::AsUInt(Json::Get(bounds, S("height")), 0);
            CHECK(inkH > 0);

            const i64 topMargin = inkY - boxY;
            const i64 bottomMargin = (boxY + boxH) - (inkY + inkH);
            CHECK(topMargin - bottomMargin >= -1 && topMargin - bottomMargin <= 1);
        }

        Close(app);
    }
}
