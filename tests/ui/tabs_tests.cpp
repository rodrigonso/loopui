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
        u32 frames = 0;
        for (; frames < 120; ++frames)
        {
            DO(app->Engine, "wait --frames 1");
            widths[frames] = QueryNumber(app->Engine, width, { S("geometry"), S("border"), S("width") });
            labels[frames] = QueryCount(app->Engine, S("query __label")) > 0;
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
        CHECK(labelsWhileWide && iconsWhileNarrowing);
        Close(app);
    }

    struct TabsOptionsApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::Options Options = {};
        static inline UI::Tabs::BarResult Bar = {};
        static inline bool Activated = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            Options = UI::Tabs::Options{}.ShowCloseButtons().ShowNewTabButton().AllowReorder();
            Activated = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            UI::Tabs::Item items[] = {
                { .Label = SString_Literal(UI::GetArena(), S("  \U0001F4C1 Files")), .StableID = 1 },
                { .StableID = 2 },
            };
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::Tabs::Begin(S("strip"), Strip, Options);
            Bar = UI::Tabs::BuildBar(Strip, items, 2, 0);
            Activated |= Bar.ClickedIndex >= 0 || Bar.ClosedIndex >= 0 || Bar.NewTabClicked;
            UI::Tabs::BeginContent(Strip, S("page"));
            Activated |= UI::Button::Build(S("action"), SString_Literal(UI::GetArena(), S("Run"))).Activated();
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void Tabs_InteractionOverrides_RespectContentAndBarBoundaries()
    {
        using App = TabsOptionsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        App::Options.Disabled();
        DO(engine, "wait --frames 2");
        FAILS(engine, "click action", "disabled_target");
        FAILS(engine, "click __tabs_item:1", "disabled_target");
        FAILS(engine, "click __tabs_newtab", "disabled_target");
        DO(engine, "key --action tabs.close");
        CHECK(!App::Activated);

        App::Options.Disabled(false).Opacity(0.5f).Clickable(false).Hoverable(false);
        DO(engine, "wait --frames 2");
        DO(engine, "assert strip.style.opacity == 0.5");
        DO(engine, "assert __tabs_item:1.reorderable == false");
        for (const auto* id : { S("__tabs_item:2"), S("--id __tabs_close --in __tabs_item:1"), S("__tabs_newtab") })
        {
            const Rect32 box = QueryBorderBox(engine, id);
            const Point32 at{ (box.Left + box.Right) / 2, (box.Top + box.Bottom) / 2 };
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
        DO(app->Engine, "wait --frames 3");
        DO(app->Engine, "assert --in __tabs_item:1 --id __glyph .text == \U0001F4C1");
        DO(app->Engine, "assert --in __tabs_item:2 --id __glyph .text == ?");
        const Rect32 button = QueryBorderBox(app->Engine, S("__tabs_newtab"));
        CHECK(button.Bottom > button.Top && App::Bar.Geometry.ContentEnd == button.Bottom);
        App::Options.AutoExpandOnHover().Hoverable(false);
        DO(app->Engine, "hover __tabs_item:1");
        DO(app->Engine, "wait --frames 20");
        CHECK(QueryCount(app->Engine, S("query __glyph")) == 2);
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
        DO(app->Engine, "wait --frames 3");
        DO(app->Engine, "wait");

        const u64 scrolled = QueryNumber(app->Engine, S("query --path root/rail/__tabs_bar/__tabs_scroll --fields scroll"), { S("scroll"), S("y") });
        CHECK(scrolled != UINT64_MAX && scrolled > 4);
        auto Border = [&](const SChar* field) { return QueryBorderDim(app->Engine, S("__tabs_item:8"), field); };
        const u64 x = Border(S("x")) + Border(S("width")) / 2;
        const u64 top = Border(S("y"));
        const u64 bottom = top + Border(S("height"));

        auto ColorAt = [&](u64 y)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %llu,%llu"), (unsigned long long)x, (unsigned long long)y);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            u64 hash = 0;
            for (const SChar* c = color && Json::IsString(color) ? Json::AsString(color) : S(""); *c; ++c) hash = hash * 31 + (u64)*c;
            return hash;
        };
        const u64 inside = ColorAt(top + 4);
        CHECK(ColorAt(top) != inside);
        CHECK(ColorAt(bottom) != inside);
        CHECK(ColorAt(top + scrolled) == inside && ColorAt(bottom + scrolled) == inside);
        Close(app);
    }

    template <u32 Count, bool Divider, u32 Active>
    struct TabsNewButtonApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::HitTestResult NewTabHit = {};
        static inline bool Disabled = false;
        static inline bool Handled = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Strip = UI::Tabs::MakeState();
            NewTabHit = {};
            Disabled = Handled = false;
        }

        static void Shutdown() { UI::Tabs::ReleaseState(Strip); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::Tabs::Item items[Count] = {};
            for (u32 i = 0; i < Count; ++i)
            {
                items[i].Label = SString_Literal(frame, S("Tab"));
                items[i].StableID = i + 1;
            }
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Disabled(Disabled));
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()).ShowCloseButtons().ShowNewTabButton().ShowNewTabDivider(Divider));
            UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Strip, items, Count, (i32)Active);
            if (bar.ClickedIndex >= 0 || bar.ClosedIndex >= 0 || bar.NewTabClicked) Handled = true;
            if (bar.Geometry.ContentEnd > bar.Geometry.List.Left)
                NewTabHit = UI::Tabs::HitTestBar(Strip, { bar.Geometry.ContentEnd - 2, bar.Geometry.List.Bottom - UI::ControlMinHeight().Value / 2 });
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void Tabs_DisabledParent_RejectsShortcuts()
    {
        using App = TabsNewButtonApp<2, false, 0>;
        Session* app = OpenFor<App>();
        App::Disabled = true;
        DO(app->Engine, "wait --frames 2");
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
    static u64 CheckNewTabFollowsTabs(bool overflows)
    {
        using App = TabsNewButtonApp<Count, Divider, Active>;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

        SChar lastTab[64] = {};
        SStr_Format(lastTab, S("__tabs_item:%u"), Count);
        const SChar* newTab = S("__tabs_newtab");
        const SChar* bar = S("__tabs_bar");
        const SChar* list = S("__tabs_scroll");
        auto Border = [&](const SChar* id, const SChar* field) { return QueryBorderDim(app->Engine, id, field); };
        const u64 listRight = Border(list, S("x")) + Border(list, S("width"));
        const u64 lastRight = Border(lastTab, S("x")) + Border(lastTab, S("width"));
        const u64 tabRight = lastRight < listRight ? lastRight : listRight;
        CHECK((QueryNumber(app->Engine, S("query __tabs_scroll --fields scroll"), { S("scroll"), S("overflowWidth") }) > 0) == overflows);
        const u64 newTabLeft = Border(newTab, S("x"));
        const u64 newTabRight = newTabLeft + Border(newTab, S("width"));
        const u64 barRight = Border(bar, S("x")) + Border(bar, S("width"));
        u64 followsFrom = tabRight;
        if constexpr (Divider && Active == Count - 1)
        {
            CHECK(QueryCount(app->Engine, S("query __tabs_newtab_divider")) == 0);
        }
        else if constexpr (Divider)
        {
            const SChar* divider = S("__tabs_newtab_divider");
            const u64 dividerLeft = Border(divider, S("x"));
            const u64 dividerRight = dividerLeft + Border(divider, S("width"));
            const u64 glyphLeft = QueryNumber(app->Engine, S("query __tabs_newtab --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            u64 closeRight = 0;
            const Json::Value* closes = Automation::Result(Automation::Run(app->Engine, S("query --id __tabs_close --fields geometry.content")));
            for (u32 i = 0; closes && Json::IsArray(closes) && i < closes->ArrayValue.Count; ++i)
            {
                const Json::Value* geometry = Json::Get(&closes->ArrayValue.Items[i], S("geometry"));
                const Json::Value* content = geometry ? Json::Get(geometry, S("content")) : nullptr;
                if (!content) continue;
                const u64 right = (u64)Json::AsUInt(Json::Get(content, S("x"))) + Json::AsUInt(Json::Get(content, S("width")));
                if (right > closeRight) closeRight = right;
            }
            if (overflows) CHECK(dividerLeft > tabRight && dividerRight < glyphLeft);
            else CHECK(dividerLeft > tabRight && closeRight > 0 && dividerLeft - closeRight == glyphLeft - dividerRight);
            CHECK(Border(divider, S("height")) > 0);
            followsFrom = dividerRight;
        }
        CHECK(newTabLeft >= followsFrom && newTabLeft <= followsFrom + 16);
        CHECK(newTabRight <= barRight);
        CHECK(Border(newTab, S("width")) == Border(newTab, S("height")));
        if (!overflows) CHECK(newTabRight + 200 < barRight);
        CHECK(App::NewTabHit.Index == -1 && App::NewTabHit.OnBar);
        Close(app);
        return newTabLeft - tabRight;
    }

    void Tabs_NewTabButton_FollowsLastTabWithinBar()
    {
        const u64 plainGap = CheckNewTabFollowsTabs<2>(false);
        CheckNewTabFollowsTabs<12>(true);
        CheckNewTabFollowsTabs<12, true>(true);
        const u64 lastActiveGap = CheckNewTabFollowsTabs<2, true, 1>(false);
        CHECK(lastActiveGap == plainGap);
    }

    struct TabsDragApp
    {
        static inline UI::Tabs::State* Strip = nullptr;
        static inline UI::Tabs::BarDrag Drag = {};
        static inline i32 PinnedIndex = -1;
        static inline Point32 Probe = {};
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
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "assert --in __tabs_item:1 --id __label .geometry.border.width > 0");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        CHECK(!App::Reordered);
        App::PinnedIndex = 1;
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        DO(app->Engine, "drag __tabs_item:3 --to __tabs_item:1 --wait");
        CHECK(!App::Reordered);
        App::PinnedIndex = -1;
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "drag __tabs_item:1 --to __tabs_item:3 --wait");
        CHECK(App::Reordered);
        Close(app);
    }

    void Tabs_HitTest_FollowsLiftedTabAndDisplacedNeighbors()
    {
        using App = TabsDragApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        DO(engine, "wait --frames 2");
        const Rect32 a = QueryBorderBox(engine, S("__tabs_item:1"));
        const Rect32 c = QueryBorderBox(engine, S("__tabs_item:3"));
        const Point32 start{ (a.Left + a.Right) / 2, (a.Top + a.Bottom) / 2 };
        const Point32 target{ (c.Left + c.Right) / 2, start.Y };
        App::Probe = target;
        Pointer(engine, S("move"), start);
        Pointer(engine, S("down"), start);
        Pointer(engine, S("move"), target);
        DO(engine, "wait --frames 3");
        CHECK(App::Drag.Active && App::Hit.Index == 0);
        App::Probe = start;
        DO(engine, "wait --frames 1");
        CHECK(App::Hit.Index == 1);
        Pointer(engine, S("up"), target);
        Close(app);
    }

    void Tabs_TearOut_ReportsOutsideReleaseToOriginalTab()
    {
        using App = TabsDragApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

        auto Border = [&](const SChar* field) { return QueryBorderDim(app->Engine, S("__tabs_item:2"), field); };
        const u64 x = Border(S("x")) + Border(S("width")) / 2;
        const u64 y = Border(S("y")) + Border(S("height")) / 2;
        auto Pointer = [&](const SChar* action, u64 px, u64 py)
        {
            SChar command[64];
            SStr_Format(command, S("pointer %s %llu,%llu"), action, (unsigned long long)px, (unsigned long long)py);
            Do(app->Engine, command, __LINE__);
        };
        Pointer(S("move"), x, y);
        Pointer(S("down"), x, y);
        Pointer(S("move"), x + 10, y);
        Pointer(S("move"), x, y + 200);
        DO(app->Engine, "wait --frames 3");
        CHECK(App::Drag.Active && App::Drag.OutsideBar && App::Drag.StableID == 2);

        auto* queue = Host::GetEvents(app->Host);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::GetDragState().DragID.IsValid());
        Pointer(S("up"), x, y + 200);
        DO(app->Engine, "wait --frames 2");
        CHECK(App::Drag.EndedOutside && App::Drag.StableID == 2);
        CHECK(!App::Reordered && !App::Clicked);
        Close(app);
    }

    struct TabsOverflowApp
    {
        static constexpr u32 c_count = 12;
        static inline UI::Tabs::State* Strip = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Strip = UI::Tabs::MakeState(); }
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
            UI::Tabs::Begin(S("strip"), Strip, UI::Tabs::Options{}.AllowReorder().ShowCloseButtons());
            UI::Tabs::BuildBar(Strip, items, c_count, 0);
            UI::Tabs::BeginContent(Strip, S("content"));
            UI::Tabs::EndContent(Strip);
            UI::Tabs::End(Strip);
            UI::EndContainer();
        }
    };

    void Tabs_DragAutoScroll_KeepsDraggedLabelVisible()
    {
        using App = TabsOverflowApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait --frames 2");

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
        DO(app->Engine, "wait --frames 40");
        CHECK(Number(list, { S("scroll"), S("x") }) > 0);

        const Json::Value* found = Automation::Result(Automation::Run(app->Engine, tab));
        const Json::Value* geometry = found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::Get(&found->ArrayValue.Items[0], S("geometry")) : nullptr;
        auto Signed = [](const Json::Value* v) { return (i64)Json::AsNumber(v); };
        const i64 left = Signed(Json::Get(Json::Get(geometry, S("border")), S("x"))) + Signed(Json::Get(Json::Get(geometry, S("transform")), S("translateX")));
        CHECK(left + 40 <= listRight);
        auto ColorAt = [&](i64 x, i64 atY)
        {
            SChar command[48];
            SStr_Format(command, S("ink --at %lld,%lld"), (long long)x, (long long)atY);
            const Json::Value* color = Json::Get(Automation::Result(Automation::Run(app->Engine, command)), S("color"));
            u64 hash = 0;
            for (const SChar* c = color && Json::IsString(color) ? Json::AsString(color) : S(""); *c; ++c) hash = hash * 31 + (u64)*c;
            return hash;
        };
        const u64 background = ColorAt(left + 4, y);
        bool drawsLabel = false;
        for (i64 x = left + 8; x < left + 40 && !drawsLabel; ++x) drawsLabel = ColorAt(x, y) != background;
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
                attachedOpts.Bar.Height = 48;
                UI::Tabs::Begin(S("attached"), Attached, attachedOpts);
                UI::Tabs::BuildBar(Attached, &item, 1, 0);
                UI::Tabs::BeginContent(Attached, S("attached_content"));
                UI::Tabs::EndContent(Attached);
                UI::Tabs::End(Attached);

                UI::Tabs::Options detachedOpts = UI::Tabs::Options{}.Small().ShowCoverStrip(false).Width(UI::SizeFill()).Height(UI::SizePixels(90));
                detachedOpts.Bar.Height = 48;
                UI::Tabs::Begin(S("detached"), Detached, detachedOpts);
                UI::Tabs::BuildBar(Detached, &item, 1, 0);
                UI::Tabs::BeginContent(Detached, S("detached_content"));
                UI::Tabs::EndContent(Detached);
                UI::Tabs::End(Detached);

                UI::Tabs::Options tightOpts = UI::Tabs::Options{}.Small().ShowCoverStrip(false).Width(UI::SizeFill()).Height(UI::SizePixels(60));
                tightOpts.Bar.Height = 24;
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
        DO(app->Engine, "wait --frames 2");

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
        CHECK(attachedTab.Bottom() == attachedBar.Bottom());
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

        Close(app);
    }
}
