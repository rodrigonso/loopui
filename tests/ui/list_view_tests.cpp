#include "tests/ui/support.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    struct ListViewportApp
    {
        static constexpr i64 c_rows = 100;
        static constexpr f32 c_rowHeight = 20.0f;

        struct State
        {
            UI::ListCore::State* List = nullptr;
            bool Shown = false;
            bool RevealEnd = false;
            f32 Scroll = 0.0f;
            f32 Max = 0.0f;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListCore::MakeState();
        }

        static void Shutdown() { UI::ListCore::ReleaseState(g->List); }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (g->Shown)
            {
                UI::BeginContainer(S("frame"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Row());
                UI::ListCore::Begin(S("list"), g->List, { .ItemCount = c_rows, .RowHeight = UI::SizePixels((u32)c_rowHeight) });
                for (i64 row = UI::ListCore::FirstVisibleRow(g->List); row < UI::ListCore::LastVisibleRow(g->List); ++row)
                {
                    UI::BeginContainer(UI::KeyedID(S("row"), (u64)row), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels((u16)c_rowHeight)));
                    UI::EndContainer();
                }
                UI::ListCore::End(g->List, S("list_scrollbar"));
                if (g->RevealEnd)
                {
                    const f32 max = UI::ListCore::MaxScroll(g->List, UI::FlexDirection::Column);
                    UI::ListCore::ScrollVertical(g->List, max - UI::ListCore::ScrollPixels(g->List, UI::FlexDirection::Column), false);
                    g->Scroll = UI::ListCore::ScrollPixels(g->List, UI::FlexDirection::Column);
                    g->Max = UI::ListCore::MaxScroll(g->List, UI::FlexDirection::Column);
                    g->RevealEnd = false;
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    struct ListFitHeightApp
    {
        struct State
        {
            UI::ListView::State* List = nullptr;
            i64 Count = 3;
            u16 ListMaxHeight = 0;
            i64 BuiltEnd = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListView::MakeState();
        }
        static void Shutdown() { UI::ListView::ReleaseState(g->List); }
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            UI::BeginContainer(S("box"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizeFit()).MaxHeight(UI::SizePixels(400)).Column());
            UI::ListView::Options opts = UI::ListView::Options{}.Width(UI::SizeFill()).Height(UI::SizeFit());
            if (g->ListMaxHeight > 0) opts.MaxHeight(UI::SizePixels(g->ListMaxHeight));
            UI::ListView::Begin(S("fit_list"), g->List, { .Rows = { .Count = g->Count, .UniformRowHeight = UI::SizePixels(28) } }, opts);
            g->BuiltEnd = UI::ListView::LastVisibleRow(g->List);
            for (i64 r = UI::ListView::FirstVisibleRow(g->List); r < g->BuiltEnd; r++)
            {
                UI::ListView::BeginRow(g->List, r);
                UI::Text(S("lbl"), SString_Make(UI::GetArena(), 8, S("item"), 4));
                UI::ListView::EndRow(g->List);
            }
            UI::ListView::End(g->List);
            UI::EndContainer();
            UI::EndContainer();
        }    };

    void ListView_Remount_RestoresViewportAndScroll()
    {
        Session* app = OpenFor<ListViewportApp>();
        UI::ListCore::State* list = ListViewportApp::g->List;
        ListViewportApp::g->Shown = true;
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        const f32 viewport = UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column);
        CHECK(viewport == 200.0f);
        DO(app->Engine, "scroll list --by 0,5000 --wait");
        const f32 end = ListViewportApp::c_rows * ListViewportApp::c_rowHeight - viewport;
        CHECK(UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);

        ListViewportApp::g->Shown = false;
        DO(app->Engine, "step 3");
        ListViewportApp::g->Shown = true;
        DO(app->Engine, "step 1");
        CHECK(UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column) == viewport);
        CHECK(UI::ListCore::MaxScroll(list, UI::FlexDirection::Column) == end);
        DO(app->Engine, "wait");
        CHECK(UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);
        Close(app);
    }

    void ListView_ScaleChange_StaysAtEnd()
    {
        Session* app = OpenFor<ListViewportApp>();
        const UI::ListCore::State* list = ListViewportApp::g->List;
        ListViewportApp::g->Shown = true;
        DO(app->Engine, "step 1");
        DO(app->Engine, "scroll list --by 0,5000 --wait");
        for (const SChar* prefer : { S("prefer scale 2 --wait"), S("prefer scale 1 --wait") })
        {
            Do(app->Engine, prefer, __LINE__);
            const f32 end = UI::ListCore::MaxScroll(list, UI::FlexDirection::Column);
            CHECK(end == UI::ToPhysical(1800.0f) && UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);
        }
        Close(app);
    }

    void ListView_BeforeLayout_UsesFallbackScrollLimit()
    {
        Session* app = OpenFor<ListViewportApp>();
        ListViewportApp::g->Shown = true;
        ListViewportApp::g->RevealEnd = true;
        DO(app->Engine, "step 1");
        CHECK(ListViewportApp::g->Max == ListViewportApp::c_rows * ListViewportApp::c_rowHeight - 480.0f);
        CHECK(ListViewportApp::g->Scroll == ListViewportApp::g->Max);
        DO(app->Engine, "wait");
        Close(app);
    }

    void ListView_FitHeightGrowth_FillsViewportWithoutLosingVirtualization()
    {
        Session* app = OpenFor<ListFitHeightApp>();
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 3);

        ListFitHeightApp::g->Count = 15;
        DO(app->Engine, "step 1");
        CHECK(ListFitHeightApp::g->BuiltEnd == 15);
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 15);

        ListFitHeightApp::g->Count = 0;
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 0);

        ListFitHeightApp::g->Count = 15;
        DO(app->Engine, "step 1");
        CHECK(ListFitHeightApp::g->BuiltEnd == 15);

        ListFitHeightApp::g->ListMaxHeight = 300;
        ListFitHeightApp::g->Count = 3;
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 3);
        ListFitHeightApp::g->Count = 10000;
        DO(app->Engine, "step 1");
        CHECK(ListFitHeightApp::g->BuiltEnd >= 10);
        CHECK(ListFitHeightApp::g->BuiltEnd < 40);
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd >= 10);
        CHECK(ListFitHeightApp::g->BuiltEnd < 40);
        Close(app);
    }

    struct ListRowRevisionApp
    {
        static inline UI::ListView::State* List = nullptr;
        static inline UI::ListView::RowInfo Rows[200] = {};
        static inline u64 Revision = 1;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            List = UI::ListView::MakeState();
            for (u64 i = 0; i < 200; i++) Rows[i] = { .Key = i + 1, .Height = UI::SizePixels(30) };
            Rows[199].Height = UI::SizePixels(12);
        }

        static void Shutdown() { UI::ListView::ReleaseState(List); }

        static void Build()
        {
            if (UI::Button::Build(S("grow"), SString_Literal(UI::GetArena(), S("Grow"))).Activated())
            {
                Rows[0].Height = UI::SizePixels(90);
                Rows[199].Height = UI::SizePixels(30);
                Revision++;
            }
            UI::ListView::Params params = {};
            params.Rows = { Rows, 200 };
            params.RowsRevision = Revision;
            UI::ListView::Begin(S("list"), List, params, UI::ListView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(300)));
            for (i64 i = 0; i < UI::ListView::VisibleRowCount(List); i++)
            {
                UI::ListView::BeginRow(List, UI::ListView::VisibleRowIndex(List, i));
                UI::ListView::EndRow(List);
            }
            UI::ListView::End(List);
        }
    };

    void ListView_RowRevision_RecomputesVisibleRange()
    {
        Session* app = OpenFor<ListRowRevisionApp>();
        Automation::Engine* engine = app->Engine;
        CHECK(UI::Settings::SetRoundnessPercent(320));
        DO(engine, "step 3");
        const auto insetRow = QueryBox(engine, S("__row:1"));
        CHECK(QueryBox(engine, S("__row:2")).X == insetRow.X);
        const u64 before = QueryNumber(engine, S("query list --fields data"), { S("data"), S("lastVisibleRow") });
        DO(engine, "click grow --wait");
        DO(engine, "step 2");
        DO(engine, "assert __row:1 geometry.border.height == 90");
        CHECK(QueryBox(engine, S("__row:1")).X < insetRow.X);
        CHECK(QueryNumber(engine, S("query list --fields data"), { S("data"), S("lastVisibleRow") }) == before - 2);
        Close(app);
    }

    struct ListAnchorScrollApp
    {
        static inline UI::ListView::State* List = nullptr;
        static inline UI::ListView::RowInfo Rows[200] = {};
        static inline i64 Count = 0;
        static inline u64 NextKey = 1000;

        static void ResetRows(i64 count)
        {
            Count = count;
            for (i64 i = 0; i < count; ++i)
                Rows[i] = { .Key = (u64)(i + 1), .Height = UI::SizePixels(30), .SpacingBefore = i > 0 ? 4.0f : 0.0f };
        }

        static void Prepend(i64 n)
        {
            for (i64 i = Count - 1; i >= 0; --i) Rows[i + n] = Rows[i];
            for (i64 i = 0; i < n; ++i)
                Rows[i] = { .Key = NextKey++, .Height = UI::SizePixels(30), .SpacingBefore = i > 0 ? 4.0f : 0.0f };
            if (Count > 0) Rows[n].SpacingBefore = 4.0f;
            Count += n;
        }

        static void RemoveTop(i64 n)
        {
            for (i64 i = n; i < Count; ++i) Rows[i - n] = Rows[i];
            Count -= n;
            if (Count > 0) Rows[0].SpacingBefore = 0.0f;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            List = UI::ListView::MakeState();
            NextKey = 1000;
            ResetRows(40);
        }

        static void Shutdown() { UI::ListView::ReleaseState(List); }

        static void Build()
        {
            if (UI::Button::Build(S("prepend"), SString_Literal(UI::GetArena(), S("Prepend"))).Activated()) Prepend(5);
            if (UI::Button::Build(S("remove"), SString_Literal(UI::GetArena(), S("Remove"))).Activated()) RemoveTop(3);
            UI::ListView::Params params = {};
            params.Rows = { Rows, Count };
            params.AnchorScroll = true;
            UI::ListView::Begin(S("list"), List, params, UI::ListView::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)));
            for (i64 i = 0; i < UI::ListView::VisibleRowCount(List); i++)
            {
                UI::ListView::BeginRow(List, UI::ListView::VisibleRowIndex(List, i));
                UI::ListView::EndRow(List);
            }
            UI::ListView::End(List);
        }
    };

    void ListView_PrependAndRemove_PreserveVisibleAnchor()
    {
        Session* app = OpenFor<ListAnchorScrollApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 3");

        DO(engine, "click prepend --wait");
        DO(engine, "step 2");
        CHECK(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) == 0.0f);
        CHECK(UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List) == 0);

        DO(engine, "scroll list down 200 --wait");
        DO(engine, "step 3");
        const f32 scrollBefore = UI::ListView::ScrollPixels(ListAnchorScrollApp::List);
        CHECK(scrollBefore > 100.0f);
        const i64 firstBefore = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        const u64 anchoredKey = ListAnchorScrollApp::Rows[firstBefore].Key;

        DO(engine, "click prepend --wait");
        DO(engine, "step 2");
        const i64 firstAfterPrepend = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        CHECK(ListAnchorScrollApp::Rows[firstAfterPrepend].Key == anchoredKey);
        CHECK(fabsf(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) - (scrollBefore + 5.0f * 34.0f)) < 1.0f);

        DO(engine, "click remove --wait");
        DO(engine, "step 2");
        const i64 firstAfterRemove = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        CHECK(ListAnchorScrollApp::Rows[firstAfterRemove].Key == anchoredKey);
        CHECK(fabsf(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) - (scrollBefore + 2.0f * 34.0f)) < 1.0f);

        Close(app);
    }

    struct MeasuredRowsApp
    {
        static constexpr u64 c_keys = 4000;

        struct State
        {
            UI::ListCore::State* List = nullptr;
            u64 First = 2000;
            i64 Count = 1000;
            u16 Heights[c_keys] = {};
            UI::ElementID Rows[c_keys] = {};
            UI::ElementID Viewport = {};
            u32 KeyCalls = 0;
            u32 Built = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->List = UI::ListCore::MakeState();
            for (u64 key = 0; key < c_keys; ++key) g->Heights[key] = (u16)(14 + key * 37 % 171);
        }
        static void Shutdown() { UI::ListCore::ReleaseState(g->List); }

        static u64 KeyAt(i64 row, void*)
        {
            ++g->KeyCalls;
            return g->First + (u64)row;
        }

        static void Build()
        {
            g->KeyCalls = g->Built = 0;
            const auto fill = UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill());
            UI::BeginContainer(S("root"), UI::ElementOptions(fill).Row());
            g->Viewport = UI::ListCore::Begin(S("list"), g->List, { .ItemCount = g->Count, .RowHeight = UI::SizePixels(60), .RowKeyAt = KeyAt }).ID;
            const bool narrow = UI::ListCore::ViewportExtent(g->List, UI::FlexDirection::Row) < 500.0f;
            for (i64 row = 0; UI::ListCore::NextMeasuredRow(g->List, &row); ++g->Built)
            {
                const u64 key = g->First + (u64)row;
                const u16 height = (u16)(g->Heights[key] + (narrow ? 20 : 0));
                UI::Element& element = UI::BeginContainer(UI::KeyedID(S("row"), key), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(height)));
                UI::EndContainer();
                UI::ListCore::MeasureBuiltRow(g->List, &element, row);
                g->Rows[key] = element.ID;
            }
            UI::ListCore::End(g->List, S("list_scrollbar"));
            UI::EndContainer();
        }

        static i32 Top(u64 key) { return ShownRect(g->Rows[key]).Top; }
        static i32 Bottom(u64 key) { return ShownRect(g->Rows[key]).Bottom; }
        static i32 ViewportBottom() { return ShownRect(g->Viewport).Bottom; }
        static u64 TopKey() { return g->First + (u64)UI::ListCore::RowIndexAtViewportY(g->List, 0.0f); }
    };

    void MeasuredRows_Opened_ShowEndOfList()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "step 1");
        CHECK(App::Bottom(2999) == App::ViewportBottom());
        CHECK(App::g->Built < 30);
        DO(app->Engine, "wait");
        CHECK(App::Bottom(2999) == App::ViewportBottom());
        CHECK(App::g->KeyCalls < 30);
        Close(app);
    }

    void MeasuredRows_ScrolledUp_MoveByScrolledDistance()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        for (i32 step = 0; step < 60; ++step)
        {
            const u64 key = App::TopKey();
            const i32 before = App::Top(key);
            DO(app->Engine, "scroll list --by 0,-170");
            CHECK(App::Top(key) == before + 170);
            CHECK(App::g->KeyCalls < 30);
        }
        CHECK(App::TopKey() < 2950);
        Close(app);
    }

    void MeasuredRows_AnimatedScrollUp_NeverJumps()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        DO(app->Engine, "wait");
        const i32 distance = (i32)UI::ScrollPixelsFromDelta(20.0f, ::Input::ScrollUnit::Line);
        const u64 topKey = App::TopKey();
        const i32 top = App::Top(topKey);
        DO(app->Engine, "scroll list --by 0,-20 --unit line");
        i32 scrolled = App::Top(topKey) - top;
        CHECK(scrolled > 0 && scrolled < distance);
        for (i32 frame = 0; frame < 90; ++frame)
        {
            const u64 key = App::TopKey();
            const i32 before = App::Top(key);
            DO(app->Engine, "step 1");
            const i32 step = App::Top(key) - before;
            CHECK(step >= 0 && step < 480);
            scrolled += step;
        }
        CHECK(scrolled == distance);
        Close(app);
    }

    void MeasuredRows_LastRowGrows_StaysAtEndUntilScrolledUp()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        for (i32 step = 0; step < 20; ++step)
        {
            App::g->Heights[2999] += 33;
            DO(app->Engine, "step 1");
            CHECK(App::Bottom(2999) == App::ViewportBottom());
            CHECK(App::g->KeyCalls < 30);
        }
        App::g->Count++;
        DO(app->Engine, "step 1");
        CHECK(App::Bottom(3000) == App::ViewportBottom());

        DO(app->Engine, "scroll list --by 0,-300 --wait");
        const i32 held = App::Top(2999);
        for (i32 step = 0; step < 5; ++step)
        {
            App::g->Heights[2999] += 33;
            App::g->Count++;
            DO(app->Engine, "step 1");
            CHECK(App::Top(2999) == held);
        }

        UI::ListCore::ScrollToEnd(App::g->List);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(App::Bottom(3005) == App::ViewportBottom());
        CHECK(UI::ListCore::FollowsEnd(App::g->List));
        Close(app);
    }

    void MeasuredRows_RowsChangeAround_KeepVisibleRowInPlace()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "scroll list --by 0,-5000 --wait");
        const u64 key = App::TopKey() + 1;
        const i32 held = App::Top(key);

        App::g->First -= 500;
        App::g->Count += 501;
        DO(app->Engine, "step 1");
        CHECK(App::Top(key) == held);
        DO(app->Engine, "wait");
        CHECK(App::Top(key) == held);

        App::g->Count -= (i64)(key - App::g->First);
        App::g->First = key;
        DO(app->Engine, "step 1");
        CHECK(App::Top(key) == 0);
        Close(app);
    }

    void MeasuredRows_ViewportResized_StayAtEnd()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "resize 400x300");
        DO(app->Engine, "wait");
        CHECK(App::Bottom(2999) == App::ViewportBottom());
        CHECK(App::ViewportBottom() == 300);
        DO(app->Engine, "resize 640x480");
        DO(app->Engine, "wait");
        CHECK(App::Bottom(2999) == App::ViewportBottom());
        Close(app);
    }

    void MeasuredRows_FewerThanViewport_StartAtTop()
    {
        using App = MeasuredRowsApp;
        Session* app = OpenFor<App>();
        App::g->Count = 2;
        DO(app->Engine, "step 3");
        CHECK(App::Top(2000) == 0);
        App::g->Count = 0;
        DO(app->Engine, "step 3");
        CHECK(App::g->Built == 0);
        App::g->Count = 40;
        DO(app->Engine, "step 3");
        CHECK(App::Bottom(2039) == App::ViewportBottom());
        Close(app);
    }
}
