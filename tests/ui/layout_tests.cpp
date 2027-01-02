#include "tests/ui/support.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    struct LayoutRoundedChildrenApp
    {
        static inline u32 Clicks = 0;
        static inline bool Clip = false;
        static inline Physical::Transform Transform = {};
        static inline Physical::Transform HostTransform = {};

        static void Build()
        {
            using namespace UI;
            Element& host = BeginContainer(S("host"), ElementOptions{}.Row().Width(SizePixels(80)).Height(SizePixels(80)).BackgroundColor(Color(0, 0, 0)));
            host.VisualTransform = HostTransform;
            Element& panel = BeginContainer(S("panel"), ElementOptions{}.Width(SizePixels(100)).Height(SizePixels(80))
                .FlexShrink(1).ClipChildren(Clip).BorderRadius(BorderRadius(32, 0, 0, 0)));
            panel.VisualTransform = Transform;
            Element& fill = MakeElement(S("target"), ElementOptions{}.Width(SizeFill()).Height(SizeFill()).Clickable().BackgroundColor(Color(255, 0, 0)));
            if (ResultFromElement(&fill).Activated()) ++Clicks;
            EndContainer();
            EndContainer();
        }
    };

    void Layout_RoundedChildClip_MasksPaintAndClicksWithoutShrinking()
    {
        using App = LayoutRoundedChildrenApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        auto click = [&](Physical::Point at, bool activates) {
            const u32 before = App::Clicks;
            Pointer(engine, S("down"), at);
            Pointer(engine, S("up"), at);
            CHECK(App::Clicks == before + activates);
        };
        DO(engine, "step 2");
        DO(engine, "assert panel geometry.border.width == 100");
        click({ 2, 2 }, true);
        App::Clip = true;
        DO(engine, "step 2");
        DO(engine, "assert panel geometry.border.width == 100");
        DO(engine, "assert panel layout.overflow == visible");
        CHECK(IsText(Json::Get(Automation::Result(DO(engine, "ink --at 2,2")), S("color")), S("#000000ff")));
        click({ 2, 2 }, false);
        DO(engine, "pointer down 60,2");
        DO(engine, "pointer up 2,2");
        CHECK(App::Clicks == 1);
        click({ 60, 2 }, true);
        App::Transform.TranslateX = 30;
        DO(engine, "step 2");
        click({ 32, 2 }, false);
        click({ 110, 40 }, true);
        App::Transform.ScaleX = App::Transform.ScaleY = 0.5f;
        DO(engine, "step 2");
        click({ 56, 21 }, false);
        click({ 80, 21 }, true);
        App::Transform = {};
        App::HostTransform.ScaleX = App::HostTransform.ScaleY = 0.5f;
        DO(engine, "step 2");
        CHECK(IsText(Json::Get(Automation::Result(DO(engine, "ink --at 22,40")), S("color")), S("#ff0000ff")));
        click({ 22, 40 }, true);
        click({ 73, 40 }, false);
        Close(app);
    }

    struct LayoutUnitsApp
    {
        static constexpr u16 c_fontSize = 13;
        static inline UI::TextEditor::State* Editor = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Editor = UI::TextEditor::MakeState(); }
        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            using namespace UI;
            BeginContainer(S("root"), ElementOptions{}.Column().AlignItems(AlignItems::Start).FontSize(c_fontSize));
            const SString text = SString_Literal(GetArena(), S("x"));
            Text(S("auto"), text);
            Text(S("multiplier"), text, TextOptions{}.LineHeight(1.3f));
            Text(S("pixels"), text, TextOptions{}.LineHeightPixels(15));
            TextEditor::Build(S("editor"), Editor, TextEditor::Options{}.FontSize(c_fontSize).LineHeight(1.3f).Width(SizePixels(200)).Height(SizePixels(80)));
            EndContainer();
        }
    };

    void Layout_FractionalScale_MeasuresLinesAndSizesInTheRightPixels()
    {
        using App = LayoutUnitsApp;
        Session* app = OpenFor<App>({ 400, 300 });
        auto* engine = app->Engine;
        DO(engine, "prefer scale 1.5");
        DO(engine, "step 2");

        const Renderer::FontSpec font = { .Size = App::c_fontSize };
        const auto height = [&](const SChar* id)
        {
            const Physical::Rect box = QueryBorderBox(engine, id);
            return (u32)(box.Bottom - box.Top);
        };
        CHECK(UI::LineHeight::Auto().Resolve(font) == height(S("auto")));
        CHECK(UI::LineHeight::Multiplier(1.3f).Resolve(font) == 26 && height(S("multiplier")) == 26);
        CHECK(UI::LineHeight::Pixels(15).Resolve(font) == 23 && height(S("pixels")) == 23);
        CHECK(UI::TextEditor::Viewport(App::Editor).LineHeight == 26.0f);

        CHECK(UI::ToLogical(UI::SizePhysical(30)) == 20.0f);
        CHECK(UI::ToLogical(UI::SizePixels(30)) == 30.0f);
        Close(app);
    }

    struct LayoutPixelGridApp
    {
        static constexpr u32 c_cells = 7, c_rows = 9;

        static void Build()
        {
            using namespace UI;
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(5)).Gap(7).BackgroundColor(Color(0, 0, 0)));
            BeginContainer(S("cells"), ElementOptions{}.Row().Gap(3));
            for (u32 i = 0; i < c_cells; ++i)
            {
                BeginContainer(KeyedID(S("cell"), i), ElementOptions{}.Row().Width(SizePixels(33)).Height(SizePixels(21))
                    .JustifyContent(JustifyContent::Center).AlignItems(AlignItems::Center).BackgroundColor(Color(255, 255, 255)));
                MakeElement(KeyedID(S("dot"), i), ElementOptions{}.Width(SizePixels(8)).Height(SizePixels(8)).BackgroundColor(Color(0, 0, 255)));
                EndContainer();
            }
            EndContainer();
            BeginContainer(S("rows"), ElementOptions{}.Column().Width(SizePixels(101)).Border(Border(1)).BorderColor(Color(0, 0, 255)));
            for (u32 i = 0; i < c_rows; ++i)
                MakeElement(KeyedID(S("row"), i), ElementOptions{}.Width(SizeFill()).Height(SizePixels(17)).Border(Border(0, 0, 1, 0))
                    .BorderColor(Color(255, 0, 0)).BackgroundColor(Color(255, 255, 255)));
            EndContainer();
            EndContainer();
        }
    };

    void Layout_FractionalScales_KeepRepeatedSizesEqualAndEdgesCovered()
    {
        using App = LayoutPixelGridApp;
        Session* app = OpenFor<App>({ 320, 240 });
        auto* engine = app->Engine;
        for (const SChar* prefer : { S("prefer scale 1"), S("prefer scale 1.25"), S("prefer scale 1.5"), S("prefer scale 1.75"), S("prefer scale 2") })
        {
            Do(engine, prefer, __LINE__);
            DO(engine, "step 2");
            const SArenaTemp pixels = SArena_BeginScratch();
            const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
            const auto at = [&](i32 x, i32 y)
            {
                const u8* pixel = frame.Data + y * frame.Stride + x * 4;
                return Color(pixel[2], pixel[1], pixel[0]);
            };
            const auto runs = [&](Physical::Point start, Physical::Point step, i32 length, Color color, i32 runLength, i32 spacing)
            {
                u32 count = 0;
                i32 begin = -1, previousEnd = -1;
                bool even = true;
                for (i32 i = 0; i <= length; ++i)
                {
                    const bool matches = i < length && at(start.X + step.X * i, start.Y + step.Y * i) == color;
                    if (matches && begin < 0)
                    {
                        if (count) even &= i - previousEnd == spacing;
                        begin = i;
                    }
                    if (matches || begin < 0) continue;
                    even &= i - begin == runLength;
                    previousEnd = i;
                    begin = -1;
                    ++count;
                }
                return even ? count : 0;
            };

            const i32 line = UI::ToPhysical(1), gap = UI::ToPhysical(3), width = UI::ToPhysical(33), dot = UI::ToPhysical(8), row = UI::ToPhysical(17);
            const Physical::Rect cells = QueryBorderBox(engine, S("cells"));
            const i32 cellsWidth = QueryBorderBox(engine, S("cell:6")).Right - cells.Left;
            CHECK(cellsWidth == (i32)App::c_cells * width + (i32)(App::c_cells - 1) * gap);
            CHECK(runs({ cells.Left, cells.Top }, { 1, 0 }, cellsWidth, Color(255, 255, 255), width, gap) == App::c_cells);
            CHECK(runs({ cells.Left, (cells.Top + cells.Bottom) / 2 }, { 1, 0 }, cellsWidth, Color(0, 0, 255), dot, width + gap - dot) == App::c_cells);

            const Physical::Rect rows = QueryBorderBox(engine, S("rows"));
            const i32 x = (rows.Left + rows.Right) / 2;
            CHECK(rows.Bottom - rows.Top == (i32)App::c_rows * row + 2 * line);
            CHECK(runs({ x, rows.Top }, { 0, 1 }, rows.Bottom - rows.Top, Color(255, 0, 0), line, row - line) == App::c_rows);
            CHECK(at(rows.Left + line - 1, rows.Top + line) == Color(0, 0, 255) && at(rows.Left + line, rows.Top + line) == Color(255, 255, 255));
            CHECK(at(rows.Right - line, rows.Top + line) == Color(0, 0, 255) && at(rows.Right - line - 1, rows.Top + line) == Color(255, 255, 255));
            CHECK(at(x, rows.Bottom - line) == Color(0, 0, 255) && at(x, rows.Bottom - line - 1) == Color(255, 0, 0));
            CHECK(InkAt(engine, rows.Right - line - 1, rows.Top + line) == Color(255, 255, 255) && InkAt(engine, rows.Right - line, rows.Top + line) == Color(0, 0, 255));
            SArena_EndScratch(pixels);
        }
        Close(app);
    }

    struct LayoutOutOfViewApp
    {
        static inline bool Pushed = false;
        static inline u32 Clicks = 0;

        static void Build()
        {
            UI::Element& box = UI::MakeElement(S("box"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Overflow(UI::Overflow::Hidden).BackgroundColor(Color(0, 0, 0)));
            UI::BeginParent(&box);
            UI::MakeElement(S("spacer"), UI::ElementOptions{}.Height(UI::SizePixels(Pushed ? 150 : 0)));
            UI::Element& row = UI::MakeElement(S("row"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(40)).Overflow(UI::Overflow::Hidden));
            UI::BeginParent(&row);
            UI::Element& target = UI::MakeElement(S("target"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(40)).Clickable());
            if (UI::ResultFromElement(&target).Activated()) Clicks++;
            UI::EndParent();
            UI::Element& anchor = UI::MakeElement(S("anchor"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizePixels(20)));
            UI::BeginParent(&anchor);
            UI::Inset inset;
            inset.Top = Pushed ? -140 : 10;
            inset.Left = 0;
            UI::MakeElement(S("badge"), UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(40)).Position(UI::Position::Absolute).Inset(inset).BackgroundColor(Color(255, 0, 0)));
            UI::EndParent();
            UI::EndParent();
        }
    };

    void Layout_OutOfViewElements_RespectPaintAndHitBounds()
    {
        Session* app = OpenFor<LayoutOutOfViewApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        DO(engine, "pointer down 100,20");
        DO(engine, "pointer up 100,20");
        CHECK(LayoutOutOfViewApp::Clicks == 1);

        LayoutOutOfViewApp::Pushed = true;
        DO(engine, "step 2");
        DO(engine, "assert badge geometry.border.width == 40");
        const Json::Value* color = Json::Get(Automation::Result(Automation::Run(engine, S("ink --at 30,30"))), S("color"));
        CHECK(color && Json::IsString(color) && SStr_Compare(Json::AsString(color), S("#ff0000ff")) == 0);
        DO(engine, "pointer down 100,20");
        DO(engine, "pointer up 100,20");
        CHECK(LayoutOutOfViewApp::Clicks == 1);
        Close(app);
    }

    struct LayoutAbsoluteTextApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("parent"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)));
            UI::Inset inset;
            inset.Top = 0;
            inset.Left = 120;
            UI::BeginContainer(S("note"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(inset));
            UI::Text(S("words"), SString_Literal(frame, S("alpha beta gamma delta epsilon")));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Layout_AbsoluteText_WrapsWithinRemainingWidth()
    {
        Session* app = OpenFor<LayoutAbsoluteTextApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        DO(engine, "assert note geometry.border.width <= 80");
        DO(engine, "assert words truncated == false");
        DO(engine, "assert words geometry.border.height > 30");
        Close(app);
    }

    struct ElementPoolGrowthApp
    {
        static void Build()
        {
            UI::BeginContainer(S("many"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Overflow(UI::Overflow::Hidden));
            for (u32 i = 0; i < 70000; i++) UI::MakeElement(UI::KeyedID(S("box"), i), UI::ElementOptions{}.Height(UI::SizePixels(1)));
            UI::EndContainer();
        }
    };

    void ElementPool_SeventyThousandElements_RemainLive()
    {
        Session* app = OpenFor<ElementPoolGrowthApp>();
        DO(app->Engine, "step 2");
        DO(app->Engine, "perf elements.live > 70000");
        Close(app);
    }

    struct FlexLayoutConstraintsApp
    {
        static inline UI::SplitView::State* Split = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Split = UI::SplitView::MakeState(0.7f);
        }

        static void Shutdown() { UI::SplitView::ReleaseState(Split); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                UI::BeginContainer(S("buttons"), UI::ElementOptions{}.Row().Gap(8));
                UI::Button::Build(S("one"), SString_Literal(frame, S("One")));
                UI::Button::Build(S("two"), SString_Literal(frame, S("Two")));
                UI::EndContainer();

                UI::BeginContainer(S("narrow"), UI::ElementOptions{}.Width(UI::SizePixels(300)));
                UI::BeginContainer(S("texts"), UI::ElementOptions{}.Row().Gap(8));
                UI::Text(S("left"), SString_Literal(frame, S("The quick brown fox jumps over the lazy dog again and again")));
                UI::Text(S("right"), SString_Literal(frame, S("Pack my box with five dozen liquor jugs and then some more")));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("side"), UI::ElementOptions{}.Row());
                UI::Text(S("caption"), SString_Literal(frame, S("Caption")));
                UI::BeginContainer(S("info"), UI::ElementOptions{});
                UI::Text(S("info_text"), SString_Literal(frame, S("Info")));
                UI::EndContainer();
                UI::EndContainer();

                UI::Text(S("short"), SString_Literal(frame, S("Short")));
                UI::BeginContainer(S("fixed"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(10)));
                UI::EndContainer();

                UI::BeginContainer(S("tiny"), UI::ElementOptions{}.Width(UI::SizePixels(60)));
                UI::Text(S("long_word"), SString_Literal(frame, S("Supercalifragilisticexpialidocious")));
                UI::EndContainer();

                UI::BeginContainer(S("box"), UI::ElementOptions{}.Margin(UI::Margin(20)).Width(UI::SizePixels(100)).Height(UI::SizePixels(40)).Padding(UI::Padding(10)).Border(UI::Border(2)));
                UI::BeginContainer(S("cover"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0)));
                UI::EndContainer();
                UI::BeginContainer(S("badge"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(-5, UI::InsetAuto, UI::InsetAuto, -5)).Width(UI::SizePixels(8)).Height(UI::SizePixels(8)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("grow_max_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(10)));
                UI::BeginContainer(S("grow_max_a"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1));
                UI::EndContainer();
                UI::BeginContainer(S("grow_max_b"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1).MaxWidth(UI::SizePixels(40)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("grow_min_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(10)));
                UI::BeginContainer(S("grow_min_a"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1));
                UI::EndContainer();
                UI::BeginContainer(S("grow_min_b"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(10)).FlexGrow(1).MinWidth(UI::SizePixels(60)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("auto_pct_parent"), UI::ElementOptions{}.Column().AlignSelf(UI::AlignSelf::Start).Width(UI::SizeFit()).Height(UI::SizeFit()));
                UI::BeginContainer(S("auto_pct_fixed"), UI::ElementOptions{}.Width(UI::SizePixels(30)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::BeginContainer(S("auto_pct_child"), UI::ElementOptions{}.Width(UI::SizePercent(50)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("fill_fit_col"), UI::ElementOptions{}.Column().AlignSelf(UI::AlignSelf::Start).Width(UI::SizeFit()));
                UI::MakeElement(S("fill_fit_wide"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(4)));
                UI::BeginContainer(S("fill_fit_narrow"), UI::ElementOptions{}.Row().Width(UI::SizeFill()));
                UI::MakeElement(S("fill_fit_content"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(4)));
                UI::EndContainer();
                UI::MakeElement(S("fill_fit_capped"), UI::ElementOptions{}.Width(UI::SizeFill()).MaxWidth(UI::SizePixels(150)).Height(UI::SizePixels(4)));
                UI::EndContainer();

                UI::BeginContainer(S("zero_abs_parent"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                UI::BeginContainer(S("zero_abs_child"), UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(10, UI::InsetAuto, UI::InsetAuto, 10)).Width(UI::SizePixels(40)).Height(UI::SizePixels(25)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("fixed_cross_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(40)));
                UI::BeginContainer(S("fixed_cross_stretch"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizeFit()));
                UI::EndContainer();
                UI::BeginContainer(S("fixed_cross_tall"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizePixels(120)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("nowrap_ac_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(100)).Height(UI::SizePixels(50)).AlignItems(UI::AlignItems::Stretch).AlignContent(UI::AlignContent::Start));
                UI::BeginContainer(S("nowrap_ac_child"), UI::ElementOptions{}.Width(UI::SizePixels(20)).Height(UI::SizeFit()));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minh_zero_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(300)).Height(UI::SizePixels(200)));
                UI::BeginContainer(S("minh_zero_body"), UI::ElementOptions{}.Row().FlexGrow(1).MinHeight(UI::SizePixels(0)));
                UI::SplitView::Begin(S("minh_zero_split"), Split, UI::SplitView::Options{}.Column().MinFirst(40).MinSecond(40));
                UI::SplitView::BeginItem(Split, 0);
                UI::BeginContainer(S("minh_zero_top"), UI::ElementOptions{}.Height(UI::SizePixels(400)));
                UI::EndContainer();
                UI::SplitView::EndItem(Split);
                UI::SplitView::BeginItem(Split, 1);
                UI::BeginContainer(S("minh_zero_bot"), UI::ElementOptions{}.Height(UI::SizePixels(400)));
                UI::EndContainer();
                UI::SplitView::EndItem(Split);
                UI::SplitView::End(Split);
                UI::EndContainer();
                UI::BeginContainer(S("minh_zero_footer"), UI::ElementOptions{}.Height(UI::SizePixels(24)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minh_floor_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(200)).Height(UI::SizePixels(110)));
                UI::BeginContainer(S("minh_floor_body"), UI::ElementOptions{}.Row().FlexGrow(1).MinHeight(UI::SizePixels(100)));
                UI::BeginContainer(S("minh_floor_tall"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(300)));
                UI::EndContainer();
                UI::EndContainer();
                UI::BeginContainer(S("minh_floor_footer"), UI::ElementOptions{}.Height(UI::SizePixels(24)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minh_auto_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(200)).Height(UI::SizePixels(140)));
                UI::BeginContainer(S("minh_auto_body"), UI::ElementOptions{}.Row().FlexGrow(1));
                UI::BeginContainer(S("minh_auto_tall"), UI::ElementOptions{}.Width(UI::SizePixels(50)).Height(UI::SizePixels(300)));
                UI::EndContainer();
                UI::EndContainer();
                UI::BeginContainer(S("minh_auto_footer"), UI::ElementOptions{}.Height(UI::SizePixels(24)));
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("minw_zero_row"), UI::ElementOptions{}.Row().Width(UI::SizePixels(200)).Height(UI::SizePixels(40)));
                UI::BeginContainer(S("minw_zero_body"), UI::ElementOptions{}.Row().FlexGrow(1).MinWidth(UI::SizePixels(0)));
                UI::BeginContainer(S("minw_zero_clip"), UI::ElementOptions{}.Overflow(UI::Overflow::Hidden));
                UI::BeginContainer(S("minw_zero_wide"), UI::ElementOptions{}.Width(UI::SizePixels(500)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::EndContainer();
                UI::EndContainer();
                UI::BeginContainer(S("minw_zero_end"), UI::ElementOptions{}.Width(UI::SizePixels(40)).Height(UI::SizePixels(20)));
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void FlexLayout_SizeConstraints_RespectAvailableSpace()
    {
        Session* app = OpenFor<FlexLayoutConstraintsApp>({ 640, 600 });
        DO(app->Engine, "step 2");

        auto Border = [&](const SChar* id, const SChar* field) { return QueryBorderDim(app->Engine, id, field); };

        const u64 buttonHeight = Border(S("one"), S("height"));
        CHECK(buttonHeight != UINT64_MAX && Border(S("buttons"), S("height")) == buttonHeight);

        const u64 lineHeight = Border(S("short"), S("height"));
        CHECK(Border(S("texts"), S("width")) <= 300);
        CHECK(Border(S("left"), S("width")) < 300 && Border(S("right"), S("width")) < 300);
        CHECK(Border(S("left"), S("height")) > lineHeight && Border(S("right"), S("height")) > lineHeight);

        CHECK(Border(S("info"), S("width")) == Border(S("info_text"), S("width")));
        CHECK(Border(S("short"), S("width")) == Border(S("root"), S("width")));
        CHECK(Border(S("fixed"), S("width")) == 50);

        CHECK(Border(S("long_word"), S("height")) == lineHeight);

        const u64 boxX = Border(S("box"), S("x"));
        const u64 boxY = Border(S("box"), S("y"));
        CHECK(Border(S("cover"), S("x")) == boxX + 2 && Border(S("cover"), S("y")) == boxY + 2);
        CHECK(Border(S("cover"), S("width")) == 96 && Border(S("cover"), S("height")) == 36);
        CHECK(Border(S("badge"), S("x")) == boxX - 3 && Border(S("badge"), S("y")) == boxY - 3);

        CHECK(Border(S("grow_max_a"), S("width")) == 60 && Border(S("grow_max_b"), S("width")) == 40);
        CHECK(Border(S("grow_min_a"), S("width")) == 40 && Border(S("grow_min_b"), S("width")) == 60);
        CHECK(Border(S("auto_pct_parent"), S("width")) == 30 && Border(S("auto_pct_child"), S("width")) == 0);
        CHECK(Border(S("fill_fit_col"), S("width")) == 300 && Border(S("fill_fit_narrow"), S("width")) == 300);
        CHECK(Border(S("fill_fit_capped"), S("width")) == 150);
        CHECK(Border(S("zero_abs_child"), S("width")) == 40 && Border(S("zero_abs_child"), S("height")) == 25);
        CHECK(Border(S("fixed_cross_stretch"), S("height")) == 40);
        CHECK(Border(S("nowrap_ac_child"), S("height")) == 50);

        CHECK(Border(S("minh_zero_body"), S("height")) == 176);
        CHECK(Border(S("minh_zero_footer"), S("y")) == Border(S("minh_zero_col"), S("y")) + 176);
        CHECK(Border(S("minh_floor_body"), S("height")) == 100);
        CHECK(Border(S("minh_auto_body"), S("height")) == 300);
        CHECK(Border(S("minw_zero_body"), S("width")) == 160);
        CHECK(Border(S("minw_zero_end"), S("x")) == Border(S("minw_zero_row"), S("x")) + 160);
        Close(app);
    }

    struct LayoutScrollOverflowApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            {
                UI::BeginContainer(S("list"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).Column().Gap(8).Overflow(UI::Overflow::Auto));
                for (u32 i = 0; i < 20; i++)
                {
                    UI::BeginContainer(UI::KeyedID(S("card"), i), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(4).Padding(UI::Padding(8)));
                    {
                        UI::BeginContainer(S("hdr"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().Gap(4));
                        UI::Text(S("title"), SString_Literal(frame, S("Card")));
                        UI::BeginContainer(S("sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
                        UI::EndContainer();
                        UI::EndContainer();

                        UI::Text(S("body"),
                            SString_Literal(frame, S("Wrapped paragraph text long enough to span multiple lines across the card width.")));

                        UI::BeginContainer(S("tags"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap().AlignItems(UI::AlignItems::Center).Gap(4));
                        UI::Text(S("t0"), SString_Literal(frame, S("one")));
                        UI::Text(S("t1"), SString_Literal(frame, S("two")));
                        UI::Button::Build(S("btn"), SString_Literal(frame, S("Open")));
                        UI::Icon(S("ico"), UI::IconId::Checkmark);
                        UI::Checkbox::Build(S("chk"), true, SString_Literal(frame, S("Ok")));
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                UI::BeginContainer(S("pct_host"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Column());
                UI::BeginContainer(S("pct_child"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePercent(50)));
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void SplitView_ScaleChange_KeepsDividerPosition()
    {
        Session* app = OpenFor<FlexLayoutConstraintsApp>({ 640, 900 });
        const SChar* position = S("query minh_zero_split --fields data.position");
        DO(app->Engine, "drag --in minh_zero_split __handle --by 0,-20");
        DO(app->Engine, "wait");
        const u64 dragged = QueryNumber(app->Engine, position, { S("data"), S("position") });
        DO(app->Engine, "prefer scale 2 --wait");
        CHECK(QueryNumber(app->Engine, position, { S("data"), S("position") }) == dragged);
        DO(app->Engine, "prefer scale 1 --wait");
        CHECK(QueryNumber(app->Engine, position, { S("data"), S("position") }) == dragged);
        Close(app);
    }

    void Layout_ScrollOverflow_ResolvesHeightInOnePass()
    {
        Session* app = OpenFor<LayoutScrollOverflowApp>({ 320, 300 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 1");
        DO(engine, "perf --reset");
        DO(engine, "step 1");

        const u64 bodyH = QueryNumber(engine, S("query body --in card:0 --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        const u64 pctH = QueryBorderDim(engine, S("pct_child"), S("height"));
        CHECK(bodyH >= 30);
        CHECK(pctH == 50);
        DO(engine, "perf layout.computed <= 280");
        DO(engine, "perf layout.cached <= 20");
        Close(app);
    }
}
