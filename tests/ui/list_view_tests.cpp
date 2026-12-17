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
                UI::ListCore::Begin(S("list"), g->List, { .ItemCount = c_rows, .RowHeight = c_rowHeight });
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
            UI::ListView::Begin(S("fit_list"), g->List, { .Rows = { .Count = g->Count, .UniformRowHeight = 28.0f } }, opts);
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
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "wait");
        const f32 viewport = UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column);
        CHECK(viewport == 200.0f);
        DO(app->Engine, "scroll list --by 0,5000 --wait");
        const f32 end = ListViewportApp::c_rows * ListViewportApp::c_rowHeight - viewport;
        CHECK(UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);

        ListViewportApp::g->Shown = false;
        DO(app->Engine, "wait --frames 3");
        ListViewportApp::g->Shown = true;
        DO(app->Engine, "wait --frames 1");
        CHECK(UI::ListCore::ViewportExtent(list, UI::FlexDirection::Column) == viewport);
        CHECK(UI::ListCore::MaxScroll(list, UI::FlexDirection::Column) == end);
        DO(app->Engine, "wait");
        CHECK(UI::ListCore::ScrollPixels(list, UI::FlexDirection::Column) == end);
        Close(app);
    }

    void ListView_BeforeLayout_UsesFallbackScrollLimit()
    {
        Session* app = OpenFor<ListViewportApp>();
        ListViewportApp::g->Shown = true;
        ListViewportApp::g->RevealEnd = true;
        DO(app->Engine, "wait --frames 1");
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
        DO(app->Engine, "wait --frames 1");
        CHECK(ListFitHeightApp::g->BuiltEnd == 15);
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 15);

        ListFitHeightApp::g->Count = 0;
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 0);

        ListFitHeightApp::g->Count = 15;
        DO(app->Engine, "wait --frames 1");
        CHECK(ListFitHeightApp::g->BuiltEnd == 15);

        ListFitHeightApp::g->ListMaxHeight = 300;
        ListFitHeightApp::g->Count = 3;
        DO(app->Engine, "wait");
        CHECK(ListFitHeightApp::g->BuiltEnd == 3);
        ListFitHeightApp::g->Count = 10000;
        DO(app->Engine, "wait --frames 1");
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
            for (u64 i = 0; i < 200; i++) Rows[i] = { .Key = i + 1, .Height = 30.0f };
            Rows[199].Height = 12;
        }

        static void Shutdown() { UI::ListView::ReleaseState(List); }

        static void Build()
        {
            if (UI::Button::Build(S("grow"), SString_Literal(UI::GetArena(), S("Grow"))).Activated())
            {
                Rows[0].Height = 90.0f;
                Rows[199].Height = 30.0f;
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
        DO(engine, "wait --frames 3");
        const auto insetRow = QueryBox(engine, S("__row:1"));
        CHECK(QueryBox(engine, S("__row:2")).X == insetRow.X);
        const u64 before = QueryNumber(engine, S("query list --fields data"), { S("data"), S("lastVisibleRow") });
        DO(engine, "click grow --wait");
        DO(engine, "wait --frames 2");
        DO(engine, "assert __row:1.geometry.border.height == 90");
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
                Rows[i] = { .Key = (u64)(i + 1), .Height = 30.0f, .SpacingBefore = i > 0 ? 4.0f : 0.0f };
        }

        static void Prepend(i64 n)
        {
            for (i64 i = Count - 1; i >= 0; --i) Rows[i + n] = Rows[i];
            for (i64 i = 0; i < n; ++i)
                Rows[i] = { .Key = NextKey++, .Height = 30.0f, .SpacingBefore = i > 0 ? 4.0f : 0.0f };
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
        DO(engine, "wait --frames 3");

        DO(engine, "click prepend --wait");
        DO(engine, "wait --frames 2");
        CHECK(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) == 0.0f);
        CHECK(UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List) == 0);

        DO(engine, "scroll list down 200 --wait");
        DO(engine, "wait --frames 3");
        const f32 scrollBefore = UI::ListView::ScrollPixels(ListAnchorScrollApp::List);
        CHECK(scrollBefore > 100.0f);
        const i64 firstBefore = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        const u64 anchoredKey = ListAnchorScrollApp::Rows[firstBefore].Key;

        DO(engine, "click prepend --wait");
        DO(engine, "wait --frames 2");
        const i64 firstAfterPrepend = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        CHECK(ListAnchorScrollApp::Rows[firstAfterPrepend].Key == anchoredKey);
        CHECK(fabsf(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) - (scrollBefore + 5.0f * 34.0f)) < 1.0f);

        DO(engine, "click remove --wait");
        DO(engine, "wait --frames 2");
        const i64 firstAfterRemove = UI::ListView::FirstVisibleRow(ListAnchorScrollApp::List);
        CHECK(ListAnchorScrollApp::Rows[firstAfterRemove].Key == anchoredKey);
        CHECK(fabsf(UI::ListView::ScrollPixels(ListAnchorScrollApp::List) - (scrollBefore + 2.0f * 34.0f)) < 1.0f);

        Close(app);
    }
}
