#include "tests/ui/support.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/composites/overlays/toast.h"

namespace UiTests
{
    struct TabsAndToastActionsApp
    {
        static inline UI::Tabs::State* Tabs = nullptr;
        static inline UI::Toast::State* Toasts = nullptr;
        static inline UI::Toast::Handle ToastHandle = {};
        static inline i32 ActiveTab = 0;
        static inline i32 ClosedTab = -1;
        static inline bool UpdatedOk = false;
        static inline bool UpdatedAfterDismiss = true;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Tabs = UI::Tabs::MakeState();
            Toasts = UI::Toast::MakeState(4);
            ToastHandle = {};
            ActiveTab = 0;
            ClosedTab = -1;
            UpdatedOk = false;
            UpdatedAfterDismiss = true;
        }

        static void Shutdown()
        {
            UI::Tabs::ReleaseState(Tabs);
            UI::Toast::ReleaseState(Toasts);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(12));
            {
                UI::Tabs::Item items[3] = {};
                items[0] = { .Label = SString_Literal(frame, S("Pinned")), .StableID = 1, .Icon = UI::IconId::Home, .Closable = true, .Pinned = true };
                items[1] = { .Label = SString_Literal(frame, S("Disabled")), .StableID = 2, .Closable = true, .Disabled = true };
                items[2] = { .Label = SString_Literal(frame, S("Regular")), .StableID = 3, .Closable = true };

                UI::Tabs::Begin(S("tabs"), Tabs,
                    UI::Tabs::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).ShowCloseButtons().AllowReorder());
                const UI::Tabs::BarResult bar = UI::Tabs::BuildBar(Tabs, items, 3, ActiveTab);
                if (bar.ClickedIndex >= 0) ActiveTab = bar.ClickedIndex;
                if (bar.ClosedIndex >= 0) ClosedTab = bar.ClosedIndex;
                UI::Tabs::BeginContent(Tabs, S("tab_body"));
                UI::Text(S("tab_text"), SString_Literal(frame, S("Body")));
                UI::Tabs::EndContent(Tabs);
                UI::Tabs::End(Tabs);

                UI::BeginContainer(S("toast_btns"), UI::ElementOptions{}.Row().Gap(8));
                if (UI::Button::Build(S("show_toast"), SString_Literal(frame, S("Show"))).Activated())
                {
                    ToastHandle = UI::Toast::Show(Toasts,
                        { .Title = SString_Literal(frame, S("Saving...")), .Message = SString_Literal(frame, S("Working")), .Kind = UI::Toast::Kind::Info, .DurationMs = 5000 });
                }
                if (UI::Button::Build(S("update_toast"), SString_Literal(frame, S("Update"))).Activated())
                {
                    UpdatedOk = UI::Toast::Update(Toasts, ToastHandle,
                        { .Title = SString_Literal(frame, S("Saved")), .Message = SString_Literal(frame, S("All done")), .Kind = UI::Toast::Kind::Success, .DurationMs = 5000 });
                }
                if (UI::Button::Build(S("dismiss_toast"), SString_Literal(frame, S("Dismiss"))).Activated())
                {
                    UI::Toast::Dismiss(Toasts, ToastHandle);
                    UpdatedAfterDismiss = UI::Toast::Update(Toasts, ToastHandle, { .Title = SString_Literal(frame, S("Late")) });
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            UI::Toast::Build(S("toasts"), Toasts);
        }
    };

    static void CheckEditorFindAndReplace()
    {
        UI::TextEditor::State* ed = UI::TextEditor::MakeState(1024);
        const SChar* sample = S("cat Catalog cat_1 CAT cat");
        UI::TextEditor::SetText(ed, sample, (u32)SStr_Length(sample));
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3) == 5);
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3, { .CaseSensitive = true }) == 3);
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3, { .WholeWord = true }) == 3);
        CHECK(UI::TextEditor::CountMatches(ed, S("cat"), 3, { .CaseSensitive = true, .WholeWord = true }) == 2);

        const UI::TextEditor::Match m1 = UI::TextEditor::FindNext(ed, S("cat"), 3, 0, { .CaseSensitive = true, .WholeWord = true });
        CHECK(m1.Found && m1.Start == 0 && m1.End == 3);
        const UI::TextEditor::Match m2 = UI::TextEditor::FindNext(ed, S("cat"), 3, m1.End, { .CaseSensitive = true, .WholeWord = true });
        CHECK(m2.Found && m2.Start == 22 && m2.End == 25);
        const UI::TextEditor::Match mWrap = UI::TextEditor::FindNext(ed, S("cat"), 3, m2.End, { .CaseSensitive = true, .WholeWord = true, .WrapAround = true });
        CHECK(mWrap.Found && mWrap.Start == 0);
        const UI::TextEditor::Match mNoWrap = UI::TextEditor::FindNext(ed, S("cat"), 3, m2.End, { .CaseSensitive = true, .WholeWord = true, .WrapAround = false });
        CHECK(!mNoWrap.Found);
        const UI::TextEditor::Match prev = UI::TextEditor::FindPrevious(ed, S("cat"), 3, m2.Start, { .CaseSensitive = true, .WholeWord = true });
        CHECK(prev.Found && prev.Start == 0);
        const UI::TextEditor::Match prevWrap = UI::TextEditor::FindPrevious(ed, S("cat"), 3, 0, { .CaseSensitive = true, .WholeWord = true, .WrapAround = true });
        CHECK(prevWrap.Found && prevWrap.Start == 22);

        const u32 replaced = UI::TextEditor::ReplaceAll(ed, S("cat"), 3, S("cats"), 4, { .CaseSensitive = true, .WholeWord = true });
        CHECK(replaced == 2);
        CHECK(SStr_Compare(SString_Cstr(UI::TextEditor::Text(ed)), S("cats Catalog cat_1 CAT cats")) == 0);
        UI::TextEditor::ReleaseState(ed);
    }

    static void CheckPinnedAndDisabledTabs(Automation::Engine* engine)
    {
        DO(engine, "assert __tabs_item:1.pinned == true");
        DO(engine, "assert __tabs_item:1.closable == false");
        DO(engine, "assert __tabs_item:2.disabled == true");
        DO(engine, "assert __tabs_item:3.closable == true");
        const u64 pinnedW = QueryBorderDim(engine, S("__tabs_item:1"), S("width"));
        const u64 regularW = QueryBorderDim(engine, S("__tabs_item:3"), S("width"));
        CHECK(pinnedW < regularW);

        FAILS(engine, "click __tabs_item:2", "disabled_target");
        CHECK(TabsAndToastActionsApp::ActiveTab == 0);
        DO(engine, "click __tabs_item:1 --wait");
        DO(engine, "key --action tabs.next --wait");
        CHECK(TabsAndToastActionsApp::ActiveTab == 2);

        DO(engine, "click __tabs_item:1 --wait");
        DO(engine, "key --action tabs.close --wait");
        CHECK(TabsAndToastActionsApp::ClosedTab == -1);
    }

    static void CheckToastUpdate(Automation::Engine* engine)
    {
        DO(engine, "click show_toast --wait");
        DO(engine, "assert toasts.count == 1");
        DO(engine, "assert toast:1.title == \"Saving...\"");
        DO(engine, "assert toast:1.kind == info");
        DO(engine, "click update_toast --wait");
        CHECK(TabsAndToastActionsApp::UpdatedOk);
        DO(engine, "assert toasts.count == 1");
        DO(engine, "assert toast:1.title == Saved");
        DO(engine, "assert toast:1.kind == success");
        DO(engine, "click dismiss_toast --wait");
        CHECK(!TabsAndToastActionsApp::UpdatedAfterDismiss);
        CHECK(!UI::Toast::Update(TabsAndToastActionsApp::Toasts, UI::Toast::Handle{}, {}));
    }

    void TabsAndToast_ActiveItems_RespectTabRestrictionsAndUpdateToastInPlace()
    {
        CheckEditorFindAndReplace();

        Session* app = OpenFor<TabsAndToastActionsApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        CheckPinnedAndDisabledTabs(engine);
        CheckToastUpdate(engine);
        Close(app);
    }
}
