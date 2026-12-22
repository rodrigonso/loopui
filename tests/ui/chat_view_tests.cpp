#include "tests/ui/support.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/markdown.h"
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
            UI::ChatView::Result Result = {};
            u64 First = 600;
            i64 Count = 600;
            UI::ElementID Rows[c_keys] = {};
            u32 KeyCalls = 0;
            u32 Built = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Chat = UI::ChatView::MakeState();
            g->Reply = UI::Markdown::MakeState();
        }
        static void Shutdown()
        {
            UI::Markdown::ReleaseState(g->Reply);
            UI::ChatView::ReleaseState(g->Chat);
        }

        static u64 KeyAt(i64 row, void*)
        {
            ++g->KeyCalls;
            return g->First + (u64)row;
        }

        static void Build()
        {
            g->KeyCalls = g->Built = 0;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::ChatView::Begin(S("chat"), g->Chat, { .Count = g->Count, .KeyAt = KeyAt }, UI::ChatView::Options{}.RowGap(10));
            for (i64 row; UI::ChatView::NextRow(g->Chat, &row); ++g->Built)
            {
                const u64 key = g->First + (u64)row;
                g->Rows[key] = UI::ChatView::BeginRow(g->Chat, row).ID;
                if (key == c_streamKey) UI::Markdown::Build(S("reply"), g->Reply, UI::Markdown::Options{}.ReadOnly());
                else UI::Button::Build(UI::KeyedID(S("message"), key), SString_Literal(UI::GetArena(), S("Message")), UI::Button::Options{}.Height(UI::SizePixels((u16)(24 + key * 37 % 171))));
                UI::ChatView::EndRow(g->Chat);
            }
            g->Result = UI::ChatView::End(g->Chat);
            UI::EndContainer();
        }

        static i32 Top(u64 key)
        {
            const UI::Element* row = UI::GetElement(g->Rows[key]);
            return row ? row->Geometry.BorderRect.Top - row->Geometry.CumulativeScrollTransform.TranslateY : 0;
        }
        static i32 Bottom(u64 key)
        {
            const UI::Element* row = UI::GetElement(g->Rows[key]);
            return row ? row->Geometry.BorderRect.Bottom - row->Geometry.CumulativeScrollTransform.TranslateY : 0;
        }
        static void Stream(Session* app)
        {
            static constexpr const SChar* c_text = S("Some *words* of a reply.\n\n- and\n- a list\n\n");
            UI::Markdown::Append(g->Reply, c_text, SStr_Length(c_text));
            DO(app->Engine, "step 1");
        }
    };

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
            const i32 top = focused->Geometry.BorderRect.Top - focused->Geometry.CumulativeScrollTransform.TranslateY;
            const i32 bottom = focused->Geometry.BorderRect.Bottom - focused->Geometry.CumulativeScrollTransform.TranslateY;
            CHECK(top >= 0 && bottom <= 480);
        }
        Close(app);
    }
}
