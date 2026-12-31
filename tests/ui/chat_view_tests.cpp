#include "tests/ui/support.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/fields/markdown.h"
#include "loopui/ui/components/primitives/container.h"

namespace UiTests
{
    struct ChatViewApp
    {
        static constexpr u64 c_keys = 1200;
        static constexpr u64 c_streamKey = c_keys - 1;

        struct State
        {
            UI::ChatView::State* Chat = nullptr;
            UI::Markdown::State* Reply = nullptr;
            UI::Accordion::State* Details = nullptr;
            UI::ChatView::Result Result = {};
            u64 DetailsKey = 0;
            u16 DetailsHeight = 200;
            u64 First = 600;
            i64 Count = 600;
            u16 PaddingTop = 0;
            u16 PaddingBottom = 0;
            UI::ElementID Rows[c_keys] = {};
            u32 KeyCalls = 0;
            u32 Built = 0;
            u64 FirstBuiltKey = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Chat = UI::ChatView::MakeState();
            g->Reply = UI::Markdown::MakeState();
            g->Details = UI::Accordion::MakeState();
        }
        static void Shutdown()
        {
            UI::Accordion::ReleaseState(g->Details);
            UI::Markdown::ReleaseState(g->Reply);
            UI::ChatView::ReleaseState(g->Chat);
        }

        static u64 KeyAt(i64 row, void*)
        {
            ++g->KeyCalls;
            return g->First + (u64)row;
        }

        static void BuildDetails(u64 key)
        {
            UI::Accordion::Begin(S("details"), g->Details, UI::Accordion::Options{}.Bare());
            UI::Accordion::BeginItem(g->Details, key);
            UI::Accordion::BuildHeader(g->Details, SString_Literal(UI::GetArena(), S("Details")));
            if (UI::Accordion::AcceptsContent(g->Details)) UI::MakeElement(S("body"), UI::ElementOptions{}.Height(UI::SizePixels(g->DetailsHeight)));
            if (UI::Accordion::EndItem(g->Details).Toggled) UI::ChatView::HoldRow(g->Chat, key);
            UI::Accordion::End(g->Details);
        }

        static void Build()
        {
            g->KeyCalls = g->Built = 0;
            g->FirstBuiltKey = 0;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::ChatView::Begin(S("chat"), g->Chat, { .Count = g->Count, .KeyAt = KeyAt },
                UI::ChatView::Options{}.RowGap(10).ContentPadding(g->PaddingTop, g->PaddingBottom));
            for (i64 row; UI::ChatView::NextRow(g->Chat, &row); ++g->Built)
            {
                const u64 key = g->First + (u64)row;
                if (g->Built == 0) g->FirstBuiltKey = key;
                g->Rows[key] = UI::ChatView::BeginRow(g->Chat, row).ID;
                if (key == c_streamKey) UI::Markdown::Build(S("reply"), g->Reply, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly));
                else UI::Button::Build(UI::KeyedID(S("message"), key), SString_Literal(UI::GetArena(), S("Message")),
                    UI::Button::Options{}.Height(UI::SizePixels((u16)(24 + key * 37 % 171))));
                if (key == g->DetailsKey) BuildDetails(key);
                UI::ChatView::EndRow(g->Chat);
            }
            g->Result = UI::ChatView::End(g->Chat);
            UI::EndContainer();
        }

        static i32 Top(u64 key) { return ShownRect(g->Rows[key]).Top; }
        static i32 Bottom(u64 key) { return ShownRect(g->Rows[key]).Bottom; }
        static void Stream(Session* app)
        {
            static constexpr const SChar* c_text = S("Some *words* of a reply.\n\n- and\n- a list\n\n");
            UI::Markdown::Append(g->Reply, c_text, SStr_Length(c_text));
            DO(app->Engine, "step 1");
        }
    };

    void ChatView_ContentPadding_ScrollsWithRowsAndKeepsPlace()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        App::g->PaddingTop = 30;
        App::g->PaddingBottom = 60;
        DO(app->Engine, "wait");
        CHECK(App::Bottom(App::c_streamKey) == 420);
        App::g->PaddingBottom = 90;
        App::Stream(app);
        CHECK(App::Bottom(App::c_streamKey) == 390 && App::g->Result.AtEnd);

        DO(app->Engine, "scroll chat --by 0,-100 --wait");
        const i32 held = App::Bottom(1197);
        --App::g->Count;
        DO(app->Engine, "step 1");
        ++App::g->Count;
        DO(app->Engine, "step 1");
        CHECK(App::Bottom(1197) == held);
        CHECK(App::Top(1198) == held + 10);

        UI::ChatView::ScrollToRow(App::g->Chat, 600);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(App::Top(600) == 30 && App::Top(601) == App::Bottom(600) + 10);
        App::g->First -= 100;
        App::g->Count += 100;
        DO(app->Engine, "step 1");
        CHECK(App::Top(600) == 30);
        DO(app->Engine, "wait");
        CHECK(App::Top(600) == 30 && App::Bottom(599) == 20);
        Close(app);
    }

    void ChatView_ScrollToRow_AlignsRowsNeverBuiltBefore()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        App::g->PaddingTop = 30;
        App::g->PaddingBottom = 60;
        DO(app->Engine, "wait");
        static constexpr u64 c_targets[] = { 700, 1100, 1095, 640, 641 };
        for (const u64 key : c_targets)
        {
            UI::ChatView::ScrollToRow(App::g->Chat, key);
            DO(app->Engine, "step 1");
            DO(app->Engine, "wait");
            CHECK(App::Top(key) == 30 && !App::g->Result.AtEnd);
            UI::ChatView::ScrollToRow(App::g->Chat, key + 50, UI::ScrollAlignment::End);
            DO(app->Engine, "step 1");
            DO(app->Engine, "wait");
            CHECK(App::Bottom(key + 50) == 420 && !App::g->Result.AtEnd);
        }

        UI::ChatView::ScrollToRow(App::g->Chat, 5);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(App::Bottom(691) == 420);

        UI::ChatView::ScrollToRow(App::g->Chat, 900, UI::ScrollAlignment::Center);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(abs((App::Top(900) + App::Bottom(900)) / 2 - (30 + 420) / 2) <= 2 && !App::g->Result.AtEnd);

        UI::ChatView::ScrollToRow(App::g->Chat, App::c_streamKey);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(App::g->Result.AtEnd && App::Bottom(App::c_streamKey) == 420);
        App::Stream(app);
        CHECK(App::Bottom(App::c_streamKey) == 420);
        Close(app);
    }

    void ChatView_ScrollToRowWhileStreaming_ArrivesUnlessScrolledAway()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        for (i32 step = 0; step < 20; ++step) App::Stream(app);
        UI::ChatView::ScrollToRow(App::g->Chat, App::c_streamKey);
        for (i32 step = 0; step < 90; ++step) App::Stream(app);
        CHECK(App::Top(App::c_streamKey) == 0 && !App::g->Result.AtEnd);

        UI::ChatView::ScrollToRow(App::g->Chat, 700);
        DO(app->Engine, "step 3");
        DO(app->Engine, "scroll chat --by 0,120 --wait");
        CHECK(App::Top(700) != 0);
        const i32 held = App::Top(702);
        DO(app->Engine, "step 10");
        CHECK(App::Top(702) == held);
        Close(app);
    }

    void ChatView_StreamedReply_StaysInViewWithBoundedWork()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        for (i32 step = 0; step < 60; ++step) App::Stream(app);
        DO(app->Engine, "perf --reset");
        for (i32 step = 0; step < 20; ++step)
        {
            App::Stream(app);
            CHECK(App::Bottom(App::c_streamKey) == 480);
            CHECK(App::g->Built < 20 && App::g->KeyCalls < 30);
            CHECK(App::g->Result.AtEnd && !App::g->Result.NearStart);
        }
        DO(app->Engine, "perf text.markdownLines <= 200");
        DO(app->Engine, "perf text.paragraphs <= 200");
        DO(app->Engine, "assert chat atEnd == true");
        DO(app->Engine, "assert chat count == 600");
        DO(app->Engine, "assert chat lastVisibleRow == 600");
        Close(app);
    }

    void ChatView_ScrolledUpWhileStreaming_StaysPutUntilScrolledToEnd()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        for (i32 step = 0; step < 10; ++step) App::Stream(app);
        DO(app->Engine, "scroll chat --by 0,-200 --wait");
        CHECK(!App::g->Result.AtEnd);
        const i32 held = App::Top(App::c_streamKey);
        for (i32 step = 0; step < 10; ++step)
        {
            App::Stream(app);
            CHECK(App::Top(App::c_streamKey) == held);
        }
        UI::ChatView::ScrollToEnd(App::g->Chat);
        DO(app->Engine, "step 2");
        CHECK(App::g->Result.AtEnd);
        App::Stream(app);
        CHECK(App::Bottom(App::c_streamKey) == 480);
        Close(app);
    }

    void ChatView_NearStart_AsksForOlderRowsAndKeepsPlace()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "click chat --offset 630,10");
        DO(app->Engine, "key --action edit.moveDocumentStart");
        DO(app->Engine, "wait");
        CHECK(App::g->Result.NearStart && !App::g->Result.AtEnd);
        CHECK(App::Top(600) == 0);
        App::g->First -= 100;
        App::g->Count += 100;
        DO(app->Engine, "step 1");
        CHECK(App::Top(600) == 0);
        DO(app->Engine, "step 1");
        CHECK(!App::g->Result.NearStart);
        Close(app);
    }

    void ChatView_ScrollKeys_MoveTranscriptFromItOrFromMessage()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        App::g->Count = 599;
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        DO(app->Engine, "key tab");
        DO(app->Engine, "key arrow-up --wait");
        CHECK(App::Bottom(1198) == 480 + (i32)UI::ScrollPixelsFromDelta(1.0f, ::Input::ScrollUnit::Line));
        CHECK(!App::g->Result.AtEnd);
        DO(app->Engine, "key --action edit.moveDocumentEnd");
        DO(app->Engine, "wait");
        CHECK(App::g->Result.AtEnd && App::Bottom(1198) == 480);

        UI::SetKeyboardFocus(UI::FirstChildOf(UI::GetElement(App::g->Rows[1198]))->ID);
        DO(app->Engine, "key page-up --wait");
        CHECK(!App::g->Result.AtEnd);
        Close(app);
    }

    void ChatView_TabBetweenMessages_KeepsFocusedOneInView()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "scroll chat --by 0,-5000 --wait");
        DO(app->Engine, "key tab");
        for (i32 step = 0; step < 24; ++step)
        {
            if (step < 12) DO(app->Engine, "key tab --wait");
            else DO(app->Engine, "key shift+tab --wait");
            const UI::Element* focused = UI::GetElement(UI::GetKeyboardFocus().TargetID);
            CHECK(focused && focused->Is<UI::Button::Result>());
            const Physical::Rect shown = ShownRect(focused->ID);
            CHECK(shown.Top >= 0 && shown.Bottom <= 480);
        }
        Close(app);
    }

    void ChatView_HeldRow_StaysPutAsItExpandsAndFollowsAgainOnceCollapsed()
    {
        using App = ChatViewApp;
        for (const bool reducedMotion : { true, false })
        {
            Session* app = OpenFor<App>({ 640, 480 }, reducedMotion);
            App::g->DetailsKey = 1198;
            DO(app->Engine, "wait");
            const i32 top = App::Top(1198);
            const i32 height = App::Bottom(1198) - top;
            for (i32 toggle = 0; toggle < 2; ++toggle)
            {
                DO(app->Engine, "click --in chat --type accordionHeader");
                for (i32 step = 0; step < 60; ++step)
                {
                    App::Stream(app);
                    CHECK(App::Top(1198) == top);
                }
                CHECK(App::Bottom(1198) - top >= height + 200 && !App::g->Result.AtEnd);

                DO(app->Engine, "click --in chat --type accordionHeader");
                DO(app->Engine, "wait");
                CHECK(App::Top(1198) == top && !App::g->Result.AtEnd);
                UI::Markdown::SetText(App::g->Reply, S(""), 0);
                DO(app->Engine, "step 1");
                DO(app->Engine, "wait");
                CHECK(App::g->Result.AtEnd && App::Top(1198) == top);
            }
            App::Stream(app);
            CHECK(App::g->Result.AtEnd && App::Bottom(App::c_streamKey) == 480);
            Close(app);
        }
    }

    void ChatView_HeldRow_KeepsFollowingUntilItChanges()
    {
        using App = ChatViewApp;
        Session* app = OpenFor<App>();
        App::g->DetailsKey = 1198;
        DO(app->Engine, "wait");
        UI::ChatView::HoldRow(App::g->Chat, 1198);
        for (i32 step = 0; step < 3; ++step) App::Stream(app);
        CHECK(App::g->Result.AtEnd && App::Bottom(App::c_streamKey) == 480);

        const i32 top = App::Top(1198);
        UI::Accordion::SetExpanded(App::g->Details, 1198, true);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(!App::g->Result.AtEnd && App::Top(1198) == top);

        UI::ChatView::HoldRow(App::g->Chat, 1198);
        UI::ChatView::ScrollToEnd(App::g->Chat);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        UI::Accordion::SetExpanded(App::g->Details, 1198, false);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        CHECK(App::g->Result.AtEnd && App::Bottom(App::c_streamKey) == 480);
        Close(app);
    }

    void ChatView_CollapsingRowAtBottom_KeepsRowsInPlaceOnCollapseFrame()
    {
        using App = ChatViewApp;
        for (const u16 detailsHeight : { (u16)200, (u16)400 })
        {
            for (const bool nearBottom : { false, true })
            {
                Session* app = OpenFor<App>({ 640, 480 }, true);
                App::g->DetailsKey = 1198;
                App::g->DetailsHeight = detailsHeight;
                UI::Accordion::SetExpanded(App::g->Details, 1198, true);
                DO(app->Engine, "wait");
                CHECK(App::g->Result.AtEnd && App::Bottom(App::c_streamKey) == 480);

                if (nearBottom)
                {
                    DO(app->Engine, "scroll chat --by 0,-20 --wait");
                    CHECK(!App::g->Result.AtEnd && App::Bottom(App::c_streamKey) > 480);
                }

                UI::Accordion::SetExpanded(App::g->Details, 1198, false);
                DO(app->Engine, "step 1");
                const i32 collapsedTop = App::Top(1198);
                CHECK(App::Bottom(App::c_streamKey) == 480);
                if (detailsHeight == 200) CHECK(App::Top(App::g->FirstBuiltKey) <= 0);

                DO(app->Engine, "wait");
                CHECK(App::g->Result.AtEnd && App::Bottom(App::c_streamKey) == 480);
                CHECK(App::Top(1198) == collapsedTop && App::Top(App::g->FirstBuiltKey) <= 0);
                Close(app);
            }
        }
    }

    struct ChatSelectionApp
    {
        static constexpr u64 c_last = 29;

        struct State
        {
            UI::ChatView::State* Chat = nullptr;
            UI::DropdownMenu::State* Menu = nullptr;
            UI::Markdown::State* Documents[c_last + 1] = {};
            UI::ElementID Rows[c_last + 1] = {};
            UI::ElementID Shown[c_last + 1] = {};
            u64 First = 1;
            u64 Last = c_last;
            bool CopyMarkdown = false;
            u32 Clicks = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Chat = UI::ChatView::MakeState();
            g->Menu = UI::DropdownMenu::MakeState();
        }
        static void Shutdown()
        {
            UI::DropdownMenu::ReleaseState(g->Menu);
            for (UI::Markdown::State* document : g->Documents) UI::Markdown::ReleaseState(document);
            UI::ChatView::ReleaseState(g->Chat);
        }

        static u64 KeyAt(i64 row, void*) { return g->First + (u64)row; }

        static UI::Markdown::State* MarkdownAt(i64 row, void*)
        {
            const u64 key = KeyAt(row, nullptr);
            if (key % 3 == 0) return nullptr;
            UI::Markdown::State*& document = g->Documents[key];
            if (!document)
            {
                SChar text[96];
                document = UI::Markdown::MakeState();
                UI::Markdown::SetText(document, text, SStr_Format(text, S("Message **%u**\n\n[link](https://example.com) here"), (u32)key));
            }
            return document;
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::ChatView::Begin(S("chat"), g->Chat, { .Count = (i64)(g->Last - g->First + 1), .KeyAt = KeyAt, .MarkdownAt = MarkdownAt },
                UI::ChatView::Options{}.RowGap(10));
            for (i64 row; UI::ChatView::NextRow(g->Chat, &row);)
            {
                const u64 key = KeyAt(row, nullptr);
                g->Rows[key] = UI::ChatView::BeginRow(g->Chat, row).ID;
                if (UI::Markdown::State* document = MarkdownAt(row, nullptr))
                {
                    const auto result = UI::Markdown::Build(UI::KeyedID(S("doc"), key), document,
                        UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly).CopyMarkdown(g->CopyMarkdown));
                    g->Shown[key] = result.Box->ID;
                    g->Clicks += !!result.ClickedUrl;
                    UI::DropdownMenu::HandleContextMenu(g->Menu, result);
                }
                else UI::Text(S("tool"), SString_Literal(UI::GetArena(), S("Ran a tool")));
                UI::ChatView::EndRow(g->Chat);
            }
            UI::DropdownMenu::HandleContextMenu(g->Menu, UI::ChatView::End(g->Chat));
            UI::DropdownMenu::Begin(S("menu"), g->Menu, {});
            if (UI::DropdownMenu::AcceptsContent(g->Menu))
            {
                if (UI::DropdownMenu::BuildItem(S("select_all"), g->Menu, SString_Literal(UI::GetArena(), S("Select all"))).Activated())
                    UI::ChatView::SelectAll(g->Chat);
                if (UI::DropdownMenu::BuildItem(S("select_none"), g->Menu, SString_Literal(UI::GetArena(), S("Select none"))).Activated())
                    UI::ChatView::ClearSelection(g->Chat);
            }
            UI::DropdownMenu::End(g->Menu);
            UI::EndContainer();
        }

        static Physical::Point StartOf(u64 key)
        {
            const Physical::Rect shown = ShownRect(g->Shown[key]);
            return { shown.Left, shown.Top + 4 };
        }
        static Physical::Point EndOf(u64 key)
        {
            const Physical::Rect shown = ShownRect(g->Shown[key]);
            return { shown.Right - 2, shown.Bottom - 4 };
        }
        static void Pointer(Session* app, const SChar* action, Physical::Point at, const SChar* rest = S(""))
        {
            const Logical::Point point = UI::ToLogical(at);
            SChar command[96];
            SStr_Format(command, S("pointer %ls %g,%g %ls"), action, point.X, point.Y, rest);
            Do(app->Engine, command, __LINE__);
        }
        static void Drag(Session* app, Physical::Point from, Physical::Point to)
        {
            Pointer(app, S("down"), from);
            Pointer(app, S("move"), to);
            Pointer(app, S("up"), to);
        }
        static bool Copies(Session* app, const SChar* expected)
        {
            Clipboard::SetText(S("nothing"), 7);
            DO(app->Engine, "key --action edit.copy");
            const SArenaTemp scratch = SArena_BeginScratch();
            const SChar* text = Clipboard::GetText(scratch.Arena);
            const bool same = text && SStr_Compare(text, expected) == 0;

            SArena_EndScratch(scratch);
            return same;
        }
        static bool CopiesMessages(Session* app, u64 first, u64 last)
        {
            SChar expected[2048] = {};
            FormatMessages(expected, first, last);
            return Copies(app, expected);
        }
        static bool SelectsMessages(u64 first, u64 last)
        {
            SChar expected[2048] = {};
            FormatMessages(expected, first, last);
            const auto text = UI::ChatView::SelectedText(g->Chat);
            return text.Length && SStr_Compare(text.Data, expected) == 0;
        }
        static void FormatMessages(SChar (&text)[2048], u64 first, u64 last)
        {
            u32 length = 0;
            for (u64 key = first; key <= last; ++key)
                if (key % 3) length += SStr_Format(text + length, 64, S("%lsMessage %u\n\nlink here"), length ? S("\n\n") : S(""), (u32)key);
        }
    };

    void ChatView_DragAcrossMessages_CopiesThemInOrder()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        App::Drag(app, App::StartOf(25), App::EndOf(28));
        CHECK(App::CopiesMessages(app, 25, 28));
        App::Drag(app, App::EndOf(28), App::StartOf(25));
        CHECK(App::CopiesMessages(app, 25, 28));

        App::g->CopyMarkdown = true;
        DO(app->Engine, "step 1");
        CHECK(App::Copies(app, S("Message **25**\n\n[link](https://example.com) here\n\nMessage **26**\n\n[link](https://example.com) here\n\n"
            "Message **28**\n\n[link](https://example.com) here")));
        App::g->CopyMarkdown = false;

        App::Drag(app, App::StartOf(25), App::EndOf(26));
        App::Drag(app, App::StartOf(28), App::EndOf(28));
        CHECK(App::CopiesMessages(app, 28, 28));
        Close(app);
    }

    void ChatView_DragPastEdge_ScrollsAndSelectsMessagesOnTheWay()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        App::Pointer(app, S("down"), App::EndOf(29));
        App::Pointer(app, S("move"), { 0, 0 });
        DO(app->Engine, "step 240");
        App::Pointer(app, S("up"), { 0, 0 });
        DO(app->Engine, "wait");
        DO(app->Engine, "assert chat firstVisibleRow == 0");
        CHECK(App::CopiesMessages(app, 1, 29));
        App::Pointer(app, S("down"), App::StartOf(1));
        App::Pointer(app, S("move"), { 639, 500 });
        DO(app->Engine, "step 240");
        App::Pointer(app, S("up"), { 639, 500 });
        DO(app->Engine, "assert chat atEnd == true");
        CHECK(App::CopiesMessages(app, 1, 29));
        Close(app);
    }

    void ChatView_ShiftClickInAnotherMessage_ExtendsSelection()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        App::Drag(app, App::StartOf(26), App::StartOf(26));
        App::Pointer(app, S("down"), App::EndOf(29), S("--modifiers shift"));
        App::Pointer(app, S("up"), App::EndOf(29));
        CHECK(App::CopiesMessages(app, 26, 29));
        App::Pointer(app, S("down"), App::EndOf(28), S("--modifiers shift"));
        App::Pointer(app, S("up"), App::EndOf(28));
        CHECK(App::CopiesMessages(app, 26, 28));
        Close(app);
    }

    void ChatView_SelectAll_CopiesMessagesNeverBuilt()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "key tab");
        DO(app->Engine, "key --action edit.selectAll");
        CHECK(App::CopiesMessages(app, 1, 29));
        DO(app->Engine, "key escape");
        CHECK(App::Copies(app, S("nothing")));

        DO(app->Engine, "key --action edit.selectAll");
        const Physical::Rect tool = ShownRect(App::g->Rows[27]);
        App::Drag(app, { 600, tool.Top + 2 }, { 600, tool.Top + 2 });
        CHECK(App::Copies(app, S("nothing")));

        DO(app->Engine, "click doc:26");
        DO(app->Engine, "key --action edit.selectAll");
        CHECK(App::CopiesMessages(app, 26, 26));
        Close(app);
    }

    void ChatView_SelectAllFromMenu_SelectsEveryMessageAndTakesFocus()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "click doc:26");
        CHECK(!UI::ChatView::HasSelection(App::g->Chat));
        DO(app->Engine, "click doc:26 --button right --wait");
        DO(app->Engine, "click select_all --wait");
        DO(app->Engine, "assert chat hasSelection == true");
        CHECK(App::SelectsMessages(1, 29) && App::CopiesMessages(app, 1, 29));

        DO(app->Engine, "click doc:26");
        DO(app->Engine, "assert chat hasSelection == false");
        CHECK(App::Copies(app, S("nothing")));

        DO(app->Engine, "key --action edit.selectAll");
        CHECK(App::SelectsMessages(26, 26));
        DO(app->Engine, "click doc:28 --button right --wait");
        DO(app->Engine, "click select_none --wait");
        CHECK(!UI::ChatView::HasSelection(App::g->Chat) && App::Copies(app, S("nothing")));
        Close(app);
    }

    void ChatView_SelectedText_ReturnsWhatIsSelectedWhileMenuIsOpen()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        App::g->First = 13;
        DO(app->Engine, "wait");
        CHECK(UI::ChatView::SelectedText(App::g->Chat).Length == 0);
        App::Drag(app, App::StartOf(25), App::EndOf(28));
        DO(app->Engine, "click doc:26 --button right --wait");
        CHECK(UI::ChatView::HasSelection(App::g->Chat) && App::SelectsMessages(25, 28));
        CHECK(SStr_Compare(UI::ChatView::SelectedMarkdown(App::g->Chat).Data,
            S("Message **25**\n\n[link](https://example.com) here\n\nMessage **26**\n\n[link](https://example.com) here\n\n"
              "Message **28**\n\n[link](https://example.com) here")) == 0);

        App::g->First = 1;
        DO(app->Engine, "step 2");
        CHECK(App::SelectsMessages(25, 28));
        DO(app->Engine, "key escape --wait");
        CHECK(App::CopiesMessages(app, 25, 28));

        UI::ChatView::ClearSelection(App::g->Chat);
        CHECK(!UI::ChatView::HasSelection(App::g->Chat) && UI::ChatView::SelectedMarkdown(App::g->Chat).Length == 0);
        DO(app->Engine, "step 1");
        CHECK(App::Copies(app, S("nothing")));
        Close(app);
    }

    void ChatView_ConversationChangesWhileSelected_KeepsSelectedText()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        App::g->First = 13;
        DO(app->Engine, "wait");
        App::Drag(app, App::StartOf(25), App::EndOf(29));
        UI::Markdown::Append(App::g->Documents[29], S(" and more"), 9);
        App::g->First = 1;
        DO(app->Engine, "step 2");
        CHECK(App::CopiesMessages(app, 25, 29));

        DO(app->Engine, "scroll chat --by 0,-10000 --wait");
        CHECK(App::CopiesMessages(app, 25, 29));

        App::g->Last = 28;
        DO(app->Engine, "step 2");
        CHECK(App::Copies(app, S("nothing")));
        Close(app);
    }

    void ChatView_SelectedMessageScrolledAway_StillCopies()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        App::Drag(app, App::StartOf(28), App::EndOf(28));
        DO(app->Engine, "scroll chat --by 0,-10000 --wait");
        CHECK(App::CopiesMessages(app, 28, 28));
        DO(app->Engine, "key --action edit.moveDocumentEnd");
        DO(app->Engine, "wait");
        DO(app->Engine, "assert chat atEnd == true");
        CHECK(App::CopiesMessages(app, 28, 28));
        Close(app);
    }

    void ChatView_LinkInMessage_OpensOnClickButNotAfterDrag()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        const Physical::Point link = { App::StartOf(28).X + 6, App::EndOf(28).Y };
        App::Drag(app, link, link);
        CHECK(App::g->Clicks == 1);
        App::Drag(app, link, App::EndOf(29));
        App::Drag(app, App::StartOf(29), link);
        CHECK(App::g->Clicks == 1);
        Close(app);
    }

    void ChatView_MarkdownScrollToOffset_RevealsMountedAndVirtualizedMessages()
    {
        using App = ChatSelectionApp;
        Session* app = OpenFor<App>({ 480, 320 });
        SChar tall[4096] = {};
        u32 target = 0;
        for (u32 i = 0; i < 30; ++i)
        {
            if (i == 15) target = SStr_Length(tall);
            SChar line[48];
            SStr_Format(line, S("## Section %u\nMessage body line %u.\n\n"), i, i);
            SStr_Append(tall, line);
        }
        const u32 tallLen = SStr_Length(tall);
        UI::Markdown::State* doc28 = App::MarkdownAt(27, nullptr);
        UI::Markdown::State* doc5 = App::MarkdownAt(4, nullptr);
        UI::Markdown::SetText(doc28, tall, tallLen);
        UI::Markdown::SetText(doc5, tall, tallLen);
        DO(app->Engine, "wait");

        const Physical::Rect view = QueryBorderBox(app->Engine, S("chat"));
        const i32 mid = (view.Top + view.Bottom) / 2;

        UI::Markdown::ScrollToOffset(doc28, target, UI::ScrollAlignment::Center);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        const Opt<Physical::Rect> mountedCenter = UI::Markdown::OffsetRect(doc28, target);
        CHECK(mountedCenter && abs((mountedCenter->Top + mountedCenter->Bottom) / 2 - mid) <= 12);
        DO(app->Engine, "assert chat atEnd == false");

        UI::Markdown::ScrollToOffset(doc28, target, UI::ScrollAlignment::Start);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        const Opt<Physical::Rect> mountedStart = UI::Markdown::OffsetRect(doc28, target);
        CHECK(mountedStart && abs(mountedStart->Top - view.Top) <= 8);

        CHECK(!UI::Markdown::OffsetRect(doc5, target));
        UI::ChatView::ScrollToRow(App::g->Chat, 5);
        UI::Markdown::ScrollToOffset(doc5, target, UI::ScrollAlignment::Center);
        DO(app->Engine, "step 1");
        DO(app->Engine, "wait");
        const Opt<Physical::Rect> virtualizedCenter = UI::Markdown::OffsetRect(doc5, target);
        CHECK(virtualizedCenter && abs((virtualizedCenter->Top + virtualizedCenter->Bottom) / 2 - mid) <= 12);
        Close(app);
    }
}
