#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/collections/command_palette.h"
#include "loopui/ui/components/composites/collections/filterable_list_view.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct InputPaletteNavigationApp
    {
        static constexpr const SChar* c_items[] = { S("Alpha"), S("Beta"), S("Gamma") };
        static constexpr u32 c_itemCount = 3;
        static inline UI::Input::ActionHandle s_ping = {};
        static inline UI::CommandPalette::State* s_palette = nullptr;
        static inline UI::FilterableListView::State* s_list = nullptr;
        static inline u32 s_beginPings = 0;
        static inline i32 s_palettePicked = -1;
        static inline i32 s_listPicked = -1;

        static u32 FilterRows(SString filter, UI::ListView::RowInfo* rows, u32* shown)
        {
            const u32 flen = SString_IsEmpty(filter) ? 0 : SString_Length(filter);
            const SChar* needle = flen ? SString_Cstr(filter) : nullptr;
            u32 count = 0;
            for (u32 i = 0; i < c_itemCount; ++i)
            {
                u32 k = 0;
                while (k < flen && c_items[i][k] && SChar_ToLowerAscii(c_items[i][k]) == SChar_ToLowerAscii(needle[k])) ++k;
                if (k != flen) continue;
                shown[count] = i;
                rows[count++] = { .Key = i + 1, .Height = UI::SizePixels(28) };
            }
            return count;
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            s_beginPings = 0;
            s_palettePicked = -1;
            s_listPicked = -1;
            s_ping = UI::Input::RegisterAction(S("test.beginPing"), UI::Input::ActionOptions{}.Label(S("Begin ping")).Default(Primary(u'k')));
            s_palette = UI::CommandPalette::MakeState();
            s_list = UI::FilterableListView::MakeState();
        }

        static void Shutdown()
        {
            UI::CommandPalette::ReleaseState(s_palette);
            UI::FilterableListView::ReleaseState(s_list);
        }

        static void Begin()
        {
            if (UI::Input::Use(s_ping)) ++s_beginPings;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(8));
            {
                if (UI::Button::Build(S("open_palette"), SString_Literal(frame, S("Open"))).Activated()) UI::CommandPalette::Open(s_palette);

                UI::FilterableListView::Begin(S("flv"), s_list,
                    UI::FilterableListView::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(180)));
                UI::ListView::RowInfo listRows[c_itemCount] = {};
                u32 listShown[c_itemCount] = {};
                const u32 listCount = FilterRows(UI::FilterableListView::FilterText(s_list), listRows, listShown);
                UI::FilterableListView::BeginList(s_list, { .Rows = { listRows, listCount } });
                UI::ListView::State* lv = UI::FilterableListView::List(s_list);
                for (i64 i = 0; i < UI::ListView::VisibleRowCount(lv); ++i)
                {
                    const i64 row = UI::ListView::VisibleRowIndex(lv, i);
                    UI::ListView::BeginRow(lv, row);
                    UI::Text(S("label"), SString_FromCStr(frame, c_items[listShown[row]]));
                    UI::ListView::EndRow(lv);
                }
                UI::FilterableListView::EndList(s_list);
                const UI::FilterableListView::Result flvRes = UI::FilterableListView::End(s_list);
                if (flvRes.ActivatedIndex >= 0 && flvRes.ActivatedIndex < (i64)listCount)
                    s_listPicked = (i32)listShown[flvRes.ActivatedIndex];
            }
            UI::EndContainer();

            UI::ListView::RowInfo palRows[c_itemCount] = {};
            u32 palShown[c_itemCount] = {};
            const u32 palCount = FilterRows(UI::CommandPalette::FilterText(s_palette), palRows, palShown);
            UI::CommandPalette::Begin(S("palette"), s_palette, { .Rows = { palRows, palCount } });
            if (UI::CommandPalette::AcceptsContent(s_palette))
            {
                UI::ListView::State* palList = UI::CommandPalette::List(s_palette);
                for (i64 row = UI::ListView::FirstVisibleRow(palList); row < UI::ListView::LastVisibleRow(palList) && row < (i64)palCount; ++row)
                {
                    UI::ListView::BeginRow(palList, row);
                    UI::Text(S("label"), SString_FromCStr(frame, c_items[palShown[row]]));
                    UI::ListView::EndRow(palList);
                }
            }
            const UI::CommandPalette::Result palRes = UI::CommandPalette::End(s_palette);
            if (palRes.ActivatedIndex >= 0 && palRes.ActivatedIndex < (i64)palCount)
                s_palettePicked = (i32)palShown[palRes.ActivatedIndex];
        }
    };

    void CommandPalette_EmptyResultsThenMatch_RestoresKeyboardCursor()
    {
        Session* app = OpenFor<InputPaletteNavigationApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        DO(engine, "key Primary+k");
        CHECK(InputPaletteNavigationApp::s_beginPings == 1);

        DO(engine, "click open_palette --wait");
        DO(engine, "assert __cp_content cursorIndex == 0");
        auto downTwice = [&]
        {
            auto* queue = Host::GetEvents(app->Host);
            EventQueue::Sink(queue).Key(Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
            EventQueue::Sink(queue).Key(Input::Keys::ArrowDown, Input::KeyPhase::Repeat, 0);
            DO(engine, "step 1");
        };
        downTwice();
        DO(engine, "assert __cp_content cursorIndex == 2");
        DO(engine, "type zzz --wait");
        DO(engine, "assert __cp_content count == 0");
        DO(engine, "assert __cp_content cursorIndex == -1");
        DO(engine, "key backspace");
        DO(engine, "key backspace");
        DO(engine, "key backspace");
        DO(engine, "type gam --wait");
        DO(engine, "assert __cp_content count == 1");
        DO(engine, "assert __cp_content cursorIndex == 0");
        DO(engine, "key enter --wait");
        CHECK(InputPaletteNavigationApp::s_palettePicked == 2);
        DO(engine, "key escape --wait");

        DO(engine, "type __flv_filter zzz --wait");
        DO(engine, "assert flv count == 0");
        DO(engine, "assert flv cursorIndex == -1");
        UI::FilterableListView::ClearFilter(InputPaletteNavigationApp::s_list);
        DO(engine, "step 2");
        DO(engine, "assert flv count == 3");
        DO(engine, "assert flv cursorIndex == 0");
        DO(engine, "key enter --wait");
        CHECK(InputPaletteNavigationApp::s_listPicked == 0);
        downTwice();
        DO(engine, "assert flv cursorIndex == 2");
        DO(engine, "key page-up --wait");
        DO(engine, "assert flv cursorIndex == 0");
        DO(engine, "click --text Beta --in flv --wait");
        CHECK(InputPaletteNavigationApp::s_listPicked == 1);
        DO(engine, "click open_palette --wait");
        DO(engine, "click --text Alpha --in __cp_content --wait");
        CHECK(InputPaletteNavigationApp::s_palettePicked == 0);

        Close(app);
    }

    struct FilterableListViewGeometryApp
    {
        static inline UI::FilterableListView::State* List = nullptr;
        static inline UI::Size Measured = {};
        static inline bool Custom = false;

        static void Initialize(SArena*, SArena*, const SChar*) { List = UI::FilterableListView::MakeState(); }
        static void Shutdown() { UI::FilterableListView::ReleaseState(List); }

        static void Build()
        {
            using namespace UI;
            ListView::RowInfo rows[] = { { .Key = 1, .Height = UI::SizePixels(16) }, { .Key = 2, .Height = UI::SizePixels(32), .DividerBefore = true } };
            const ListView::Model model = { rows, 2 };
            auto options = FilterableListView::Options{}.Large().Width(SizePixels(200)).Height(SizeFit())
                .Border(Border(2, 4, 3, 1)).BorderRadius(BorderRadius(32, 0, 32, 0)).ShowCloseButton().Divider(2);
            if (Custom) options.Padding(Padding(3, 7)).Row({ .BorderRadius = BorderRadius(5) });
            Measured = FilterableListView::ComputeHeight(options, model);
            FilterableListView::Begin(S("filter"), List, options);
            FilterableListView::BeginList(List, { .Rows = model });
            auto* list = FilterableListView::List(List);
            ListView::BeginRow(list, 0);
            ListView::EndRow(list);
            ListView::BeginRow(list, 1, Custom ? ElementOptions{}.BorderRadius(BorderRadius(1)) : ElementOptions{});
            ListView::EndRow(list);
            FilterableListView::EndList(List);
            FilterableListView::End(List);
        }
    };

    void FilterableListView_CustomSurface_MeasuresAndClampsIndividualRows()
    {
        using App = FilterableListViewGeometryApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        for (bool custom : { false, true })
        {
            App::Custom = custom;
            DO(engine, "step 3");
            const auto panel = QueryBox(engine, S("filter"));
            const auto first = QueryBox(engine, S("__row:1"));
            CHECK(panel.Height == (i32)App::Measured.Value);
            CHECK(custom ? first.X == panel.X + 8 : first.X > panel.X + 5);
            CHECK(first.Radius == (custom ? 5 : 8));
            CHECK(QueryBox(engine, S("__row:2")).Radius == (custom ? 1 : 16));
        }
        Close(app);
    }

    struct CommandPaletteFilterHeightApp
    {
        static inline UI::CommandPalette::State* Palette = nullptr;
        static inline UI::TextInput::State* BareClearable = nullptr;
        static inline bool ShowCloseButton = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Palette = UI::CommandPalette::MakeState();
            BareClearable = UI::TextInput::MakeState(64);
            ShowCloseButton = true;
            UI::CommandPalette::Open(Palette, 0);
        }

        static void Shutdown()
        {
            UI::CommandPalette::ReleaseState(Palette);
            UI::TextInput::ReleaseState(BareClearable);
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(8));
            TextInput::Build(S("bare_clearable"), BareClearable,
                TextInput::Options{}.Bare().Clearable().Width(SizePixels(240)).Border(Border(0, 0, 1, 0)));
            EndContainer();

            const bool tall = CommandPalette::CurrentPage(Palette) == 1;
            const u32 count = tall ? 20 : 2;
            ListView::RowInfo* rows = SArena_PushArray<ListView::RowInfo>(arena, count);
            const Size rowHeight = GetControlMetrics(ComponentSize::Medium).Height;
            for (u32 i = 0; i < count; ++i) rows[i] = { .Key = i + 1, .Height = rowHeight };

            CommandPalette::Params params = {};
            params.Rows = { rows, count };
            CommandPalette::Begin(S("palette"), Palette, params,
                    CommandPalette::Options{}.MaxHeight(SizePixels(180)).ShowCloseButton(ShowCloseButton));
            if (CommandPalette::AcceptsContent(Palette))
            {
                ListView::State* list = CommandPalette::List(Palette);
                for (i64 row = ListView::FirstVisibleRow(list); row < ListView::LastVisibleRow(list) && row < (i64)count; ++row)
                {
                    ListView::BeginRow(list, row);
                    Text(S("label"), SString_Literal(arena, S("Item")));
                    ListView::EndRow(list);
                }
            }
            CommandPalette::End(Palette);
        }
    };

    void CommandPalette_DrillAndClear_PreserveFilterHeight()
    {
        Session* app = OpenFor<CommandPaletteFilterHeightApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        DO(engine, "assert __cp_filter layout.flexShrink == 0");
        const u64 filterHeight = QueryBorderDim(engine, S("__cp_filter"), S("height"));
        CHECK(filterHeight != UINT64_MAX && filterHeight > 0);

        UI::CommandPalette::DrillIn(CommandPaletteFilterHeightApp::Palette, 1);
        DO(engine, "step 2");
        CHECK(QueryBorderDim(engine, S("__cp_filter"), S("height")) == filterHeight);
        CHECK(QueryBorderDim(engine, S("__cp_content"), S("height")) == 180);

        CommandPaletteFilterHeightApp::ShowCloseButton = false;
        UI::CommandPalette::DrillOut(CommandPaletteFilterHeightApp::Palette);
        DO(engine, "step 2");
        CHECK(QueryBorderDim(engine, S("__cp_filter"), S("height")) == filterHeight);

        UI::CommandPalette::DrillIn(CommandPaletteFilterHeightApp::Palette, 1);
        DO(engine, "step 2");
        CHECK(QueryBorderDim(engine, S("__cp_filter"), S("height")) == filterHeight);

        UI::CommandPalette::Close(CommandPaletteFilterHeightApp::Palette);
        DO(engine, "step 2");
        CHECK(QueryBorderDim(engine, S("bare_clearable"), S("height")) == filterHeight);
        DO(engine, "type bare_clearable hello --wait");
        CHECK(QueryBorderDim(engine, S("bare_clearable"), S("height")) == filterHeight);

        Close(app);
    }
}
