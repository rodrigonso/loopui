#include "tests/ui/support.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/controls/avatar.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/pagination.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/controls/stepper.h"
#include "loopui/ui/components/primitives/grid.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/toolbar.h"

namespace UiTests
{
    struct ControlsNavigationApp
    {
        static inline i32 SegSingle = 0;
        static inline bool SegMulti[3] = { true, false, false };
        static inline f32 VertVal = 40.0f;
        static inline f32 VertLow = 20.0f;
        static inline f32 VertHigh = 80.0f;
        static inline UI::SplitView::State* Split = nullptr;
        static inline UI::RichText::State* Rich = nullptr;
        static inline i32 RichClicked = -1;
        static inline bool BreadcrumbOverflow = false;
        static inline i32 BreadcrumbClicked = -1;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            SegSingle = 0;
            SegMulti[0] = true;
            SegMulti[1] = false;
            SegMulti[2] = false;
            VertVal = 40.0f;
            VertLow = 20.0f;
            VertHigh = 80.0f;
            Split = UI::SplitView::MakeState(0.4f);
            Rich = UI::RichText::MakeState();
            const UI::RichText::Span spans[] = {
                { .Start = 0, .Length = 5, .LinkId = 0u },
                { .Start = 10, .Length = 6, .LinkId = 1u },
            };
            const SArenaTemp scratch = SArena_BeginScratch();
            UI::RichText::Set(Rich, SString_Literal(scratch.Arena, S("First and Second links")), spans, 2);
            SArena_EndScratch(scratch);
            RichClicked = -1;
            BreadcrumbOverflow = false;
            BreadcrumbClicked = -1;
        }

        static void Shutdown()
        {
            UI::SplitView::ReleaseState(Split);
            UI::RichText::ReleaseState(Rich);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8).Padding(UI::Padding(10)));
            {
                UI::BeginContainer(S("seg_row"), UI::ElementOptions{}.Row().Gap(12).AlignItems(UI::AlignItems::Center));
                {
                    UI::SegmentedButton::Item items[] = {
                        { SString_Literal(frame, S("Day")), {}, false },
                        { SString_Literal(frame, S("Week")), {}, true },
                        { SString_Literal(frame, S("Month")), {}, false },
                    };
                    const UI::SegmentedButton::Result sr = UI::SegmentedButton::Build(S("seg_single"), items, 3, SegSingle);
                    if (sr.ClickedIndex >= 0) SegSingle = sr.ClickedIndex;

                    UI::SegmentedButton::Item multiItems[] = {
                        { SString_Literal(frame, S("B")) },
                        { SString_Literal(frame, S("I")) },
                        { SString_Literal(frame, S("U")) },
                    };
                    const UI::SegmentedButton::Result mr = UI::SegmentedButton::BuildMulti(S("seg_multi"), multiItems, 3, SegMulti);
                    if (mr.ClickedIndex >= 0) SegMulti[mr.ClickedIndex] = !SegMulti[mr.ClickedIndex];
                }
                UI::EndContainer();

                UI::BeginContainer(S("mid_row"), UI::ElementOptions{}.Row().Gap(12).AlignItems(UI::AlignItems::Start));
                {
                    VertVal = UI::Slider::Build(S("v_slider"), VertVal, UI::Slider::Options{}.Vertical().ShowTicks().TickInterval(20.0f).ShowValue().Height(UI::SizePixels(120))).Value;
                    const UI::Slider::RangeResult vr = UI::Slider::BuildRange(S("v_range"), VertLow, VertHigh, UI::Slider::Options{}.Vertical().ShowValue().Height(UI::SizePixels(120)));
                    VertLow = vr.Low;
                    VertHigh = vr.High;

                    UI::Toolbar::Begin(S("v_toolbar"), UI::Toolbar::Options{}.Column().Framed().Height(UI::SizePixels(120)));
                    UI::Button::BuildIcon(S("tb_a"), Icons::Id::Add);
                    UI::Toolbar::Separator(S("tb_sep"));
                    UI::Button::BuildIcon(S("tb_b"), Icons::Id::Remove);
                    UI::Toolbar::End();

                    UI::Image(S("img_fallback"), ::Image::Handle{},
                        UI::ImageOptions{}.Width(UI::SizePixels(48)).Height(UI::SizePixels(48)).FallbackIcon(Icons::Id::Picture));
                    UI::Avatar::Build(S("av_fallback"), SString_Literal(frame, S("Ada Lovelace")), UI::Avatar::Options{}.Image(::Image::Handle{}));

                    const UI::RichText::Result rr = UI::RichText::Build(S("rt"), Rich, UI::RichText::Options{}.Width(UI::SizePixels(220)));
                    if (rr.ClickedLink) RichClicked = (i32)*rr.ClickedLink;
                }
                UI::EndContainer();

                UI::SplitView::Begin(S("sv"), Split, UI::SplitView::Options{}.Width(UI::SizePixels(320)).Height(UI::SizePixels(60)).Collapsible());
                UI::SplitView::BeginItem(Split, 0);
                UI::Text(S("sv_p0"), SString_Literal(frame, S("Pane 0")));
                UI::SplitView::EndItem(Split);
                UI::SplitView::BeginItem(Split, 1);
                UI::Text(S("sv_p1"), SString_Literal(frame, S("Pane 1")));
                UI::SplitView::EndItem(Split);
                UI::SplitView::End(Split);

                UI::BeginGrid(S("grid3"), UI::GridOptions{}.Columns(3).Gap(10).Width(UI::SizePixels(320)));
                for (u32 i = 0; i < 3; ++i)
                    UI::MakeElement(UI::KeyedID(S("gcell"), i), UI::ElementOptions{}.Height(UI::SizePixels(20)));
                UI::EndGrid();

                const UI::Breadcrumb::Item crumbs[] = {
                    { SString_Literal(frame, S("Root")) },
                    { SString_Literal(frame, S("A")) },
                    { SString_Literal(frame, S("B")) },
                    { SString_Literal(frame, S("C")) },
                    { SString_Literal(frame, S("Leaf")) },
                };
                const UI::Breadcrumb::Result bc = UI::Breadcrumb::Build(S("bc"), crumbs, 5,
                    UI::Breadcrumb::Options{}.MaxItems(3).Separator(Icons::Id::ArrowRight));
                if (bc.OverflowClicked) BreadcrumbOverflow = true;
                if (bc.Clicked >= 0) BreadcrumbClicked = bc.Clicked;
            }
            UI::EndContainer();
        }
    };

    static void CheckSegmentAndSliderNavigation(Automation::Engine* engine)
    {
        FAILS(engine, "click --in seg_single __segment:1", "disabled_target");
        DO(engine, "assert seg_single.activeIndex == 0");
        DO(engine, "assert --in seg_single --id __segment:0 .state.keyboardFocus == none");
        DO(engine, "key tab --wait");
        DO(engine, "assert --in seg_single --id __segment:0 .state.keyboardFocus == hot");
        DO(engine, "key Right --wait");
        DO(engine, "key enter --wait");
        DO(engine, "assert seg_single.activeIndex == 2");
        CHECK(QueryNumber(engine, S("query seg_single --interactive --depth 0"), { S("activeIndex") }) == 2);
        const auto* segment = SingleResult(DO(engine, "query --interactive --in seg_single __segment:2"));
        CHECK(Contains(Json::AsString(Json::Get(segment, S("path"))), S("seg_single/")));

        DO(engine, "click --in seg_multi __segment:2 --wait");
        CHECK(ControlsNavigationApp::SegMulti[0] && !ControlsNavigationApp::SegMulti[1] && ControlsNavigationApp::SegMulti[2]);
        DO(engine, "click --in seg_multi __segment:0 --wait");
        CHECK(!ControlsNavigationApp::SegMulti[0] && ControlsNavigationApp::SegMulti[2]);

        DO(engine, "assert v_slider.vertical == true");
        DO(engine, "assert v_range.vertical == true");
        CHECK(QueryBorderDim(engine, S("v_slider"), S("height")) > QueryBorderDim(engine, S("v_slider"), S("width")));
        DO(engine, "click v_slider --wait");
        const u64 afterClickVal = QueryNumber(engine, S("query v_slider --fields data"), { S("data"), S("value") });
        DO(engine, "key arrow-up --wait");
        const u64 afterUpVal = QueryNumber(engine, S("query v_slider --fields data"), { S("data"), S("value") });
        CHECK(afterUpVal > afterClickVal);

        const auto* range = SingleResult(DO(engine, "query v_range --interactive --depth 0"));
        CHECK(Json::AsBool(Json::Get(range, S("vertical"))));
        CHECK(Json::AsUInt(Json::Get(range, S("min")), UINT32_MAX) == 0);
        const auto* low = Json::Get(range, S("lowOffset"));
        const auto* high = Json::Get(range, S("highOffset"));
        const u32 travel = Json::AsUInt(Json::Get(range, S("travel")));
        const u32 x = Json::AsUInt(Json::Get(low, S("x")), UINT32_MAX);
        const u32 y = Json::AsUInt(Json::Get(low, S("y")));
        if (!CHECK(travel && x != UINT32_MAX && y > Json::AsUInt(Json::Get(high, S("y")), UINT32_MAX))) return;

        SChar command[128];
        SStr_Format(command, S("drag v_range --offset %u,%u --by 0,-%u --wait"), x, y, travel / 2);
        Do(engine, command, __LINE__);
        DO(engine, "assert v_range.low >= 69");
        DO(engine, "assert v_range.low <= 71");
        DO(engine, "assert v_range.high == 80");
    }

    static void CheckToolbarAndFallbackLayout(Automation::Engine* engine)
    {
        CHECK(QueryBorderDim(engine, S("tb_sep"), S("width")) > QueryBorderDim(engine, S("tb_sep"), S("height")));

        DO(engine, "assert img_fallback.ready == false");
        const Json::Value* imgInk = Automation::Result(DO(engine, "ink img_fallback"));
        CHECK(imgInk && Json::AsUInt(Json::Get(Json::Get(imgInk, S("bounds")), S("width")), 0) > 0);
        DO(engine, "assert av_fallback.initials == AL");
    }

    static void CheckLinkNavigation(Automation::Engine* engine)
    {
        DO(engine, "click tb_b --wait");
        DO(engine, "key tab --wait");
        DO(engine, "assert rt.focusedLink == 0");
        DO(engine, "key enter --wait");
        CHECK(ControlsNavigationApp::RichClicked == 0);
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert rt.focusedLink == 1");
        DO(engine, "key enter --wait");
        CHECK(ControlsNavigationApp::RichClicked == 1);
    }

    static void CheckCollapsibleLayouts(Automation::Engine* engine)
    {
        UI::SplitView::ToggleCollapse(ControlsNavigationApp::Split, 0);
        DO(engine, "wait --frames 2");
        DO(engine, "assert sv.collapsedPane == 0");
        CHECK(UI::SplitView::IsCollapsed(ControlsNavigationApp::Split, 0));
        DO(engine, "click --count 2 --in sv __handle --wait");
        DO(engine, "assert sv.collapsedPane == null");
        CHECK(!UI::SplitView::IsCollapsed(ControlsNavigationApp::Split, 0));

        CHECK(QueryBorderDim(engine, S("gcell:0"), S("width")) == 100);
        CHECK(QueryBorderDim(engine, S("gcell:1"), S("width")) == 100);
        CHECK(QueryBorderDim(engine, S("gcell:2"), S("width")) == 100);

        DO(engine, "assert bc.collapsedCount == 2");
        DO(engine, "click --in bc __ellipsis --wait");
        CHECK(ControlsNavigationApp::BreadcrumbOverflow);
        DO(engine, "click --in bc __crumb:0 --wait");
        CHECK(ControlsNavigationApp::BreadcrumbClicked == 0);
    }

    void Controls_KeyboardAndPointerNavigation_RespectOrientationAndCollapsedLayout()
    {
        Session* app = OpenFor<ControlsNavigationApp>({ 760, 560 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 3");

        CheckSegmentAndSliderNavigation(engine);
        CheckToolbarAndFallbackLayout(engine);
        CheckLinkNavigation(engine);
        CheckCollapsibleLayouts(engine);

        Close(app);
    }

    struct PaginationStepperApp
    {
        static inline u32 Page = 1;
        static inline u32 ActiveStep = 1;
        static inline i32 LastStepClick = -1;
        static inline bool AllowFuture = false;

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(14));

            const Pagination::Result p = Pagination::Build(S("pager"), Page, 10, Pagination::Options{}.ShowEdges());
            if (p.Changed) Page = p.Page;

            const Pagination::Result compact = Pagination::Build(S("compact_pager"), Page, 10, Pagination::Options{}.Compact());
            if (compact.Changed) Page = compact.Page;

            const Stepper::Item steps[3] = {
                { .Label = SString_Literal(arena, S("Account")), .Description = SString_Literal(arena, S("Create login")) },
                { .Label = SString_Literal(arena, S("Profile")), .Description = SString_Literal(arena, S("Add details")) },
                { .Label = SString_Literal(arena, S("Finish")), .Description = SString_Literal(arena, S("Confirm")) },
            };
            const Stepper::Result sr = Stepper::Build(S("stepper"), steps, 3, ActiveStep,
                Stepper::Options{}.Interactive().AllowFutureNavigation(AllowFuture));
            if (sr.Clicked >= 0)
            {
                LastStepClick = sr.Clicked;
                ActiveStep = (u32)sr.Clicked;
            }

            const Stepper::Item vSteps[2] = {
                { .Label = SString_Literal(arena, S("Build")), .State = Stepper::StepState::Completed },
                { .Label = SString_Literal(arena, S("Deploy")), .State = Stepper::StepState::Error },
            };
            Stepper::Build(S("vstepper"), vSteps, 2, 1, Stepper::Options{}.Column());

            EndContainer();
        }
    };

    void PaginationAndStepper_Navigation_PreserveGeometryAndRestrictFutureSteps()
    {
        PaginationStepperApp::Page = 1;
        PaginationStepperApp::ActiveStep = 1;
        PaginationStepperApp::LastStepClick = -1;
        PaginationStepperApp::AllowFuture = false;

        Session* app = OpenFor<PaginationStepperApp>({ 720, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        DO(engine, "assert pager.page == 1");
        DO(engine, "assert pager.pageCount == 10");
        DO(engine, "assert compact_pager.compact == true");
        DO(engine, "assert __summary.text == \"1 / 10\"");
        DO(engine, "click __next --in pager --wait");
        CHECK(PaginationStepperApp::Page == 2);
        DO(engine, "click __last --in pager --wait");
        CHECK(PaginationStepperApp::Page == 10);
        DO(engine, "click __first --in pager --wait");
        CHECK(PaginationStepperApp::Page == 1);
        const auto nextX = [&] { return QueryNumber(engine, S("query --path root/pager/__next --fields geometry.border"), { S("geometry"), S("border"), S("x") }); };
        const u64 nextXPage1 = nextX();
        DO(engine, "click __page:5 --in pager --wait");
        CHECK(PaginationStepperApp::Page == 5);

        DO(engine, "assert __ellipsis:0 exists");
        DO(engine, "assert __ellipsis:1 exists");

        CHECK(nextX() == nextXPage1);

        DO(engine, "assert stepper.activeStep == 1");
        DO(engine, "assert --path root/stepper/__step:0 .data.state == completed");
        DO(engine, "assert --path root/stepper/__step:1 .data.state == active");
        DO(engine, "assert --path root/stepper/__step:2 .data.state == pending");
        DO(engine, "assert vstepper.vertical == true");
        DO(engine, "assert --path root/vstepper/__step:1 .data.state == error");

        const auto step1X = [&] { return QueryNumber(engine, S("query --path root/stepper/__step:1 --fields geometry.border"), { S("geometry"), S("border"), S("x") }); };
        const auto step1W = [&] { return QueryNumber(engine, S("query --path root/stepper/__step:1 --fields geometry.border"), { S("geometry"), S("border"), S("width") }); };
        const u64 xBefore = step1X();
        const u64 wBefore = step1W();
        FAILS(engine, "click --path root/stepper/__step:2", "unsupported_target");
        DO(engine, "click --path root/stepper/__step:0 --wait");
        CHECK(PaginationStepperApp::ActiveStep == 0 && PaginationStepperApp::LastStepClick == 0);
        CHECK(step1X() == xBefore && step1W() == wBefore);

        PaginationStepperApp::AllowFuture = true;
        DO(engine, "wait --frames 1");
        DO(engine, "click --path root/stepper/__step:2 --wait");
        CHECK(PaginationStepperApp::ActiveStep == 2 && PaginationStepperApp::LastStepClick == 2);
        CHECK(step1X() == xBefore && step1W() == wBefore);

        Close(app);
    }
}
