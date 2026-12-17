#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct State
        {
            UI::SplitView::State* Split = nullptr;
            UI::SplitView::State* Stack = nullptr;
            UI::Accordion::State* Faq = nullptr;
            UI::Accordion::State* Multi = nullptr;
            UI::Accordion::State* Files = nullptr;
            UI::Accordion::State* Bare = nullptr;
            u32 OpenFiles = 0;
            u32 CardClicks = 0;
            u32 ToolClicks = 0;
            u32 CrumbClicks = 0;
            i32 LastCrumb = -1;
            u32 LinkClicks = 0;
            u32 RichLinkClicks = 0;
            u32 Page = 4;
            u32 CompactPage = 2;
            u32 ActiveStep = 1;
            bool AllowFuture = false;
        };

        State* g = nullptr;

        constexpr const SChar* c_crumbs[] = { S("Home"), S("Projects"), S("LoopUI"), S("Components") };

        UI::ElementOptions PaneOpts()
        {
            return UI::ElementOptions{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M))).Gap(UI::Sp(UI::Theme::Spacing::XS)).Overflow(UI::Overflow::Auto);
        }

        void SplitViews()
        {
            BeginSection(S("split_section"), S("Split view"));
            UI::Card::Begin(S("split_frame"), UI::Card::Options{}.Padding(UI::Padding(0)).Gap(0).Height(UI::SizePixels(UI::Sp(200))));
            {
                UI::SplitView::Begin(S("split_view"), g->Split, UI::SplitView::Options{}.MinFirst(120).MinSecond(160).Step(8));

                UI::SplitView::BeginItem(g->Split, 0, PaneOpts());
                UI::Text(S("nav_title"), Label(S("Folders")), UI::TextOptions{}.Bold());
                UI::Text(S("folder_0"), Label(S("Inbox")));
                UI::Text(S("folder_1"), Label(S("Drafts")));
                UI::SplitView::EndItem(g->Split);

                UI::SplitView::BeginItem(g->Split, 1);
                UI::SplitView::Begin(S("split_stack"), g->Stack, UI::SplitView::Options{}.Column().MinFirst(48).MinSecond(48));
                UI::SplitView::BeginItem(g->Stack, 0, PaneOpts());
                UI::Text(S("editor_title"), Label(S("Editor")), UI::TextOptions{}.Bold());
                UI::SplitView::EndItem(g->Stack);
                UI::SplitView::BeginItem(g->Stack, 1, PaneOpts());
                UI::Text(S("output_title"), Label(S("Output")), UI::TextOptions{}.Bold());
                UI::SplitView::EndItem(g->Stack);
                UI::SplitView::End(g->Stack);
                UI::SplitView::EndItem(g->Split);

                UI::SplitView::End(g->Split);
            }
            UI::Card::End();
            EndSection();
        }

        void Accordions()
        {
            BeginSection(S("accordion_section"), S("Accordions"));
            UI::BeginContainer(S("accordion_row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::Accordion::Begin(S("accordion"), g->Faq);
                UI::Accordion::BeginItem(g->Faq, 1);
                UI::Accordion::BuildHeader(g->Faq, Label(S("Section one")));
                if (UI::Accordion::AcceptsContent(g->Faq)) UI::Text(S("faq_1"), Label(S("Body one")));
                UI::Accordion::EndItem(g->Faq);
                UI::Accordion::BeginItem(g->Faq, 2);
                UI::Accordion::BuildHeader(g->Faq, Label(S("Section two")));
                if (UI::Accordion::AcceptsContent(g->Faq)) UI::Text(S("faq_2"), Label(S("Body two")));
                UI::Accordion::EndItem(g->Faq);
                UI::Accordion::BeginItem(g->Faq, 3);
                UI::Accordion::BuildHeader(g->Faq, Label(S("Section three")));
                if (UI::Accordion::AcceptsContent(g->Faq)) UI::Text(S("faq_3"), Label(S("Body three")));
                UI::Accordion::EndItem(g->Faq);
                UI::Accordion::BeginItem(g->Faq, 4);
                UI::Accordion::BuildHeader(g->Faq, Label(S("Section four")));
                if (UI::Accordion::AcceptsContent(g->Faq)) UI::Text(S("faq_4"), Label(S("Body four")));
                UI::Accordion::EndItem(g->Faq);
                UI::Accordion::End(g->Faq);

                UI::Accordion::Begin(S("accordion_multi"), g->Multi, UI::Accordion::Options{}.AllowMultiple());
                UI::Accordion::BeginItem(g->Multi, 1);
                UI::Accordion::BuildHeader(g->Multi, Label(S("Notifications")));
                if (UI::Accordion::AcceptsContent(g->Multi)) UI::Text(S("multi_1"), Label(S("Notify body")));
                UI::Accordion::EndItem(g->Multi);
                UI::Accordion::BeginItem(g->Multi, 2);
                UI::Accordion::BuildHeader(g->Multi, Label(S("Privacy")));
                if (UI::Accordion::AcceptsContent(g->Multi)) UI::Text(S("multi_2"), Label(S("Privacy body")));
                UI::Accordion::EndItem(g->Multi);
                UI::Accordion::BeginItem(g->Multi, 3);
                UI::Accordion::BuildHeader(g->Multi, Label(S("Locked")), UI::Accordion::ItemOptions{}.Disabled());
                if (UI::Accordion::AcceptsContent(g->Multi))
                    UI::Text(S("multi_3"), Label(S("Locked body")));
                UI::Accordion::EndItem(g->Multi);
                UI::Accordion::End(g->Multi);

                UI::Accordion::Begin(S("accordion_custom"), g->Files, UI::Accordion::Options{}.AllowMultiple().Dividers(false));
                const SChar* names[] = { S("readme.md"), S("build.log"), S("empty.txt") };
                for (u32 i = 0; i < 3; i++)
                {
                    UI::Accordion::BeginItem(g->Files, i + 1);
                    UI::Accordion::BeginHeader(g->Files, UI::Accordion::ItemOptions{}.Expanded((g->OpenFiles >> i) & 1u).Static(i == 2));
                    UI::Text(S("file_name"), Label(names[i]), UI::TextOptions{}.Width(UI::SizeFill()));
                    UI::Accordion::Chevron(g->Files);
                    UI::Accordion::EndHeader(g->Files);
                    if (UI::Accordion::AcceptsContent(g->Files)) UI::Text(S("file_body"), Label(S("Details")));
                    if (UI::Accordion::EndItem(g->Files).Toggled) g->OpenFiles ^= 1u << i;
                }
                UI::Accordion::End(g->Files);

                UI::Accordion::Begin(S("accordion_bare"), g->Bare, UI::Accordion::Options{}.Bare());
                UI::Accordion::BeginItem(g->Bare, 1);
                UI::Accordion::BuildHeader(g->Bare, Label(S("Bare item")));
                if (UI::Accordion::AcceptsContent(g->Bare)) UI::Text(S("bare_1"), Label(S("Quiet content")));
                UI::Accordion::EndItem(g->Bare);
                UI::Accordion::End(g->Bare);
            }
            UI::EndContainer();
            EndSection();
        }

        void Cards()
        {
            BeginSection(S("card_section"), S("Cards"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Stretch));
            {
                UI::Card::Begin(S("card_static"), UI::Card::Options{}.Filled());
                UI::Text(S("title"), Label(S("Filled card")), UI::TextOptions{}.Bold());
                UI::Card::End();

                UI::Card::Begin(S("card_clickable"), UI::Card::Options{}.Clickable());
                UI::Text(S("title"), Label(S("Clickable card")), UI::TextOptions{}.Bold());
                UI::Text(S("card_clicks"), FormatCount(S("Times opened: %u"), g->CardClicks));
                if (UI::Card::End().Activated()) g->CardClicks++;

                UI::Card::Begin(S("card_disabled"), UI::Card::Options{}.Clickable().Disabled());
                UI::Text(S("title"), Label(S("Disabled card")), UI::TextOptions{}.Bold());
                UI::Card::End();
            }
            UI::EndContainer();
            EndSection();
        }

        void Bars()
        {
            BeginSection(S("bars_section"), S("Toolbar and status bar"));
            UI::Card::Begin(S("bars_frame"), UI::Card::Options{}.Padding(UI::Padding(0)).Gap(0));
            {
                UI::Toolbar::Begin(S("layout_toolbar"), UI::Toolbar::Options{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS))));
                {
                    const UI::IconId icons[] = { UI::IconId::Add, UI::IconId::Save, UI::IconId::Copy, UI::IconId::Undo, UI::IconId::Redo,
                        UI::IconId::Bold, UI::IconId::Italic, UI::IconId::Underline };
                    for (u32 i = 0; i < 8; i++)
                    {
                        if (i == 3) UI::Toolbar::Separator(S("tool_sep_edit"));
                        if (i == 5) UI::Toolbar::Separator(S("tool_sep_format"));
                        if (UI::Button::BuildIcon(UI::KeyedID(S("tool"), i), icons[i], UI::Button::Options{}.Ghost()).Activated()) g->ToolClicks++;
                    }
                    UI::Toolbar::Spacer(S("tool_spacer"));
                    if (UI::Button::BuildIcon(S("tool_search"), UI::IconId::Search, UI::Button::Options{}.Ghost()).Activated()) g->ToolClicks++;
                }
                UI::Toolbar::End();
                UI::Divider(S("bars_rule"));
                UI::StatusBar::Begin(S("status_bar"));
                {
                    if (UI::StatusBar::BuildItem(S("status_branch"), Label(S("main")), UI::IconId::Sync).Activated()) g->ToolClicks++;
                    UI::StatusBar::Text(S("status_text"), FormatCount(S("Actions: %u"), g->ToolClicks));
                    UI::Toolbar::Spacer(S("status_spacer"));
                    UI::StatusBar::Text(S("status_position"), Label(S("Ln 12, Col 4")));
                    UI::StatusBar::BuildItem(S("status_problems"), Label(S("No problems")), UI::IconId::Checkmark);
                }
                UI::StatusBar::End();
            }
            UI::Card::End();
            EndSection();
        }

        void BreadcrumbsAndLinks()
        {
            BeginSection(S("breadcrumb_section"), S("Breadcrumbs, links and rich text"));
            UI::Breadcrumb::Item crumbs[4] = {};
            for (u32 i = 0; i < 4; i++) crumbs[i] = { Label(c_crumbs[i]), i == 0 ? Icons::Icon(UI::IconId::Home) : Icons::Icon() };
            const UI::Breadcrumb::Result br = UI::Breadcrumb::Build(S("breadcrumb"), crumbs, 4);
            if (br.Clicked >= 0)
            {
                g->CrumbClicks++;
                g->LastCrumb = br.Clicked;
            }
            UI::BeginContainer(S("crumb_row"), RowOptions());
            UI::Text(S("crumb_clicks"), FormatCount(S("Breadcrumb clicks: %u"), g->CrumbClicks));
            if (g->LastCrumb >= 0) UI::Text(S("crumb_last"), Label(c_crumbs[g->LastCrumb]), UI::TextOptions{}.Bold());
            UI::EndContainer();

            const UI::Breadcrumb::Item deep[] = { { Label(S("Root")) }, { Label(S("A")) }, { Label(S("B")) }, { Label(S("C")) }, { Label(S("Leaf")) } };
            UI::Breadcrumb::Build(S("breadcrumb_collapsed"), deep, 5, UI::Breadcrumb::Options{}.MaxItems(3));

            UI::BeginContainer(S("link_row"), RowOptions());
            if (UI::Link::Build(S("link_docs"), Label(S("documentation"))).Activated()) g->LinkClicks++;
            if (UI::Link::Build(S("link_guide"), Label(S("design guide")), UI::Link::Options{}.Underline()).Activated()) g->LinkClicks++;
            UI::Link::Build(S("link_disabled"), Label(S("Unavailable link")), UI::Link::Options{}.Disabled());
            UI::Text(S("link_clicks"), FormatCount(S("Links followed: %u"), g->LinkClicks));
            UI::EndContainer();

            const SChar* richCopy = S("Bold, mono(), and open docs link.");
            const UI::RichText::Span spans[] = {
                { .Start = 0, .Length = 4, .FontWeight = Renderer::FontWeight::Bold },
                { .Start = 6, .Length = 6, .FontFamily = UI::Theme::MonoFontFamily() },
                { .Start = 18, .Length = 9, .TextColor = UI::Theme::GetColor(UI::Theme::ColorToken::Accent), .LinkId = 1u },
            };
            UI::BeginContainer(S("rich_row"), RowOptions());
            const UI::RichText::Result rtr = UI::RichText::Build(S("rich_text"), Label(richCopy), spans, 3, UI::RichText::Options{}.Selectable());
            if (rtr.ClickedLink.Or(0u) == 1u) g->RichLinkClicks++;
            UI::Text(S("rich_link_clicks"), FormatCount(S("Rich clicks: %u"), g->RichLinkClicks));
            UI::EndContainer();
            EndSection();
        }

        void PaginationStepperScrollbar()
        {
            BeginSection(S("pagination_section"), S("Pagination, stepper and scrollbar"));
            const UI::Pagination::Result pr = UI::Pagination::Build(S("pagination"), g->Page, 12, UI::Pagination::Options{}.ShowEdges());
            if (pr.Changed) g->Page = pr.Page;

            UI::BeginContainer(S("pag_row"), RowOptions());
            const UI::Pagination::Result cpr = UI::Pagination::Build(S("pagination_compact"), g->CompactPage, 8, UI::Pagination::Options{}.Compact());
            if (cpr.Changed) g->CompactPage = cpr.Page;
            SChar info[64];
            SStr_Format(info, S("Page %u of 12 | Compact %u of 8"), g->Page, g->CompactPage);
            UI::Text(S("pagination_info"), Label(info));
            UI::EndContainer();

            const UI::Stepper::Item steps[4] = {
                { .Label = Label(S("Account")), .Description = Label(S("Credentials")) },
                { .Label = Label(S("Workspace")), .Description = Label(S("Region")) },
                { .Label = Label(S("Integrations")), .Description = Label(S("Webhooks")) },
                { .Label = Label(S("Launch")), .Description = Label(S("Deploy")) },
            };
            const UI::Stepper::Result sr = UI::Stepper::Build(S("stepper"), steps, 4, g->ActiveStep,
                UI::Stepper::Options{}.Interactive().AllowFutureNavigation(g->AllowFuture));
            if (sr.Clicked >= 0) g->ActiveStep = (u32)sr.Clicked;

            UI::BeginContainer(S("step_actions"), RowOptions());
            if (UI::Button::Build(S("step_prev"), Label(S("Back")), UI::Button::Options{}.Outline().Disabled(g->ActiveStep == 0)).Activated() && g->ActiveStep > 0)
                g->ActiveStep--;
            if (UI::Button::Build(S("step_next"), Label(S("Continue")), UI::Button::Options{}.Primary().Disabled(g->ActiveStep >= 3)).Activated() && g->ActiveStep < 3)
                g->ActiveStep++;
            if (UI::Toggle::Build(S("step_allow_future"), g->AllowFuture, Label(S("Allow future"))).Toggled) g->AllowFuture = !g->AllowFuture;
            UI::Text(S("step_info"), FormatCount(S("Step: %u"), g->ActiveStep + 1));
            UI::EndContainer();

            const UI::Stepper::Item vSteps[3] = {
                { .Label = Label(S("Compile")), .State = UI::Stepper::StepState::Completed },
                { .Label = Label(S("Test")), .State = UI::Stepper::StepState::Error },
                { .Label = Label(S("Publish")), .State = UI::Stepper::StepState::Pending },
            };
            UI::Stepper::Build(S("stepper_vertical"), vSteps, 3, 2, UI::Stepper::Options{}.Column());

            UI::BeginContainer(S("scroll_row"),
                RowOptions().Width(UI::SizeFit()).Height(UI::SizePixels(UI::Sp(120))).AlignItems(UI::AlignItems::Stretch).Gap(UI::Sp(UI::Theme::Spacing::S)));
            UI::Element& log = UI::BeginContainer(S("scroll_log"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(UI::Sp(260)))
                    .Height(UI::SizeFill())
                    .Column()
                    .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S)))
                    .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                    .Overflow(UI::Overflow::Scroll)
                    .ScrollChaining(false)
                    .HideScrollbar());
            UI::BeginContainer(S("entries"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().FlexShrink(0).Gap(UI::Sp(4)));
            for (u32 i = 0; i < 20; i++) UI::Text(UI::KeyedID(S("entry"), i), FormatCount(S("Entry %u"), i + 1));
            UI::EndContainer();
            UI::EndContainer();
            UI::BeginContainer(S("scroll_rail"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(12))).Height(UI::SizeFill()));
            UI::Scrollbar(&log);
            UI::EndContainer();
            UI::EndContainer();
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->Split = UI::SplitView::MakeState(0.3f);
            g->Stack = UI::SplitView::MakeState(0.5f);
            g->Faq = UI::Accordion::MakeState();
            g->Multi = UI::Accordion::MakeState();
            g->Files = UI::Accordion::MakeState();
            g->Bare = UI::Accordion::MakeState();
            UI::Accordion::SetExpanded(g->Faq, 1, true);
            UI::Accordion::SetExpanded(g->Multi, 1, true);
            UI::Accordion::SetExpanded(g->Bare, 1, true);
        }

        void Build()
        {
            SplitViews();
            Accordions();
            Cards();
            Bars();
            BreadcrumbsAndLinks();
            PaginationStepperScrollbar();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::SplitView::ReleaseState(g->Split);
            UI::SplitView::ReleaseState(g->Stack);
            UI::Accordion::ReleaseState(g->Faq);
            UI::Accordion::ReleaseState(g->Multi);
            UI::Accordion::ReleaseState(g->Files);
            UI::Accordion::ReleaseState(g->Bare);
        }
    }

    const Page LayoutPage = { S("Layout"), Initialize, Build, BuildLayers, Shutdown };
}
