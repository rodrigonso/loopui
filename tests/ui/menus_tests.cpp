#include "tests/ui/interaction_app.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/menu_bar.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/settings.h"

namespace UiTests
{
    struct Panel
    {
        bool Open = false;
        f64 X = 0;
        f64 Y = 0;
        f64 Opacity = 1;
    };

    static Panel SubmenuPanel(Automation::Engine* engine)
    {
        const Json::Value* result =
            Automation::Result(Automation::Run(engine, S("query --type dropdownMenu --fields data.open,geometry.border,style.opacity")));
        if (!Json::IsArray(result)) return {};
        for (u32 i = 0; i < result->ArrayValue.Count; ++i)
        {
            const Json::Value* element = &result->ArrayValue.Items[i];
            const Json::Value* id = Json::Get(element, S("id"));
            if (!id || !SStr_Compare(Json::AsString(id), S("menu"))) continue;

            const auto* border = Json::Get(Json::Get(element, S("geometry")), S("border"));
            return {
                .Open = Json::AsBool(Json::Get(Json::Get(element, S("data")), S("open"))),
                .X = Json::AsNumber(Json::Get(border, S("x"))),
                .Y = Json::AsNumber(Json::Get(border, S("y"))),
                .Opacity = Json::AsNumber(Json::Get(Json::Get(element, S("style")), S("opacity")), 1),
            };
        }
        return {};
    }

    void DropdownMenu_SubmenuDismissal_KeepsPanelPosition()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        auto* engine = app->Engine;
        CHECK(UI::Settings::SetRoundnessPercent(320));
        DO(engine, "click open_menu --wait");
        const auto menu = QueryBox(engine, S("menu"));
        DO(engine, "click menu_more --wait");
        const Panel opened = SubmenuPanel(engine);
        CHECK(opened.Open && opened.Opacity == 1.0);
        const auto item = QueryBox(engine, S("menu_item"));
        const auto child = QueryBox(engine, S("menu_more_item"));
        const i32 inset = item.X - menu.X;
        CHECK(inset == 3 && child.X == opened.X + inset);
        CHECK(child.Y == QueryBox(engine, S("menu_more")).Y);
        CHECK(menu.Radius == item.Radius + inset && item.Radius == item.Height / 2 && child.Radius == item.Radius);

        DO(engine, "pointer move 620,20");
        DO(engine, "pointer down 620,20");
        DO(engine, "pointer up 620,20");
        for (u32 frame = 0; frame < 30; ++frame)
        {
            const Panel panel = SubmenuPanel(engine);
            if (panel.Open && panel.Opacity > 0.0 && !CHECK(panel.X == opened.X && panel.Y == opened.Y)) break;
            DO(engine, "wait --frames 1");
        }
        DO(engine, "assert menu.open == false");
        Close(app);
    }

    void DropdownMenu_Closed_SkipsItemBuilds()
    {
        Session* app = Open<0>();
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "assert menu_item missing");
        DO(app->Engine, "assert menu_more missing");
        DO(app->Engine, "assert menu_more_item missing");
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "assert menu_item");
        DO(app->Engine, "assert menu_more");
        DO(app->Engine, "assert menu_more_item missing");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert menu_item missing");
        Close(app);
    }

    struct MenuBarNavigationApp
    {
        static inline UI::MenuBar::State* Bar = nullptr;
        static inline UI::DropdownMenu::State* Context = nullptr;
        static inline SChar Picked[32] = {};
        static inline bool BottomBar = false;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Bar = UI::MenuBar::MakeState();
            Context = UI::DropdownMenu::MakeState();
            Picked[0] = 0;
            BottomBar = false;
        }

        static void Shutdown()
        {
            UI::MenuBar::ReleaseState(Bar);
            UI::DropdownMenu::ReleaseState(Context);
        }

        static void Pick(UI::DropdownMenu::ItemResult item, const SChar* id)
        {
            if (item.Activated()) SStr_Copy(Picked, id);
        }

        static void Build()
        {
            using namespace UI::DropdownMenu;
            SArena* frame = UI::GetArena();
            const auto label = [frame](const SChar* text) { return SString_FromCStr(frame, text); };
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Gap(UI::Sp(8)));
            UI::MenuBar::Options barOptions;
            if (BottomBar) barOptions.Position(UI::Position::Absolute).Inset(UI::Inset(UI::InsetAuto, 0, 0, 0));
            UI::MenuBar::Begin(S("bar"), Bar, barOptions);
            {
                UI::MenuBar::BeginMenu(S("file"), Bar, label(S("File")));
                State* file = UI::MenuBar::Menu(Bar);
                Pick(BuildItem(S("f_new"), file, label(S("New"))), S("f_new"));
                Pick(BuildItem(S("f_open"), file, label(S("Open"))), S("f_open"));
                BeginSubmenu(S("f_recent"), file, label(S("Recent")));
                Pick(BuildItem(S("f_r1"), file, label(S("One"))), S("f_r1"));
                Pick(BuildItem(S("f_r2"), file, label(S("Two"))), S("f_r2"));
                EndSubmenu(file);
                UI::MenuBar::EndMenu(Bar);
                UI::MenuBar::BeginMenu(S("edit"), Bar, label(S("Edit")));
                State* edit = UI::MenuBar::Menu(Bar);
                Pick(BuildItem(S("e_cut"), edit, label(S("Cut"))), S("e_cut"));
                UI::MenuBar::EndMenu(Bar);
                UI::MenuBar::BeginMenu(S("view"), Bar, label(S("View")));
                State* view = UI::MenuBar::Menu(Bar);
                Pick(BuildItem(S("v_zoom"), view, label(S("Zoom"))), S("v_zoom"));
                UI::MenuBar::EndMenu(Bar);
            }
            UI::MenuBar::End(Bar);
            UI::Button::Build(S("before"), label(S("Before")));
            UI::BeginContainer(S("area"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(60)).Clickable());
            const UI::ElementResult area = UI::EndContainer();
            if (area.MousePressed(Input::PointerButton::Right)) OpenAtMouse(Context);
            UI::EndContainer();

            Begin(S("context"), Context, Params{});
            BeginSubmenu(S("first"), Context, label(S("First")));
            BuildItem(S("one"), Context, label(S("One")));
            BuildItem(S("two"), Context, label(S("Two")));
            BuildItem(S("three"), Context, label(S("Three")));
            EndSubmenu(Context);
            BeginSubmenu(S("second"), Context, label(S("Second")));
            BuildItem(S("other"), Context, label(S("Other")));
            EndSubmenu(Context);
            Pick(BuildItem(S("c_one"), Context, label(S("One"))), S("c_one"));
            Pick(BuildItem(S("c_two"), Context, label(S("Two")), ItemOptions{}.Height(UI::SizePixels(16))), S("c_two"));
            End(Context);
        }
    };

    static Point32 CenterOf(Automation::Engine* engine, const SChar* id)
    {
        const auto box = QueryBox(engine, id);
        return { box.X + box.Width / 2, box.Y + box.Height / 2 };
    }

    void DropdownMenu_SubmenuMotion_LeavesParentTimingUnchanged()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        auto* engine = app->Engine;
        DO(engine, "click open_menu");
        DO(engine, "wait --frames 1 --delta-us 60000");
        DO(engine, "assert menu.style.opacity < 1");
        DO(engine, "wait");
        Pointer(engine, S("move"), CenterOf(engine, S("menu_more")));
        DO(engine, "wait --frames 1 --delta-us 75000");
        DO(engine, "wait --frames 1 --delta-us 60000");
        const Panel opened = SubmenuPanel(engine);
        CHECK(opened.Open && opened.Opacity == 1.0);
        Pointer(engine, S("move"), CenterOf(engine, S("menu_item")));
        DO(engine, "wait --frames 1 --delta-us 50000");
        DO(engine, "assert menu_more_item missing");
        DO(engine, "assert menu.open == true");
        Close(app);
    }

    struct TextEditorContextMenuApp
    {
        static inline UI::TextEditor::State* Editors[2] = {};
        static inline Point32 Probe[2] = {};
        static inline UI::DropdownMenu::State* Menu = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Menu = UI::DropdownMenu::MakeState();
            for (u32 i = 0; i < 2; ++i)
            {
                Editors[i] = UI::TextEditor::MakeState();
                UI::TextEditor::SetText(Editors[i], S("selected text"), 13);
                UI::TextEditor::SelectRange(Editors[i], 0, 13, i == 0);
            }
        }

        static void Shutdown()
        {
            UI::DropdownMenu::ReleaseState(Menu);
            for (auto* editor : Editors) UI::TextEditor::ReleaseState(editor);
        }

        static void Build()
        {
            using namespace UI::DropdownMenu;
            UI::BeginContainer(S("panes"), UI::ElementOptions{}.Row().Width(UI::SizeFill()));
            for (u32 i = 0; i < 2; ++i)
            {
                const auto result = UI::TextEditor::Build(i ? S("right") : S("left"), Editors[i],
                    UI::TextEditor::Options{}.Bare().ReadOnly(i != 0).Width(UI::SizePixels(260)).Height(UI::SizePixels(120)));
                if (i == 0) HandleContextMenu(Menu, result);
                else if (result.MousePressed(Input::PointerButton::Right)) OpenAtMouse(Menu);
                // Sample the space between words, away from glyphs and the caret.
                if (const auto rect = UI::TextEditor::CaretRect(Editors[i], 8))
                    Probe[i] = { rect->Left + 2, (rect->Top + rect->Bottom) / 2 };
            }
            UI::EndContainer();
            Begin(S("context"), Menu, {});
            BeginSubmenu(S("more"), Menu, SString_Literal(UI::GetArena(), S("More")));
            BuildItem(S("copy"), Menu, SString_Literal(UI::GetArena(), S("Copy")));
            EndSubmenu(Menu);
            End(Menu);
        }
    };

    void TextEditor_ContextMenu_PaintsOnlyTheOriginatingSelection()
    {
        using App = TextEditorContextMenuApp;
        Session* app = OpenFor<App>({ 800, 420 });
        auto* engine = app->Engine;
        DO(engine, "wait --frames 3");
        auto color = [engine](u32 pane)
        {
            const auto point = App::Probe[pane];
            SChar cmd[64];
            SStr_Format(cmd, S("ink --at %d,%d"), point.X, point.Y);
            return Json::AsString(Json::Get(Automation::Result(Do(engine, cmd, __LINE__)), S("color")));
        };
        SChar selected[16], background[16];
        SStr_Copy(selected, color(0));
        SStr_Copy(background, color(1));
        CHECK(SStr_Compare(selected, background) != 0);
        DO(engine, "key --action nav.contextMenu --wait");
        DO(engine, "assert context.cursorIndex == 0");
        CHECK(!SStr_Compare(selected, color(0)));
        CHECK(!SStr_Compare(background, color(1)));
        DO(engine, "key escape --wait");
        DO(engine, "click left --button right --wait");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert context.cursorIndex == 0");
        DO(engine, "assert __dm_content.state.keyboardFocus == active");
        DO(engine, "assert left.selectionStart == 0");
        DO(engine, "assert left.selectionEnd == 13");
        CHECK(!SStr_Compare(selected, color(0)));
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert copy");
        CHECK(!SStr_Compare(selected, color(0)));
        DO(engine, "key arrow-left --wait");
        DO(engine, "key escape --wait");
        DO(engine, "assert --in left --id __te_content .state.keyboardFocus == active");
        CHECK(!SStr_Compare(selected, color(0)));
        DO(engine, "click right --button right --wait");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert context.cursorIndex == 0");
        CHECK(!SStr_Compare(background, color(0)));
        CHECK(!SStr_Compare(selected, color(1)));
        DO(engine, "key escape --wait");
        CHECK(!SStr_Compare(selected, color(0)));
        CHECK(!SStr_Compare(background, color(1)));
        Close(app);
    }

    static Session* OpenMenuBarApp()
    {
        Session* app = OpenFor<MenuBarNavigationApp>();
        DO(app->Engine, "wait --frames 2");
        return app;
    }

    void MenuBar_DiagonalTravel_ProtectsPanelsAboveAndBelow()
    {
        for (bool bottom : { false, true })
        {
            Session* app = OpenMenuBarApp();
            auto* engine = app->Engine;
            MenuBarNavigationApp::BottomBar = bottom;
            DO(engine, "wait --frames 2");
            DO(engine, "click file --wait");
            const auto file = QueryBox(engine, S("file"));
            const auto edit = QueryBox(engine, S("edit"));
            const auto panel = QueryBox(engine, S("file_menu"));
            CHECK(bottom ? panel.Y + panel.Height <= file.Y : panel.Y >= file.Y + file.Height);
            const Point32 crossing = { edit.X + 5, bottom ? edit.Y + 3 : edit.Y + edit.Height - 3 };
            Pointer(engine, S("move"), crossing);
            DO(engine, "assert bar.openIndex == 0");
            Pointer(engine, S("move"), CenterOf(engine, bottom ? S("f_recent") : S("f_new")));
            DO(engine, "wait --frames 16");
            DO(engine, "assert bar.openIndex == 0");

            Pointer(engine, S("move"), CenterOf(engine, S("file")));
            Pointer(engine, S("move"), crossing);
            DO(engine, "wait --frames 8");
            Pointer(engine, S("move"), { crossing.X + 1, crossing.Y });
            DO(engine, "wait --frames 5");
            DO(engine, "assert bar.openIndex == 0");
            DO(engine, "wait --frames 1");
            DO(engine, "assert bar.openIndex == 1");
            Close(app);
        }
    }

    void DropdownMenu_ContextSubmenus_ProtectDiagonalsButSwitchOnReversal()
    {
        for (bool left : { false, true })
        {
            Session* app = OpenFor<MenuBarNavigationApp>({ 340, 400 });
            auto* engine = app->Engine;
            DO(engine, "wait --frames 2");
            const auto area = QueryBox(engine, S("area"));
            const Point32 anchor = { area.X + (left ? area.Width - 20 : 20), area.Y + 10 };
            Pointer(engine, S("move"), anchor);
            Pointer(engine, S("down"), anchor, S("right"));
            Pointer(engine, S("up"), anchor, S("right"));
            DO(engine, "wait --frames 2");
            const Point32 first = CenterOf(engine, S("first"));
            const Point32 second = CenterOf(engine, S("second"));
            Pointer(engine, S("move"), first);
            DO(engine, "wait --frames 1 --delta-us 74999");
            DO(engine, "assert one missing");
            DO(engine, "wait --frames 1 --delta-us 1");
            DO(engine, "assert one");
            const Point32 child = CenterOf(engine, S("three"));
            CHECK(left ? child.X < first.X : child.X > first.X);
            const i32 direction = left ? -1 : 1;
            const Point32 crossing = { first.X + direction * QueryBox(engine, S("first")).Width / 3, second.Y };
            Pointer(engine, S("move"), crossing);
            DO(engine, "assert second.state.hot == true");
            DO(engine, "assert context.cursorIndex == 0");
            Pointer(engine, S("move"), { crossing.X - direction, crossing.Y });
            DO(engine, "assert one");
            Pointer(engine, S("move"), child);
            DO(engine, "wait --frames 16");
            DO(engine, "assert three");
            Pointer(engine, S("move"), first);
            Pointer(engine, S("move"), crossing);
            Pointer(engine, S("move"), { crossing.X - direction * 6, crossing.Y });
            DO(engine, "assert other");
            DO(engine, "wait --frames 1");
            DO(engine, "assert one missing");
            Pointer(engine, S("move"), second);
            Pointer(engine, S("move"), first);
            DO(engine, "assert one");
            DO(engine, "assert other missing");
            Pointer(engine, S("move"), crossing);
            DO(engine, "assert context.cursorIndex == 0");
            Pointer(engine, S("down"), crossing);
            Pointer(engine, S("up"), crossing);
            DO(engine, "assert other");
            Close(app);
        }
    }

    void MenuBar_KeyboardNavigation_WrapsAndRestoresFocus()
    {
        Session* app = OpenMenuBarApp();
        Automation::Engine* engine = app->Engine;
        DO(engine, "click before --wait");
        DO(engine, "key --action nav.focusMenuBar --wait");
        DO(engine, "assert file.state.keyboardFocus == hot");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert edit.state.keyboardFocus == hot");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert edit_menu.open == true");
        DO(engine, "assert edit_menu.cursorIndex == 0");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert view_menu.open == true");
        DO(engine, "assert edit_menu.open == false");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert bar.openIndex == 0");
        DO(engine, "key arrow-down --wait");
        DO(engine, "key arrow-down --wait");
        DO(engine, "key arrow-right --wait");
        DO(engine, "assert f_r1");
        DO(engine, "assert bar.openIndex == 0");
        DO(engine, "key arrow-left --wait");
        DO(engine, "key arrow-left --wait");
        DO(engine, "assert bar.openIndex == 2");
        DO(engine, "key escape --wait");
        DO(engine, "assert view_menu.open == false");
        DO(engine, "assert view.state.keyboardFocus == hot");
        DO(engine, "key arrow-down --wait");
        Pointer(engine, S("move"), CenterOf(engine, S("edit")));
        DO(engine, "wait --frames 2");
        DO(engine, "assert edit_menu.open == true");
        DO(engine, "key escape --wait");
        DO(engine, "assert edit.state.keyboardFocus == hot");
        DO(engine, "key escape --wait");
        DO(engine, "assert before.state.keyboardFocus != none");
        DO(engine, "key --action nav.focusMenuBar --wait");
        DO(engine, "assert file.state.keyboardFocus == hot");
        DO(engine, "key tab --wait");
        DO(engine, "assert before.state.keyboardFocus == hot");
        if (S_PLATFORM_WINDOWS)
        {
            DO(engine, "key alt-left --wait");
            DO(engine, "assert file.state.keyboardFocus == hot");
            DO(engine, "key alt-left --wait");
            DO(engine, "assert before.state.keyboardFocus != none");
        }
        Close(app);
    }

    void MenuBar_PressDragRelease_ActivatesItemUnderPointer()
    {
        Session* app = OpenMenuBarApp();
        Automation::Engine* engine = app->Engine;
        const Point32 file = CenterOf(engine, S("file"));
        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        DO(engine, "wait --frames 2");
        DO(engine, "assert file_menu.open == true");
        const Point32 open = CenterOf(engine, S("f_open"));
        Pointer(engine, S("move"), open);
        Pointer(engine, S("up"), open);
        DO(engine, "wait --frames 2");
        CHECK(!SStr_Compare(MenuBarNavigationApp::Picked, S("f_open")));
        DO(engine, "assert file_menu.open == false");

        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        Pointer(engine, S("up"), file);
        DO(engine, "wait --frames 2");
        DO(engine, "assert file_menu.open == true");
        Pointer(engine, S("move"), CenterOf(engine, S("edit")));
        DO(engine, "wait --frames 1");
        DO(engine, "assert bar.openIndex == 1");
        DO(engine, "assert file_menu.open == false");
        DO(engine, "assert edit_menu.open == true");
        Pointer(engine, S("move"), CenterOf(engine, S("view")));
        DO(engine, "wait --frames 1");
        DO(engine, "assert bar.openIndex == 2");
        DO(engine, "assert edit_menu.open == false");
        DO(engine, "assert view_menu.open == true");
        Pointer(engine, S("move"), CenterOf(engine, S("edit")));
        DO(engine, "wait --frames 1");
        Pointer(engine, S("move"), file);
        DO(engine, "wait --frames 2");
        DO(engine, "assert bar.openIndex == 0");
        DO(engine, "assert file_menu.open == true");
        DO(engine, "assert edit_menu.open == false");
        DO(engine, "assert view_menu.open == false");
        DO(engine, "key escape --wait");

        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        Pointer(engine, S("move"), CenterOf(engine, S("f_recent")));
        DO(engine, "wait --frames 20");
        const Point32 two = CenterOf(engine, S("f_r2"));
        Pointer(engine, S("move"), two);
        Pointer(engine, S("up"), two);
        DO(engine, "wait --frames 2");
        CHECK(!SStr_Compare(MenuBarNavigationApp::Picked, S("f_r2")));

        Pointer(engine, S("move"), file);
        Pointer(engine, S("down"), file);
        Pointer(engine, S("move"), { 600, 450 });
        Pointer(engine, S("up"), { 600, 450 });
        DO(engine, "wait --frames 2");
        DO(engine, "assert file_menu.open == false");

        CHECK(UI::Settings::SetRoundnessPercent(320));
        const Point32 area = CenterOf(engine, S("area"));
        Pointer(engine, S("move"), area);
        Pointer(engine, S("down"), area, S("right"));
        Pointer(engine, S("up"), area, S("right"));
        DO(engine, "wait --frames 2");
        DO(engine, "assert context.open == true");
        const auto panel = QueryBox(engine, S("context"));
        const auto compact = QueryBox(engine, S("c_two"));
        const i32 inset = compact.X - panel.X;
        CHECK(compact.Radius == compact.Height / 2 && compact.X > QueryBox(engine, S("c_one")).X);
        CHECK(compact.Y + compact.Height + inset == panel.Y + panel.Height);
        DO(engine, "key escape --wait");
        Pointer(engine, S("down"), area, S("right"));
        DO(engine, "wait --frames 2");
        const Point32 second = CenterOf(engine, S("c_two"));
        Pointer(engine, S("move"), second);
        Pointer(engine, S("up"), second, S("right"));
        DO(engine, "wait --frames 2");
        CHECK(!SStr_Compare(MenuBarNavigationApp::Picked, S("c_two")));
        DO(engine, "assert context.open == false");
        Close(app);
    }

    void DropdownMenu_TypeAhead_OpensSubmenusAndActivatesItems()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "key m --wait");
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert menu_more_item");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "click open_menu --wait");
        DO(app->Engine, "key i --wait");
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert menu.open == false");
        Close(app);
    }

    struct DropdownMenuStructureApp
    {
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline u32 Offset = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Menu = UI::DropdownMenu::MakeState();
            Offset = 0;
        }

        static void Shutdown() { UI::DropdownMenu::ReleaseState(Menu); }

        static void Build()
        {
            using namespace UI::DropdownMenu;
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            const UI::Button::Result open = UI::Button::Build(S("open"), SString_Literal(frame, S("Open")));
            if (open.Activated()) UI::DropdownMenu::Open(Menu);
            if (UI::Button::Build(S("next"), SString_Literal(frame, S("Next"))).Activated()) Offset += 4;
            UI::EndContainer();

            Begin(S("menu"), Menu, Params::FromResult(open));
            Separator(Menu);
            SectionHeader(Menu, SString_Literal(frame, S("Group")));
            BuildItem(S("a"), Menu, SString_Literal(frame, S("A")));
            Separator(Menu);
            Separator(Menu);
            BuildItem(S("b"), Menu, SString_Literal(frame, S("B")));
            SectionHeader(Menu, SString_Literal(frame, S("Group")));
            BuildItem(S("c"), Menu, SString_Literal(frame, S("C")));
            for (u32 i = 0; i < 4; i++)
            {
                BeginSubmenu(UI::KeyedID(S("sub"), Offset + i), Menu, SString_Literal(frame, S("Sub")));
                BuildItem(UI::KeyedID(S("sub_item"), Offset + i), Menu, SString_Literal(frame, S("Inner")));
                EndSubmenu(Menu);
            }
            for (u32 i = 0; i < 300; i++) BuildItem(UI::KeyedID(S("extra"), i), Menu, SString_Literal(frame, S("Extra")));
            Separator(Menu);
            End(Menu);
        }
    };

    void DropdownMenu_ChangingStructure_ResolvesCurrentSubmenuItems()
    {
        Session* app = OpenFor<DropdownMenuStructureApp>();
        DO(app->Engine, "click open --wait");
        CHECK(QueryCount(app->Engine, S("query --type divider")) == 1);
        DO(app->Engine, "key escape --wait");
        for (u32 round = 0; round < 6; round++)
        {
            SChar line[64];
            DO(app->Engine, "click next --wait");
            DO(app->Engine, "click open --wait");
            SStr_Format(line, S("click sub:%u --wait"), DropdownMenuStructureApp::Offset);
            Do(app->Engine, line, __LINE__);
            SStr_Format(line, S("assert sub_item:%u"), DropdownMenuStructureApp::Offset);
            Do(app->Engine, line, __LINE__);
            DO(app->Engine, "key escape --wait");
            DO(app->Engine, "key escape --wait");
        }
        CHECK(DropdownMenuStructureApp::Offset == 24);
        Close(app);
    }
}
