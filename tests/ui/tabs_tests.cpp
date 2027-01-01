#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct TabsRailCollapseApp
    {
        static inline UI::Tabs::State* Rail = nullptr;
        static inline bool Collapsed = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Rail = UI::Tabs::MakeState();
            Collapsed = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Rail); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("collapse"), SString_Literal(frame, S("Collapse"))).Activated()) Collapsed = !Collapsed;
                UI::Tabs::Item items[2] = {};
                items[0].Label = SString_Literal(frame, S("Home"));
                items[0].StableID = 1;
                items[0].Icon = UI::IconId::Home;
                items[1].Label = SString_Literal(frame, S("Settings"));
                items[1].StableID = 2;
                items[1].Icon = UI::IconId::Settings;
                UI::Tabs::Begin(S("rail"), Rail,
                    UI::Tabs::Options{}.Orientation(UI::Tabs::Orientation::Vertical).Collapsed(Collapsed).AutoExpandOnHover(false));
                UI::Tabs::BuildBar(Rail, items, 2, 0);
                UI::Tabs::BeginContent(Rail, S("content"));
                UI::Tabs::EndContent(Rail);
                UI::Tabs::End(Rail);
            }
            UI::EndContainer();
        }
    };

    void Tabs_RailCollapse_SwapsLabelsAtMidpoint()
    {
        Session* app = OpenFor<TabsRailCollapseApp>({ 640, 480 }, false);

        const SChar* width = S("query __tabs_bar --fields geometry.border");
        DO(app->Engine, "wait");
        const u64 expanded = QueryNumber(app->Engine, width, { S("geometry"), S("border"), S("width") });
        CHECK(QueryCount(app->Engine, S("query __label")) == 2);
        DO(app->Engine, "click collapse");

        u64 widths[120] = {};
        bool labels[120] = {};
        bool fading = false;
        u32 frames = 0;
        for (; frames < 120; ++frames)
        {
            DO(app->Engine, "step 1");
            widths[frames] = QueryNumber(app->Engine, width, { S("geometry"), S("border"), S("width") });
            labels[frames] = QueryCount(app->Engine, S("query __label")) > 0;
            if (labels[frames])
            {
                const auto* label = SingleResult(DO(app->Engine, "query --in __tabs_item:1 --id __label --fields color"));
                const u8 alpha = JsonColor(Json::Get(label, S("color"))).A;
                fading |= alpha > 0 && alpha < 255;
            }
            if (frames && widths[frames] == widths[frames - 1] && !labels[frames]) break;
        }
        const u64 collapsed = widths[frames < 120 ? frames : 119];
        CHECK(expanded != UINT64_MAX && collapsed < expanded);
        bool labelsWhileWide = false, iconsWhileNarrowing = false;
        for (u32 i = 0; i < frames && i < 120; ++i)
        {
            const bool wide = widths[i] * 2 > expanded + collapsed;
            if (wide && labels[i]) labelsWhileWide = true;
            if (!wide && widths[i] > collapsed && !labels[i]) iconsWhileNarrowing = true;
        }
        CHECK(labelsWhileWide && iconsWhileNarrowing && fading);
        Close(app);
    }

    struct TabsOptionsApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::Options Options = {};
        static inline UI::ElementOptions Page = {};
        static inline UI::Tabs::BarResult Bar = {};
        static inline u32 First = 0;
        static inline i32 Active = 0;
        static inline Physical::Point Probe = {};
        static inline UI::Tabs::HitTestResult Hit = {};
        static inline bool Activated = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            Options = UI::Tabs::Options{}.ShowCloseButtons().ShowNewTabButton().AllowReorder();
            Page = {};
            First = 0;
            Active = 0;
            Probe = {};
            Activated = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static f64 PageOpacity(Automation::Engine* engine)
        {
            const auto* page = SingleResult(DO(engine, "query __tabs_transition --fields style.opacity"));
            return Json::AsNumber(Json::Get(Json::Get(page, S("style")), S("opacity")));
        }

        static void Build()
        {
            UI::Tabs::Item items[] = {
                { .Label = SString_Literal(UI::GetArena(), S("  \U0001F4C1 Files")), .StableID = 1 },
                { .StableID = 2 },
            };
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("strip"), Strip, Options);
            Bar = UI::Tabs::BuildBar(Strip, items + First, 2 - First, Active);
            Hit = UI::Tabs::HitTestBar(Strip, Probe);
            Activated |= Bar.ClickedIndex >= 0 || Bar.ClosedIndex >= 0 || Bar.NewTabClicked;
            UI::Tabs::BeginContent(Strip, S("page"), Page);
            Activated |= UI::Button::Build(S("action"), SString_Literal(UI::GetArena(), S("Run"))).Activated();
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void Tabs_ModelChanges_ReflowWithoutKeepingClosedTargets()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        auto* engine = app->Engine;
        App::Options.ShowNewTabDivider(false);
        App::Options.Content.Transition = UI::Tabs::PageTransition::SlideFade;
        DO(engine, "step 2");
        const Physical::Rect first = QueryBorderBox(engine, S("__tabs_item:1"));
        const Physical::Rect second = QueryBorderBox(engine, S("__tabs_item:2"));
        const i32 plus = QueryBorderBox(engine, S("__tabs_newtab")).Left;
        App::Probe = { first.Left + 2, (first.Top + first.Bottom) / 2 };
        App::First = 1;
        DO(engine, "step 2");
        DO(engine, "assert strip count == 1");
        CHECK(QueryCount(engine, S("query __tabs_item:1")) == 0);
        CHECK(QueryCount(engine, S("query __tabs_close")) == 1);
        CHECK(App::Hit.Index == -1 && App::Hit.OnBar);
        DO(engine, "assert __tabs_transition geometry.transform.translateX == 0");
        DO(engine, "assert __tabs_transition style.opacity < 1");
        const Physical::Rect moving = QueryBorderBox(engine, S("__tabs_item:2"));
        CHECK(first.Left < moving.Left && moving.Left < second.Left);
        CHECK(QueryBorderBox(engine, S("__tabs_newtab")).Left - moving.Right == plus - second.Right);
        App::Probe.X = moving.Left + 4;
        DO(engine, "step 1");
        CHECK(App::Hit.Index == 0);
        const i32 interrupted = QueryBorderBox(engine, S("__tabs_item:2")).Left;
        App::First = 0;
        DO(engine, "step 1");
        const i32 reversing = QueryBorderBox(engine, S("__tabs_item:2")).Left;
        CHECK(first.Left < reversing && reversing <= interrupted);
        DO(engine, "step 1");
        CHECK(QueryBorderBox(engine, S("__tabs_item:2")).Left > reversing);
        DO(engine, "wait");
        App::First = 1;
        DO(engine, "step 1");
        DO(engine, "wait");
        CHECK(QueryBorderBox(engine, S("__tabs_item:2")).Left == first.Left);

        App::First = 0;
        DO(engine, "step 3");
        DO(engine, "assert __tabs_item:1 style.opacity > 0");
        DO(engine, "assert __tabs_item:1 style.opacity < 1");
        const i32 opening = QueryBorderBox(engine, S("__tabs_item:2")).Left;
        CHECK(first.Left < opening && opening < second.Left);
        DO(engine, "prefer motion reduced");
        DO(engine, "assert __tabs_item:1 style.opacity == 1");
        CHECK(QueryBorderBox(engine, S("__tabs_newtab")).Left == plus);
        App::First = 1;
        DO(engine, "step 1");
        CHECK(QueryBorderBox(engine, S("__tabs_item:2")).Left == first.Left);
        Close(app);
    }

    void Tabs_RapidSelection_ReversesWithoutRestartingFade()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        auto* engine = app->Engine;
        App::Options.Content.Transition = UI::Tabs::PageTransition::SlideFade;
        App::Active = 1;
        DO(engine, "step 3");
        DO(engine, "assert __tabs_transition geometry.transform.translateX > 0");
        const auto before = App::PageOpacity(engine);
        App::Active = 0;
        DO(engine, "step 1");
        DO(engine, "assert __tabs_transition geometry.transform.translateX < 0");
        CHECK(App::PageOpacity(engine) > before);
        DO(engine, "wait");
        CHECK(App::PageOpacity(engine) == 1);
        Close(app);
    }

    void Tabs_PageFade_UsesCustomDurationAndKeepsRailStationary()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        auto* engine = app->Engine;
        App::Options.Orientation(UI::Tabs::Orientation::Vertical);
        App::Options.Content.Transition = UI::Tabs::PageTransition::Fade;
        App::Options.Content.DurationMs = 200;
        DO(engine, "step 2");
        CHECK(App::PageOpacity(engine) == 1);
        App::Active = 1;
        DO(engine, "step 1");
        CHECK(fabs(App::PageOpacity(engine) - 0.6) < 0.001);
        DO(engine, "assert __tabs_transition geometry.transform.translateY == 0");
        App::Active = 0;
        DO(engine, "step 1 --delta-us 100000");
        CHECK(fabs(App::PageOpacity(engine) - 0.9) < 0.001);
        DO(engine, "step 1 --delta-us 100000");
        CHECK(App::PageOpacity(engine) == 1);
        Close(app);
    }

    void Tabs_DefaultPageSwitch_IsInstantWhileStripAnimates()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        auto* engine = app->Engine;
        App::Options.Tab.TextColor = Color(0, 0, 0);
        App::Options.Tab.ActiveTextColor = Color(255, 255, 255);
        App::Active = 1;
        DO(engine, "step 3");
        CHECK(App::PageOpacity(engine) == 1);
        DO(engine, "assert __tabs_transition geometry.transform.translateX == 0");
        const auto* label = SingleResult(DO(engine, "query --in __tabs_item:1 --id __label --fields color"));
        const Color mid = JsonColor(Json::Get(label, S("color")));
        CHECK(mid.R > 0 && mid.R < 255);
        App::Active = 0;
        DO(engine, "step 1");
        DO(engine, "wait");
        DO(engine, "assert --in __tabs_item:1 --id __label color == #ffffffff");
        Close(app);
    }

    void Tabs_TransitionsDisabled_TearOutMovesTheStripImmediately()
    {
        Session* app = OpenFor<TabsOptionsApp>({ 640, 480 }, false);
        auto* engine = app->Engine;
        TabsOptionsApp::Options.AllowTearOut().AnimateTransitions(false);
        DO(engine, "step 2");
        const auto tab = QueryBox(engine, S("__tabs_item:1"));
        const Physical::Point start{ tab.X + tab.Width / 2, tab.Y + tab.Height / 2 };
        Pointer(engine, S("move"), start);
        Pointer(engine, S("down"), start);
        Pointer(engine, S("move"), { start.X + 10, start.Y });
        DO(engine, "step 1");
        Pointer(engine, S("move"), { start.X, start.Y + 100 });
        DO(engine, "step 1");
        DO(engine, "assert __tabs_item:1 style.opacity == 0");
        DO(engine, "assert __tabs_newtab_group geometry.transform.translateX < 0");
        Pointer(engine, S("move"), start);
        DO(engine, "step 1");
        DO(engine, "assert __tabs_item:1 style.opacity == 1");
        DO(engine, "assert __tabs_newtab_group geometry.transform.translateX == 0");
        Pointer(engine, S("up"), start);
        Close(app);
    }

    void Tabs_InteractionOverrides_RespectContentAndBarBoundaries()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        App::Options.Disabled();
        DO(engine, "step 2");
        FAILS(engine, "click action", "disabled_target");
        FAILS(engine, "click __tabs_item:1", "disabled_target");
        FAILS(engine, "click __tabs_newtab", "disabled_target");
        DO(engine, "key --action tabs.close");
        CHECK(!App::Activated);

        App::Options.Disabled(false).Opacity(0.5f).Clickable(false).Hoverable(false);
        DO(engine, "step 2");
        DO(engine, "assert strip style.opacity == 0.5");
        DO(engine, "assert __tabs_item:1 reorderable == false");
        for (const auto* id : { S("__tabs_item:2"), S("--id __tabs_close --in __tabs_item:1"), S("__tabs_newtab") })
        {
            const Physical::Rect box = QueryBorderBox(engine, id);
            const Physical::Point at{ (box.Left + box.Right) / 2, (box.Top + box.Bottom) / 2 };
            Pointer(engine, S("move"), at);
            Pointer(engine, S("down"), at);
            Pointer(engine, S("up"), at);
        }
        CHECK(!App::Activated);
        DO(engine, "click action --wait");
        CHECK(App::Activated);
        Close(app);
    }

    void Tabs_CollapsedRail_PreservesInitialsAndNewButtonExtent()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        App::Options.Orientation(UI::Tabs::Orientation::Vertical).Collapsed().AutoExpandOnHover(false);
        DO(app->Engine, "step 3");
        DO(app->Engine, "assert --in __tabs_item:1 --id __glyph text == \U0001F4C1");
        DO(app->Engine, "assert --in __tabs_item:2 --id __glyph text == ?");
        const Physical::Rect button = QueryBorderBox(app->Engine, S("__tabs_newtab"));
        CHECK(button.Bottom > button.Top && App::Bar.Geometry.ContentEnd == button.Bottom);
        const Physical::Rect item = QueryBorderBox(app->Engine, S("__tabs_item:1"));
        CHECK(button.Left == item.Left && button.Right == item.Right);
        CHECK(button.Bottom - button.Top == item.Bottom - item.Top);
        App::Options.AutoExpandOnHover().Hoverable(false);
        DO(app->Engine, "hover __tabs_item:1");
        DO(app->Engine, "step 20");
        CHECK(QueryCount(app->Engine, S("query __glyph")) == 2);
        Close(app);
    }

    void Tabs_HoverSurfaces_MatchActiveTabHeight()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        for (auto size : { UI::ComponentSize::Small, UI::ComponentSize::Medium, UI::ComponentSize::Large })
        {
            App::Options._Size = size;
            DO(engine, "step 2");
            const Physical::Rect active = QueryBorderBox(engine, S("__tabs_item:1"));
            const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:2"));
            const Physical::Rect add = QueryBorderBox(engine, S("__tabs_newtab"));
            const auto metrics = UI::GetControlMetrics(size);
            CHECK(active.Bottom - active.Top == (i32)metrics.Height.Value);
            CHECK(tab.Left - active.Right == metrics.Padding.Top);
            CHECK(QueryBorderBox(engine, S("page")).Top - active.Bottom == metrics.Padding.Top);
            CHECK(add.Right - add.Left == active.Bottom - active.Top);
            CHECK(add.Left > tab.Right);
            const Color background = InkAt(engine, add.Right + 2, active.Top);
            auto checkHover = [&](Physical::Rect box)
            {
                CHECK(box.Top == active.Top && box.Bottom == active.Bottom);
                const i32 x = (box.Left + box.Right) / 2;
                const Color hover = InkAt(engine, x, active.Top);
                CHECK(hover != background);
                CHECK(InkAt(engine, x, active.Bottom - 1) == hover);
                CHECK(InkAt(engine, x, active.Bottom) == background);
                const i32 y = (box.Top + box.Bottom) / 2;
                CHECK(InkAt(engine, box.Left - 1, y) == background);
                CHECK(InkAt(engine, box.Right, y) == background);
            };
            DO(engine, "hover __tabs_item:2 --wait");
            checkHover(tab);
            DO(engine, "hover __tabs_newtab --wait");
            checkHover(add);
        }
        const Physical::Rect add = QueryBorderBox(engine, S("__tabs_newtab"));
        const Physical::Point edge{ add.Left + 1, (add.Top + add.Bottom) / 2 };
        Pointer(engine, S("move"), edge);
        Pointer(engine, S("down"), edge);
        Pointer(engine, S("up"), edge);
        CHECK(App::Activated);
        Close(app);
    }

    void Tabs_DetachedOverlays_InsetFillWithoutShrinkingHitArea()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        App::Options.ShowCoverStrip(false);
        DO(engine, "step 2");
        const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:2"));
        const i32 x = (tab.Left + tab.Right) / 2;
        const i32 y = (tab.Top + tab.Bottom) / 2;
        const Physical::Point rim{ tab.Left, y };
        const Color background = InkAt(engine, x, tab.Top - 1);
        Color previous = background;
        for (const auto* action : { S("move"), S("down") })
        {
            Pointer(engine, action, rim);
            DO(engine, "wait");
            const Color fill = InkAt(engine, x, tab.Top + 1);
            CHECK(fill != previous);
            previous = fill;
            CHECK(InkAt(engine, x, tab.Bottom - 2) == fill);
            CHECK(InkAt(engine, tab.Left + 1, y) == fill);
            CHECK(InkAt(engine, tab.Right - 2, y) == fill);
            CHECK(InkAt(engine, x, tab.Top) == background);
            CHECK(InkAt(engine, x, tab.Bottom - 1) == background);
            CHECK(InkAt(engine, tab.Left, y) == background);
            CHECK(InkAt(engine, tab.Right - 1, y) == background);
        }
        Pointer(engine, S("up"), rim);
        CHECK(App::Activated);
        Close(app);
    }

    void Tabs_CloseButton_FollowsTheTabCorner()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        App::Options.Small();
        for (i32 percent : { 100, 200, 320 })
        {
            CHECK(UI::Settings::SetRoundnessPercent(percent));
            DO(engine, "step 2");
            const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:2"));
            const Physical::Rect close = QueryBorderBox(engine, S("--in __tabs_item:2 --id __tabs_close"));
            const auto radius = [&](const SChar* target) {
                const auto* result = SingleResult(Do(engine, target, __LINE__));
                return (i32)Json::AsNumber(Json::Get(Json::Get(result, S("style")), S("borderRadius")));
            };
            const i32 gap = max(tab.Right - close.Right, close.Top - tab.Top);
            CHECK(gap > 0);
            CHECK(radius(S("query --in __tabs_item:2 --id __tabs_close --fields style.borderRadius"))
                  == min(radius(S("query __tabs_item:2 --fields style.borderRadius")) - gap, (close.Bottom - close.Top + 1) / 2));
        }
        App::Options.CloseButton.BorderRadius = UI::BorderRadius(1);
        DO(engine, "step 2");
        DO(engine, "assert --in __tabs_item:2 --id __tabs_close style.borderRadius == 1");
        Close(app);
    }

    void Tabs_PageColors_MatchSelectionUnlessOverridden()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        const Color fill(0x314457), edge(0x8cb3da);
        App::Page.BackgroundColor(fill).BorderColor(edge);
        for (bool attached : { true, false })
        {
            App::Options.ShowCoverStrip(attached);
            DO(engine, "step 2");
            const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:1"));
            const Physical::Rect page = QueryBorderBox(engine, S("page"));
            const i32 x = (tab.Left + tab.Right) / 2;
            CHECK(InkAt(engine, x, tab.Top + 3) == fill);
            CHECK(InkAt(engine, x, tab.Top) == edge);
            CHECK(InkAt(engine, x, page.Top) == (attached ? fill : edge));
            CHECK(page.Top > tab.Bottom);
            if (attached)
            {
                for (i32 y = tab.Bottom; y < page.Top; ++y) CHECK(InkAt(engine, x, y) == fill);
            }
            else
            {
                CHECK(page.Top - tab.Bottom == UI::Sp(6));
                CHECK(InkAt(engine, x, tab.Bottom - 1) == edge);
            }
        }
        App::Options.Tab.ActiveBackgroundColor = Color(0x632420);
        App::Options.Tab.ActiveBorderColor = Color(0x8d4640);
        App::Options.Bar.Gap = 9;
        CHECK(UI::Settings::SetRoundnessPercent(0));
        DO(engine, "step 2");
        const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:1"));
        CHECK(InkAt(engine, tab.Left, tab.Top) == *App::Options.Tab.ActiveBorderColor);
        CHECK(InkAt(engine, tab.Left + 3, tab.Top + 3) == *App::Options.Tab.ActiveBackgroundColor);
        CHECK(QueryBorderBox(engine, S("__tabs_item:2")).Left - tab.Right == 9);
        Close(app);
    }

    struct TabsRailScrollApp
    {
        static constexpr u32 c_count = 8;
        static inline UI::Tabs::State* Rail = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Rail = UI::Tabs::MakeState(); }
        static void Shutdown() { UI::Tabs::ReleaseState(Rail); }

        static void Build()
        {
            UI::Tabs::Item items[c_count] = {};
            for (u32 i = 0; i < c_count; ++i)
            {
                items[i].Label = SString_Literal(UI::GetArena(), S("Tab"));
                items[i].StableID = i + 1;
            }
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("rail"), Rail, UI::Tabs::Options{}.Orientation(UI::Tabs::Orientation::Vertical).Height(UI::SizePixels(160)));
            UI::Tabs::BuildBar(Rail, items, c_count, c_count - 1);
            UI::Tabs::BeginContent(Rail, S("content"));
            UI::Tabs::EndContent(Rail);
            UI::Tabs::End(Rail);
            UI::EndContainer();
        }
    };

    void Tabs_ScrolledRail_AlignsOutlineWithViewport()
    {
        using App = TabsRailScrollApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "step 3");
        DO(app->Engine, "wait");

        const u64 scrolled = QueryNumber(app->Engine, S("query --path root/rail/__tabs_bar/__tabs_scroll --fields scroll"), { S("scroll"), S("y") });
        CHECK(scrolled != UINT64_MAX && scrolled > 4);
        const Physical::Rect tab = QueryBorderBox(app->Engine, S("__tabs_item:8"));
        auto colorAt = [&](i32 y) { return InkAt(app->Engine, (tab.Left + tab.Right) / 2, y); };
        const Color inside = colorAt(tab.Top + 4);
        const Color outside = colorAt(tab.Bottom + 3);
        CHECK(inside != outside);
        for (i32 edge : { tab.Top, tab.Bottom })
        {
            CHECK(colorAt(edge) != inside && colorAt(edge) != outside);
            CHECK(colorAt(edge + (i32)scrolled) == outside);
        }
        const Physical::Rect view = QueryBorderBox(app->Engine, S("__tabs_scroll"));
        const Color pageEdge = InkAt(app->Engine, tab.Right, view.Top + 4);
        DO(app->Engine, "scroll __tabs_scroll --by 0,-14 --wait");
        CHECK(QueryBorderBox(app->Engine, S("__tabs_item:8")).Bottom > view.Bottom);
        CHECK(InkAt(app->Engine, tab.Left, view.Bottom + 1) == outside);
        CHECK(InkAt(app->Engine, tab.Right, view.Bottom + 1) == pageEdge);
        Close(app);
    }

    template <u32 Count, bool Divider, u32 Active>
    struct TabsNewButtonApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::HitTestResult NewTabHit = {};
        static inline bool Disabled = false;
        static inline bool Handled = false;
        static inline UI::Tabs::Item Items[Count] = {};
        static inline u32 Open = 0;

        static void Initialize(SArena* arena, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            NewTabHit = {};
            Disabled = Handled = false;
            Open = Count;
            for (u32 i = 0; i < Count; ++i)
                Items[i] = { .Label = SString_Literal(arena, S("Tab")), .StableID = i + 1 };
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Disabled(Disabled));
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.ShowCoverStrip(false).ShowCloseButtons().CloseOnMiddleClick()
                .ShowNewTabButton().ShowNewTabDivider(Divider));
            UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Strip, Items, Open, min((i32)Active, (i32)Open - 1));
            if (bar.ClosedIndex >= 0)
            {
                for (u32 i = (u32)bar.ClosedIndex + 1; i < Open; ++i) Items[i - 1] = Items[i];
                --Open;
            }
            if (bar.ClickedIndex >= 0 || bar.ClosedIndex >= 0 || bar.NewTabClicked) Handled = true;
            if (bar.Geometry.ContentEnd > bar.Geometry.List.Left)
                NewTabHit = UI::Tabs::HitTestBar(Strip, { bar.Geometry.ContentEnd - 2, bar.Geometry.List.Bottom - UI::ControlMinHeight().Value / 2 });
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void Tabs_StationaryMiddleClick_SchedulesExitAnimation()
    {
        Session* app = OpenFor<TabsNewButtonApp<3, true, 0>>({ 640, 480 }, false);
        auto* engine = app->Engine;
        DO(engine, "hover __tabs_item:2 --wait");
        const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:2"));
        const Physical::Point at{ (tab.Left + tab.Right) / 2, (tab.Top + tab.Bottom) / 2 };
        Pointer(engine, S("down"), at, S("middle"));
        DO(engine, "wait");
        Pointer(engine, S("up"), at, S("middle"));
        CHECK(Host::GetLastOutput(app->Host).Reasons & UI::FrameReason::Layout);
        DO(engine, "step 1");
        DO(engine, "assert strip count == 2");
        DO(engine, "assert __tabs_exit:2");
        DO(engine, "wait");
        DO(engine, "assert __tabs_exit:2 missing");
        Close(app);
    }

    void Tabs_ConsecutiveCloses_KeepTheNextButtonUnderThePointer()
    {
        for (bool overflow : { false, true })
        {
            Session* app = overflow ? OpenFor<TabsNewButtonApp<9, true, 8>>({ 800, 480 }, true)
                                    : OpenFor<TabsNewButtonApp<6, true, 0>>({ 800, 480 }, false);
            auto* engine = app->Engine;
            DO(engine, "wait");
            const Physical::Rect target = QueryBorderBox(engine, S("--id __tabs_close --in __tabs_item:3"));
            const Physical::Point at{ (target.Left + target.Right) / 2, (target.Top + target.Bottom) / 2 };
            Pointer(engine, S("move"), at);
            for (const auto* next : { S("--id __tabs_close --in __tabs_item:4"), S("--id __tabs_close --in __tabs_item:5") })
            {
                Pointer(engine, S("down"), at);
                Pointer(engine, S("up"), at);
                DO(engine, "wait");
                const Physical::Rect button = QueryBorderBox(engine, next);
                CHECK(button.Left == target.Left && button.Top == target.Top);
            }
            CHECK(QueryCount(engine, S("query __tabs_item:3")) == 0);
            CHECK(QueryCount(engine, S("query __tabs_item:4")) == 0);
            Pointer(engine, S("move"), { at.X, 200 });
            DO(engine, "wait");
            CHECK(QueryBorderBox(engine, S("--id __tabs_close --in __tabs_item:5")).Left > target.Left);
            DO(engine, "assert __tabs_scroll scroll.x == 0");
            Close(app);
        }
    }

    void Tabs_CloseAtViewportEdge_DoesNotScrollToTheOldSlot()
    {
        Session* app = OpenFor<TabsNewButtonApp<9, true, 6>>({ 800, 480 }, false);
        auto* engine = app->Engine;
        DO(engine, "wait");
        const Physical::Rect target = QueryBorderBox(engine, S("--id __tabs_close --in __tabs_item:7"));
        DO(engine, "click --in __tabs_item:7 --id __tabs_close --wait");
        DO(engine, "assert strip activeKey == 8");
        DO(engine, "assert __tabs_scroll scroll.x == 0");
        CHECK(QueryBorderBox(engine, S("--id __tabs_close --in __tabs_item:8")).Left == target.Left);
        Close(app);
    }

    void Tabs_DisabledParent_RejectsShortcuts()
    {
        using App = TabsNewButtonApp<2, false, 0>;
        Session* app = OpenFor<App>();
        App::Disabled = true;
        DO(app->Engine, "step 2");
        DO(app->Engine, "key --action tabs.next");
        DO(app->Engine, "key --action tabs.close");
        DO(app->Engine, "key --action tabs.new");
        CHECK(!App::Handled);
        App::Disabled = false;
        DO(app->Engine, "key --action tabs.next");
        CHECK(App::Handled);
        Close(app);
    }

    template <u32 Count, bool Divider = false, u32 Active = 0>
    static void CheckNewTabFollowsTabs(bool overflows)
    {
        using App = TabsNewButtonApp<Count, Divider, Active>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "step 2");

        SChar lastTab[64] = {};
        SStr_Format(lastTab, S("__tabs_item:%u"), Count);
        auto* engine = app->Engine;
        const Physical::Rect list = QueryBorderBox(engine, S("__tabs_scroll"));
        const Physical::Rect last = QueryBorderBox(engine, lastTab);
        const Physical::Rect button = QueryBorderBox(engine, S("__tabs_newtab"));
        const Physical::Rect bar = QueryBorderBox(engine, S("__tabs_bar"));
        CHECK((QueryNumber(engine, S("query __tabs_scroll --fields scroll"), { S("scroll"), S("overflowWidth") }) > 0) == overflows);
        CHECK(button.Top == last.Top && button.Bottom == last.Bottom);
        CHECK(button.Right - button.Left == button.Bottom - button.Top);
        CHECK(button.Right <= bar.Right);
        if (!overflows) CHECK(button.Right + 200 < bar.Right && list.Right == last.Right);
        if constexpr (Divider)
        {
            const Physical::Rect divider = QueryBorderBox(engine, S("__tabs_newtab_divider"));
            CHECK(divider.Left > list.Right && divider.Left - list.Right == button.Left - divider.Right);
            CHECK(divider.Bottom - divider.Top == 16);
            const i32 y = (button.Top + button.Bottom) / 2;
            const Color background = InkAt(engine, button.Right + 2, y);
            CHECK((InkAt(engine, divider.Left, y) == background) == (Active == Count - 1));
        }
        else
        {
            CHECK(QueryCount(engine, S("query __tabs_newtab_divider")) == 0);
            CHECK(button.Left - list.Right == UI::GetControlMetrics().Padding.Top);
        }
        CHECK(App::NewTabHit.Index == -1 && App::NewTabHit.OnBar);
        Close(app);
    }

    void Tabs_NewTabButton_FollowsLastTabWithinBar()
    {
        CheckNewTabFollowsTabs<2>(false);
        CheckNewTabFollowsTabs<2, true>(false);
        CheckNewTabFollowsTabs<12>(true);
        CheckNewTabFollowsTabs<12, true>(true);
        CheckNewTabFollowsTabs<2, true, 1>(false);
    }

    void Tabs_OverflowDivider_FollowsVisibleNeighbor()
    {
        Session* app = OpenFor<TabsNewButtonApp<12, true, 11>>();
        auto* engine = app->Engine;
        DO(engine, "step 3");
        const Physical::Rect button = QueryBorderBox(engine, S("__tabs_newtab"));
        const i32 x = QueryBorderBox(engine, S("__tabs_newtab_divider")).Left, y = (button.Top + button.Bottom) / 2;
        const Color background = InkAt(engine, button.Right + 2, y);
        CHECK(InkAt(engine, x, y) == background);
        DO(engine, "scroll __tabs_scroll --by 0,-2000 --wait");
        CHECK(QueryBorderBox(engine, S("__tabs_newtab")).Left == button.Left);
        CHECK(InkAt(engine, x, y) != background);
        Close(app);
    }

    static void CheckScrolledSelection(bool fade)
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>({ 320, 240 });
        auto* engine = app->Engine;
        const Color background(0x101010), fill(0xcc6644), edge(0xffdd99);
        App::Options.Bar.BackgroundColor = background;
        if (!fade) App::Options.Bar.OverflowFadeWidth = 0;
        App::Options.Tab.HorizontalMinWidth = UI::SizePixels(180);
        App::Options.Tab.HorizontalShrinkWidth = UI::SizePixels(180);
        App::Page.BackgroundColor(fill).BorderColor(edge);
        DO(engine, "step 3");
        const Physical::Rect view = QueryBorderBox(engine, S("__tabs_scroll"));
        const Physical::Rect plus = QueryBorderBox(engine, S("__tabs_newtab"));
        const i32 shoulderY = QueryBorderBox(engine, S("page")).Top - 1;
        auto checkClip = [&](i32 x, i32 inward)
        {
            const i32 width = fade ? UI::Sp(UI::Theme::Spacing::XL) : 0;
            for (i32 y : { view.Top, view.Top + 4, view.Bottom })
            {
                auto sample = [&](i32 inset) { return InkAt(engine, x + inward * inset, y); };
                const Color solid = y == view.Top ? edge : fill;
                CHECK(sample(-2) == background);
                CHECK(sample(width) == solid);
                if (fade)
                {
                    const Color middle = sample(width / 2);
                    CHECK(sample(0).R < middle.R && middle.R < solid.R);
                }
            }
        };

        CHECK(InkAt(engine, view.Left - 2, shoulderY) != background);
        DO(engine, "scroll __tabs_scroll --by 0,32 --wait");
        CHECK(QueryBorderBox(engine, S("__tabs_item:1")).Left < view.Left);
        checkClip(view.Left, 1);

        App::Active = 1;
        DO(engine, "step 3");
        CHECK(InkAt(engine, view.Right + 1, shoulderY) != background);
        DO(engine, "scroll __tabs_scroll --by 0,-32 --wait");
        CHECK(QueryBorderBox(engine, S("__tabs_item:2")).Right > view.Right);
        checkClip(view.Right - 1, -1);
        CHECK(QueryBorderBox(engine, S("__tabs_newtab")).Left == plus.Left);
        CHECK(!App::Activated);
        DO(engine, "click __tabs_newtab --wait");
        CHECK(App::Activated);
        Close(app);
    }

    void Tabs_PartiallyScrolledSelection_ClipsOutlineAndPageJoin()
    {
        CheckScrolledSelection(false);
        CheckScrolledSelection(true);
    }

    void Tabs_InactiveDividers_ToggleIndependentlyOfNewTabDivider()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        App::Active = -1;
        DO(engine, "step 2");
        const Physical::Rect first = QueryBorderBox(engine, S("__tabs_item:1"));
        const Physical::Rect second = QueryBorderBox(engine, S("__tabs_item:2"));
        const i32 x = (first.Right + second.Left) / 2, y = (first.Top + first.Bottom) / 2;
        const i32 divider = QueryBorderBox(engine, S("__tabs_newtab_divider")).Left;
        const Color background = InkAt(engine, x + 1, y);
        CHECK(InkAt(engine, x, y) != background);
        App::Options.ShowInactiveTabDividers(false);
        DO(engine, "step 2");
        CHECK(InkAt(engine, x, y) == background);
        CHECK(InkAt(engine, divider, y) != background);
        App::Options.ShowInactiveTabDividers().ShowNewTabDivider(false);
        DO(engine, "step 2");
        CHECK(InkAt(engine, x, y) != background);
        CHECK(QueryCount(engine, S("query __tabs_newtab_divider")) == 0);
        Close(app);
    }

    void Tabs_InactiveSeparator_HidesForTabAndCloseHover()
    {
        Session* app = OpenFor<TabsNewButtonApp<3, true, 0>>({ 640, 480 }, false);
        auto* engine = app->Engine;
        CHECK(UI::Settings::SetRoundnessPercent(320));
        DO(engine, "step 2");
        const Physical::Rect second = QueryBorderBox(engine, S("__tabs_item:2"));
        const Physical::Rect third = QueryBorderBox(engine, S("__tabs_item:3"));
        const i32 x = (second.Right + third.Left) / 2, y = (second.Top + second.Bottom) / 2;
        const Color background = InkAt(engine, x + 1, y);
        const Color seam = InkAt(engine, x, y);
        CHECK(seam != background);
        DO(engine, "hover __tabs_item:2");
        const Color fading = InkAt(engine, x, y);
        CHECK(fading != seam && fading != background);
        DO(engine, "wait");
        CHECK(InkAt(engine, x, y) == background);
        const Color hover = InkAt(engine, second.Left + 5, y);
        CHECK(hover != background);
        DO(engine, "hover --in __tabs_item:2 --id __tabs_close --wait");
        CHECK(InkAt(engine, x, y) == background);
        CHECK(InkAt(engine, second.Left + 5, y) == hover);
        DO(engine, "hover __tabs_newtab --wait");
        CHECK(InkAt(engine, x, y) != background);
        Close(app);
    }

    void Tabs_ActionPress_ScalesOnlyTheIcon()
    {
        Session* app = OpenFor<TabsNewButtonApp<2, true, 0>>({ 640, 480 }, false);
        auto* engine = app->Engine;
        const Physical::Rect button = QueryBorderBox(engine, S("__tabs_newtab"));
        const Physical::Point center{ (button.Left + button.Right) / 2, (button.Top + button.Bottom) / 2 };
        Pointer(engine, S("move"), center);
        Pointer(engine, S("down"), center);
        DO(engine, "step 2");
        DO(engine, "assert --in __tabs_newtab --id __icon geometry.transform.scaleX < 1");
        CHECK(QueryBorderBox(engine, S("__tabs_newtab")).Left == button.Left);
        Pointer(engine, S("up"), center);
        DO(engine, "wait");
        DO(engine, "assert --in __tabs_newtab --id __icon geometry.transform.scaleX == 1");
        DO(engine, "prefer motion reduced");
        Pointer(engine, S("down"), center);
        DO(engine, "assert --in __tabs_newtab --id __icon geometry.transform.scaleX == 1");
        Pointer(engine, S("up"), center);
        Close(app);
    }

    void Tabs_DragShadow_SoftensBothLayersAndPreservesTearOutFade()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        auto* engine = app->Engine;
        App::Options.AllowTearOut().ShowCoverStrip(false);
        DO(engine, "prefer theme light --wait");
        const auto tab = QueryBox(engine, S("__tabs_item:1"));
        const Physical::Point start{ tab.X + tab.Width / 2, tab.Y + tab.Height / 2 };
        Pointer(engine, S("move"), start);
        Pointer(engine, S("down"), start);
        const Physical::Point lifted{ start.X + 40, start.Y };
        Pointer(engine, S("move"), lifted);
        DO(engine, "step 30");
        const auto* item = SingleResult(DO(engine, "query __tabs_item:1 --fields style.boxShadow"));
        const auto* shadow = Json::Get(Json::Get(item, S("style")), S("boxShadow"));
        const u8 key = JsonColor(Json::Get(shadow, S("color"))).A;
        const u8 ambient = JsonColor(Json::Get(Json::Get(shadow, S("ambient")), S("color"))).A;
        const auto& raised = UI::Theme::Shadow(UI::Theme::Elevation::Raised);
        CHECK(key > 0 && key < raised.Key.ShadowColor.A);
        CHECK(ambient > 0 && ambient < raised.Ambient.ShadowColor.A);

        const i32 below = tab.Y + tab.Height;
        const Color shaded = InkAt(engine, lifted.X, below);
        UI::Settings::SetShadowsEnabled(false);
        DO(engine, "step 2");
        const Color unshaded = InkAt(engine, lifted.X, below);
        CHECK(unshaded != shaded);
        UI::Settings::SetShadowsEnabled(true);
        App::Options.ShowDragShadow(false);
        DO(engine, "step 2");
        CHECK(InkAt(engine, lifted.X, below) == unshaded);
        const Physical::Point outside{ start.X, start.Y + 200 };
        Pointer(engine, S("move"), outside);
        DO(engine, "step 2");
        DO(engine, "assert __tabs_item:1 style.layer == drag");
        DO(engine, "assert __tabs_item:1 style.boxShadow.blurRadius == 0");
        DO(engine, "assert __tabs_item:1 style.opacity < 1");
        Pointer(engine, S("up"), outside);
        Close(app);
    }

    struct TabsDragApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::BarDrag Drag = {};
        static inline i32 PinnedIndex = -1;
        static inline Physical::Point Probe = {};
        static inline UI::Tabs::HitTestResult Hit = {};
        static inline bool Reordered = false;
        static inline bool Clicked = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            Drag = {};
            PinnedIndex = -1;
            Reordered = Clicked = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            UI::Tabs::Item items[3] = {};
            for (u32 i = 0; i < 3; ++i)
            {
                items[i].Label = SString_Literal(UI::GetArena(), S("Tab"));
                items[i].StableID = i + 1;
            }
            if (PinnedIndex >= 0) items[PinnedIndex].Pinned = true;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.AllowReorder().AllowTearOut());
            const UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Strip, items, 3, 0);
            Hit = UI::Tabs::HitTestBar(Strip, Probe);
            if (bar.Drag.Active || bar.Drag.EndedOutside) Drag = bar.Drag;
            Reordered |= bar.TabsReordered;
            Clicked |= bar.ClickedIndex >= 0;
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::ResultFromElement(&UI::MakeElement(S("second_source"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Clickable().Draggable()));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void Tabs_Reorder_UsesCurrentItemPinning()
    {
        using App = TabsDragApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DragBurst(app, S("__tabs_item:2"), 30, 0, true);
        CHECK(!App::Clicked && !App::Reordered);
        DragBurst(app, S("__tabs_item:2"), 2, 0);
        CHECK(App::Clicked && !App::Reordered);
        App::PinnedIndex = 0;
        DO(app->Engine, "step 2");
        DO(app->Engine, "assert --in __tabs_item:1 --id __label geometry.border.width > 0");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        CHECK(!App::Reordered);
        App::PinnedIndex = 1;
        DO(app->Engine, "step 2");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        DO(app->Engine, "drag __tabs_item:3 --to __tabs_item:1 --wait");
        CHECK(!App::Reordered);
        App::PinnedIndex = -1;
        DO(app->Engine, "step 2");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        CHECK(App::Reordered);
        Close(app);
    }

    void Tabs_HitTest_FollowsLiftedTabAndDisplacedNeighbors()
    {
        using App = TabsDragApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        DO(engine, "step 2");
        const Physical::Rect a = QueryBorderBox(engine, S("__tabs_item:1"));
        const Physical::Rect c = QueryBorderBox(engine, S("__tabs_item:3"));
        const Physical::Point start{ (a.Left + a.Right) / 2, (a.Top + a.Bottom) / 2 };
        const Physical::Point target{ (c.Left + c.Right) / 2, start.Y };
        App::Probe = target;
        Pointer(engine, S("move"), start);
        Pointer(engine, S("down"), start);
        Pointer(engine, S("move"), target);
        DO(engine, "step 3");
        CHECK(App::Drag.Active && App::Hit.Index == 0);
        App::Probe = start;
        DO(engine, "step 1");
        CHECK(App::Hit.Index == 1);
        Pointer(engine, S("up"), target);
        Close(app);
    }

    void Tabs_TearOut_ReportsOutsideReleaseToOriginalTab()
    {
        using App = TabsDragApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "step 2");

        const auto tab = QueryBox(app->Engine, S("__tabs_item:2"));
        const Physical::Point start{ tab.X + tab.Width / 2, tab.Y + tab.Height / 2 };
        const Physical::Point outside{ start.X, start.Y + 200 };
        Pointer(app->Engine, S("move"), start);
        Pointer(app->Engine, S("down"), start);
        Pointer(app->Engine, S("move"), { start.X + 10, start.Y });
        Pointer(app->Engine, S("move"), outside);
        DO(app->Engine, "step 3");
        CHECK(App::Drag.Active && App::Drag.OutsideBar && App::Drag.StableID == 2);

        auto* queue = Host::GetEvents(app->Host);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        DO(app->Engine, "step 1");
        CHECK(UI::GetDragState().DragID.IsValid());
        Pointer(app->Engine, S("up"), outside);
        DO(app->Engine, "step 2");
        CHECK(App::Drag.EndedOutside && App::Drag.StableID == 2);
        CHECK(!App::Reordered && !App::Clicked);
        Close(app);
    }

    struct TabsOverflowApp
    {
        static constexpr u32 c_count = 12;
        static inline UI::Tabs::State* Strip = nullptr;
        static inline i32 Active = 0;
        static inline Physical::Point Probe = {};
        static inline UI::Tabs::HitTestResult Hit = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            Active = 0;
            Probe = {};
        }
        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            UI::Tabs::Item items[c_count] = {};
            for (u32 i = 0; i < c_count; ++i)
            {
                items[i].Label = SString_Literal(UI::GetArena(), S("Document"));
                items[i].StableID = i + 1;
            }
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Options options = {};
            options.Content.Transition = UI::Tabs::PageTransition::SlideFade;
            UI::Tabs::Begin(S("strip"), Strip, options.AllowReorder().ShowCloseButtons());
            UI::BeginContainer(S("header"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).AlignItems(UI::AlignItems::Center));
            const auto bar = UI::Tabs::BuildBar(Strip, items, c_count, Active);
            if (bar.ClickedIndex >= 0) Active = bar.ClickedIndex;
            UI::Button::Build(S("action"), SString_Literal(UI::GetArena(), S("Run")), UI::Button::Options{}.FlexShrink(0));
            UI::EndContainer();
            UI::BeginContainer(S("body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::BeginContent(Strip, S("content"), UI::ElementOptions{}.BackgroundColor(Color(0x314457)));
            UI::Tabs::EndContent(Strip);
            UI::EndContainer();
            UI::Tabs::End(Strip);
            Hit = UI::Tabs::HitTestBar(Strip, Probe);
            UI::EndContainer();
        }
    };

    void Tabs_WrappedBarAndPage_KeepSelectionAndHitsWithinBar()
    {
        using App = TabsOverflowApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        auto* engine = app->Engine;
        DO(engine, "wait");
        const Physical::Rect bar = QueryBorderBox(engine, S("__tabs_bar"));
        const Physical::Rect action = QueryBorderBox(engine, S("action"));
        const Physical::Rect page = QueryBorderBox(engine, S("content"));
        CHECK(bar.Right <= action.Left && page.Right == action.Right && page.Top == bar.Bottom);
        App::Probe = { (action.Left + action.Right) / 2, (action.Top + action.Bottom) / 2 };
        DO(engine, "click action --wait");
        CHECK(App::Hit.Index == -1 && !App::Hit.OnBar);
        DO(engine, "key --action tabs.select9");
        DO(engine, "step 2");
        DO(engine, "assert __tabs_transition geometry.transform.translateX > 0");
        DO(engine, "wait");
        DO(engine, "assert strip activeKey == 12");
        DO(engine, "assert __tabs_scroll scroll.x > 0");
        DO(engine, "assert __tabs_transition geometry.transform.translateX == 0");
        const Physical::Rect tab = QueryBorderBox(engine, S("__tabs_item:12"));
        const i32 x = (tab.Left + tab.Right) / 2;
        CHECK(InkAt(engine, x, page.Top) == Color(0x314457));
        App::Probe = { x, (tab.Top + tab.Bottom) / 2 };
        DO(engine, "step 1");
        CHECK(App::Hit.Index == 11);
        Close(app);
    }

    void Tabs_DragAutoScroll_KeepsDraggedLabelVisible()
    {
        using App = TabsOverflowApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "step 2");

        const SChar* tab = S("query __tabs_item:1 --fields geometry");
        const SChar* list = S("query __tabs_scroll --fields geometry.border,scroll");
        auto Number = [&](const SChar* line, std::initializer_list<const SChar*> path) { return (i64)QueryNumber(app->Engine, line, path); };
        const i64 y = Number(tab, { S("geometry"), S("border"), S("y") }) + Number(tab, { S("geometry"), S("border"), S("height") }) / 2;
        const i64 listRight = Number(list, { S("geometry"), S("border"), S("x") }) + Number(list, { S("geometry"), S("border"), S("width") });
        auto Pointer = [&](const SChar* action, i64 px)
        {
            SChar command[64];
            SStr_Format(command, S("pointer %s %lld,%lld"), action, (long long)px, (long long)y);
            Do(app->Engine, command, __LINE__);
        };
        Pointer(S("move"), 60);
        Pointer(S("down"), 60);
        Pointer(S("move"), 90);
        Pointer(S("move"), listRight - 4);
        DO(app->Engine, "step 40");
        CHECK(Number(list, { S("scroll"), S("x") }) > 0);

        const Json::Value* found = Automation::Result(Automation::Run(app->Engine, tab));
        const Json::Value* geometry = found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::Get(&found->ArrayValue.Items[0], S("geometry")) : nullptr;
        auto Signed = [](const Json::Value* v) { return (i64)Json::AsNumber(v); };
        const i64 left = Signed(Json::Get(Json::Get(geometry, S("border")), S("x"))) + Signed(Json::Get(Json::Get(geometry, S("transform")), S("translateX")));
        CHECK(left + 40 <= listRight);
        const auto ink = [&](i64 x) { return InkAt(app->Engine, UI::ToPhysical((i32)x), UI::ToPhysical((i32)y)); };
        const Color background = ink(left + 4);
        bool drawsLabel = false;
        for (i64 x = left + 8; x < left + 40 && !drawsLabel; ++x) drawsLabel = ink(x) != background;
        CHECK(drawsLabel);
        DO(app->Engine, "wait");
        CHECK(UI::GetDragState().DragID.IsValid());
        Pointer(S("up"), listRight - 4);
        Close(app);
    }

    struct TabsPinnedAlignmentApp
    {
        static inline UI::Tabs::State* Attached = nullptr;
        static inline UI::Tabs::State* Detached = nullptr;
        static inline UI::Tabs::State* Tight = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Attached = UI::Tabs::MakeState();
            Detached = UI::Tabs::MakeState();
            Tight = UI::Tabs::MakeState();
        }

        static void Shutdown()
        {
            UI::Tabs::ReleaseState(Attached);
            UI::Tabs::ReleaseState(Detached);
            UI::Tabs::ReleaseState(Tight);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(UI::Sp(8)));
            {
                UI::Tabs::Item item = {};
                item.StableID = 1;
                item.Label = SString_Literal(frame, S("Tab"));

                UI::Tabs::Options attachedOpts = UI::Tabs::Options{}.Small().Width(UI::SizeFill()).Height(UI::SizePixels(90));
                attachedOpts.Bar.Height = UI::SizePixels(48);
                UI::Tabs::Begin(S("attached"), Attached, attachedOpts);
                UI::Tabs::BuildBar(Attached, &item, 1, 0);
                UI::Tabs::BeginContent(Attached, S("attached_content"));
                UI::Tabs::EndContent(Attached);
                UI::Tabs::End(Attached);

                UI::Tabs::Options detachedOpts = UI::Tabs::Options{}.Small().ShowCoverStrip(false).Width(UI::SizeFill()).Height(UI::SizePixels(90));
                detachedOpts.Bar.Height = UI::SizePixels(48);
                UI::Tabs::Begin(S("detached"), Detached, detachedOpts);
                UI::Tabs::BuildBar(Detached, &item, 1, 0);
                UI::Tabs::BeginContent(Detached, S("detached_content"));
                UI::Tabs::EndContent(Detached);
                UI::Tabs::End(Detached);

                UI::Tabs::Options tightOpts = UI::Tabs::Options{}.Small().ShowCoverStrip(false).Width(UI::SizeFill()).Height(UI::SizePixels(60));
                tightOpts.Bar.Height = UI::SizePixels(24);
                UI::Tabs::Begin(S("tight"), Tight, tightOpts);
                UI::Tabs::BuildBar(Tight, &item, 1, 0);
                UI::Tabs::BeginContent(Tight, S("tight_content"));
                UI::Tabs::EndContent(Tight);
                UI::Tabs::End(Tight);
            }
            UI::EndContainer();
        }
    };

    void Tabs_PinnedItems_AlignWithinAttachedAndDetachedBars()
    {
        Session* app = OpenFor<TabsPinnedAlignmentApp>();
        DO(app->Engine, "step 2");

        struct Bounds
        {
            u64 Top, Height;
            u64 Bottom() const { return Top + Height; }
        };
        auto bounds = [&](const SChar* selector) {
            return Bounds{ QueryBorderDim(app->Engine, selector, S("y")), QueryBorderDim(app->Engine, selector, S("height")) };
        };

        const Bounds attachedBar = bounds(S("--id __tabs_bar --in attached"));
        const Bounds attachedTab = bounds(S("--id __tabs_item:1 --in attached"));
        CHECK(attachedBar.Height == 48);
        CHECK(attachedTab.Height > 0 && attachedTab.Height < attachedBar.Height);
        CHECK(attachedTab.Bottom() < attachedBar.Bottom());
        CHECK(attachedTab.Top > attachedBar.Top);

        const Bounds detachedBar = bounds(S("--id __tabs_bar --in detached"));
        const Bounds detachedTab = bounds(S("--id __tabs_item:1 --in detached"));
        const i64 topGap = (i64)detachedTab.Top - (i64)detachedBar.Top;
        const i64 bottomGap = (i64)detachedBar.Bottom() - (i64)detachedTab.Bottom();
        CHECK(detachedBar.Height == 48);
        CHECK(detachedTab.Height > 0 && detachedTab.Height < detachedBar.Height);
        CHECK(topGap > 0 && bottomGap > 0);
        CHECK(topGap - bottomGap >= -1 && topGap - bottomGap <= 1);

        const Bounds tightBar = bounds(S("--id __tabs_bar --in tight"));
        const Bounds tightTab = bounds(S("--id __tabs_item:1 --in tight"));
        CHECK(tightBar.Height == 24);
        CHECK(tightTab.Height > 0 && tightTab.Top >= tightBar.Top && tightTab.Bottom() <= tightBar.Bottom());

        DO(app->Engine, "prefer scale 1.5");
        DO(app->Engine, "step 2");
        CHECK(bounds(S("--id __tabs_bar --in attached")).Height == 48);

        Close(app);
    }
}
