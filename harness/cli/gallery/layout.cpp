#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Layout
    {
        struct State
        {
            UI::Tabs::State* DocTabs = nullptr;
            UI::Tabs::State* RailTabs = nullptr;
            i32 ActiveDoc = 0;
            i32 ActiveRail = 0;
            i32 TabMode = 0;
            bool RailCollapsed = false;

            UI::SplitView::State* HSplit = nullptr;
            UI::SplitView::State* VSplit = nullptr;
            i32 SplitDir = 0;

            UI::Accordion::State* Acc = nullptr;
            bool AccMulti = false;

            i32 CardVariant = 0;
            bool CardClickable = true;
            u32 CardClicks = 0;

            i32 NavCrumb = 3;
            u32 NavPage = 2;
            u32 NavStep = 1;

            bool TbBold = true;
            bool TbItalic = false;
            bool TbUnder = false;
            i32 TbAlign = 0;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost*)
        {
            g = SArena_Push<State>(permanentArena);
            g->DocTabs = UI::Tabs::MakeState();
            g->RailTabs = UI::Tabs::MakeState();
            g->HSplit = UI::SplitView::MakeState(0.45f);
            g->VSplit = UI::SplitView::MakeState(0.5f);
            g->Acc = UI::Accordion::MakeState();
            UI::Accordion::SetExpanded(g->Acc, 1, true);
        }

        void BuildTabsPage()
        {
            StoryHeader(S("LAYOUT & NAV"), S("Tabs"),
                S("Horizontal document tab strips and collapsible vertical navigation rails."));

            BeginStage(S("tabs_stage"), 240, false);
            {
                if (g->TabMode == 0)
                {
                    const SChar* titles[] = { S("Overview"), S("Activity"), S("Settings"), S("Audit Log") };
                    const SChar* bodies[] = {
                        S("Project overview showing build health, recent merges, and deployment readiness."),
                        S("Latest commits, pull request reviews, and CI pipeline runs across all branches."),
                        S("Workspace defaults, team permissions, and release channel configuration."),
                        S("Immutable timeline of configuration changes and signed release artifacts."),
                    };
                    UI::Tabs::Item items[4] = {};
                    for (u32 i = 0; i < 4; i++) items[i] = { .Label = Label(titles[i]), .StableID = i + 1, .Closable = false };

                    UI::Tabs::Begin(S("stage_doc_tabs"), g->DocTabs, UI::Tabs::Options{}.Width(UI::SizeFill()));
                    UI::Tabs::BeginBar(g->DocTabs, items, 4, g->ActiveDoc);
                    const UI::Tabs::BarResult bar = UI::Tabs::EndBar(g->DocTabs);
                    if (bar.ClickedIndex >= 0 && bar.ClickedIndex < 4) g->ActiveDoc = bar.ClickedIndex;

                    UI::Tabs::BeginContent(g->DocTabs, S("tab_panel"), UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16), UI::Sp(4))));
                    UI::Text(S("tab_body"), Label(bodies[g->ActiveDoc]), SecondaryText());
                    UI::Tabs::EndContent(g->DocTabs);
                    UI::Tabs::End(g->DocTabs);
                }
                else
                {
                    const SChar* labels[] = { S("Inbox"), S("Issues"), S("Releases"), S("Metrics") };
                    const UI::IconId icons[] = { UI::IconId::Mail, UI::IconId::Edit, UI::IconId::Send, UI::IconId::Search };
                    UI::Tabs::Item items[4] = {};
                    for (u32 i = 0; i < 4; i++) items[i] = { .Label = Label(labels[i]), .StableID = 10 + i, .Icon = icons[i], .Closable = false };

                    UI::Tabs::Begin(S("stage_rail"), g->RailTabs,
                        UI::Tabs::Options{}
                            .Orientation(UI::Tabs::Orientation::Vertical)
                            .Collapsed(g->RailCollapsed)
                            .AutoExpandOnHover()
                            .Width(UI::SizeFill())
                            .Height(UI::SizePixels(UI::Sp(180))));
                    UI::Tabs::BeginBar(g->RailTabs, items, 4, g->ActiveRail);
                    const UI::Tabs::BarResult bar = UI::Tabs::EndBar(g->RailTabs);
                    if (bar.ClickedIndex >= 0 && bar.ClickedIndex < 4) g->ActiveRail = bar.ClickedIndex;

                    UI::Tabs::BeginContent(g->RailTabs, S("rail_pane"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(UI::Theme::Spacing::XS)));
                    UI::Text(S("rp_t"), Label(labels[g->ActiveRail]), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
                    UI::Text(S("rp_d"), Label(S("Active rail destination content.")), SecondaryText());
                    UI::Tabs::EndContent(g->RailTabs);
                    UI::Tabs::End(g->RailTabs);
                }
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* modes[] = { S("Document Strip"), S("Vertical Rail") };
                    const i32 pm = Segmented(S("ctrl_tab_mode"), modes, g->TabMode);
                    if (pm >= 0) g->TabMode = pm;
                    if (g->TabMode == 1)
                    {
                        if (UI::Toggle(S("ctrl_rail_col"), g->RailCollapsed, Label(S("Collapsed rail"))).Toggled)
                            g->RailCollapsed = !g->RailCollapsed;
                    }
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildSplitViewPage()
        {
            StoryHeader(S("LAYOUT & NAV"), S("SplitView"),
                S("Resizable multi-pane split containers with drag handles and minimum pane constraints."));

            BeginStage(S("sp_stage"), 260, false);
            {
                UI::BeginContainer(S("sp_box"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Height(UI::SizePixels(UI::Sp(220)))
                                                    .Column()
                                                    .Border(UI::Border(1))
                                                    .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                                                    .BorderRadius(UI::BorderRadius(UI::Theme::ControlRadius())));
                {
                    UI::SplitView::State* st = g->SplitDir == 0 ? g->HSplit : g->VSplit;
                    UI::SplitView::Options opts = g->SplitDir == 0
                                                      ? UI::SplitView::Options{}.MinFirst(140).MinSecond(140)
                                                      : UI::SplitView::Options{}.Column().MinFirst(70).MinSecond(70);
                    UI::SplitView::Begin(S("stage_split"), st, opts);
                    UI::SplitView::BeginItem(st, 0, UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizeFill())
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .JustifyContent(UI::JustifyContent::Center)
                                                        .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Background)));
                    UI::Text(S("p1"), Label(S("Primary Pane")), SecondaryText());
                    UI::SplitView::EndItem(st);

                    UI::SplitView::BeginItem(st, 1, UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizeFill())
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .JustifyContent(UI::JustifyContent::Center));
                    UI::Text(S("p2"), Label(S("Secondary Pane (drag divider)")), SecondaryText());
                    UI::SplitView::EndItem(st);
                    UI::SplitView::End(st);
                }
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                const SChar* dirs[] = { S("Horizontal"), S("Vertical") };
                const i32 pd = Segmented(S("ctrl_sp_dir"), dirs, g->SplitDir);
                if (pd >= 0) g->SplitDir = pd;
            }
            EndControls();
        }

        void BuildAccordionPage()
        {
            StoryHeader(S("LAYOUT & NAV"), S("Accordion"),
                S("Collapsible disclosure sections supporting single-open or multi-expand modes."));

            BeginStage(S("acc_stage"), 240, false);
            {
                UI::Accordion::Begin(S("stage_acc"), g->Acc, UI::Accordion::Options{}.Width(UI::SizeFill()).AllowMultiple(g->AccMulti));
                if (UI::Accordion::BeginItem(g->Acc, 1, Label(S("What makes LoopUI fast?"))))
                    UI::Text(S("a0_t"), Label(S("Single-pass flexbox layout, pooled arenas, and GPU-batched primitives keep frame times under 1 ms.")), SecondaryText());
                UI::Accordion::EndItem(g->Acc);

                if (UI::Accordion::BeginItem(g->Acc, 2, Label(S("How does theming work?"))))
                    UI::Text(S("a1_t"), Label(S("Every component reads semantic tokens from UI::Theme so light, dark, and custom accents update instantly.")), SecondaryText());
                UI::Accordion::EndItem(g->Acc);

                if (UI::Accordion::BeginItem(g->Acc, 3, Label(S("Can apps be tested automatically?"))))
                    UI::Text(S("a2_t"), Label(S("Yes: the loopui CLI and offscreen harness drive real input, assertions, and pixel checks headlessly.")), SecondaryText());
                UI::Accordion::EndItem(g->Acc);
                UI::Accordion::End(g->Acc);
            }
            EndStage();

            BeginControls();
            {
                if (UI::Toggle(S("ctrl_acc_mul"), g->AccMulti, Label(S("Allow multiple open"))).Toggled) g->AccMulti = !g->AccMulti;
            }
            EndControls();
        }

        void BuildCardPage()
        {
            StoryHeader(S("LAYOUT & NAV"), S("Card"),
                S("Surface containers with elevated, outlined, and filled styles plus optional click affordance."));

            BeginStage(S("card_stage"));
            {
                UI::CardOptions opts = UI::CardOptions{}.Width(UI::SizePixels(UI::Sp(340)));
                if (g->CardVariant == 0) opts = opts.Elevated();
                else if (g->CardVariant == 1) opts = opts.Outlined();
                else opts = opts.Filled();
                if (g->CardClickable) opts = opts.Clickable();

                UI::BeginCard(S("stage_card"), opts);
                UI::BeginContainer(S("card_top"), RowOptions().JustifyContent(UI::JustifyContent::SpaceBetween));
                UI::Text(S("ct"), Label(S("Release v" LOOPUI_GALLERY_VERSION)), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
                UI::Badge(S("cb"), Label(S("Ready")), UI::BadgeOptions{}.Success());
                UI::EndContainer();
                UI::Text(S("cd"), Label(S("All checks passing across Windows x64 and macOS ARM64.")), SecondaryText());
                if (UI::EndCard().Activated()) g->CardClicks++;

                if (g->CardClicks > 0)
                    UI::Text(S("card_cnt"), FormatU32(S("Activated %u time(s)"), g->CardClicks), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* vars[] = { S("Elevated"), S("Outlined"), S("Filled") };
                    const i32 pv = Segmented(S("ctrl_card_var"), vars, g->CardVariant);
                    if (pv >= 0) g->CardVariant = pv;
                    if (UI::Toggle(S("ctrl_card_clk"), g->CardClickable, Label(S("Clickable"))).Toggled) g->CardClickable = !g->CardClickable;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildNavigationPage()
        {
            StoryHeader(S("LAYOUT & NAV"), S("Navigation"),
                S("Breadcrumbs for hierarchy, pagination for result sets, and steppers for multi-step flows."));

            BeginStage(S("nav_stage"), 260, false);
            {
                UI::BeginContainer(S("nav_col"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* crumbs[] = { S("Workspace"), S("Packages"), S("loopui-core"), S("widgets") };
                    UI::BreadcrumbItem items[4] = {};
                    const u32 count = (u32)g->NavCrumb + 1;
                    for (u32 i = 0; i < count; i++) items[i] = { Label(crumbs[i]), i == 0 ? Icons::Icon(UI::IconId::Home) : Icons::Icon() };
                    const UI::BreadcrumbResult br = UI::Breadcrumb(S("stage_crumbs"), items, count);
                    if (br.Clicked >= 0) g->NavCrumb = br.Clicked;

                    UI::Divider(S("nd1"));

                    const UI::PaginationResult pr = UI::Pagination(S("stage_pages"), g->NavPage, 12, UI::PaginationOptions{}.ShowEdges());
                    if (pr.Changed) g->NavPage = pr.Page;

                    UI::Divider(S("nd2"));

                    const UI::StepperItem steps[] = {
                        { .Label = Label(S("Configure")), .Description = Label(S("Select target")) },
                        { .Label = Label(S("Build")),     .Description = Label(S("Compile & link")) },
                        { .Label = Label(S("Verify")),    .Description = Label(S("Run harness")) },
                        { .Label = Label(S("Ship")),      .Description = Label(S("Publish SDK")) },
                    };
                    const UI::StepperResult sr = UI::Stepper(S("stage_stepper"), steps, 4, g->NavStep, UI::StepperOptions{}.Interactive().AllowFutureNavigation(true));
                    if (sr.Clicked >= 0) g->NavStep = (u32)sr.Clicked;
                }
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    if (UI::Button(S("ctrl_nav_reset"), Label(S("Reset Path")), UI::ButtonOptions{}.Outline().Small()).Activated()) g->NavCrumb = 3;
                    if (UI::Button(S("ctrl_step_prev"), Label(S("Previous Step")), UI::ButtonOptions{}.Outline().Small().Disabled(g->NavStep == 0)).Activated()) g->NavStep--;
                    if (UI::Button(S("ctrl_step_next"), Label(S("Next Step")), UI::ButtonOptions{}.Primary().Small().Disabled(g->NavStep >= 3)).Activated()) g->NavStep++;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildToolbarStatusPage()
        {
            StoryHeader(S("LAYOUT & NAV"), S("Toolbar & Status"),
                S("Command toolbars, status bar regions, and inline styled rich text runs."));

            BeginStage(S("tb_stage"), 240, false);
            {
                UI::BeginContainer(S("tb_demo"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Column()
                                                     .Border(UI::Border(1))
                                                     .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                                                     .BorderRadius(UI::BorderRadius(UI::Theme::ControlRadius())));
                {
                    UI::BeginToolbar(S("stage_tb"), UI::ToolbarOptions{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS))));
                    if (UI::IconButton(S("tb_b"), UI::IconId::Bold, UI::ButtonOptions{}.Ghost().Toggled(g->TbBold)).Activated()) g->TbBold = !g->TbBold;
                    if (UI::IconButton(S("tb_i"), UI::IconId::Italic, UI::ButtonOptions{}.Ghost().Toggled(g->TbItalic)).Activated()) g->TbItalic = !g->TbItalic;
                    if (UI::IconButton(S("tb_u"), UI::IconId::Underline, UI::ButtonOptions{}.Ghost().Toggled(g->TbUnder)).Activated()) g->TbUnder = !g->TbUnder;
                    UI::ToolbarSeparator(S("tb_sep"));
                    const SChar* aligns[] = { S("Left"), S("Center"), S("Right") };
                    const i32 pa = Segmented(S("tb_align"), aligns, g->TbAlign, UI::SegmentedButtonOptions{}.Small());
                    if (pa >= 0) g->TbAlign = pa;
                    UI::ToolbarSpacer(S("tb_sp"));
                    UI::Button(S("tb_share"), Label(S("Share")), UI::ButtonOptions{}.Primary().Small());
                    UI::EndToolbar();

                    UI::Divider(S("tb_d1"));

                    UI::BeginContainer(S("tb_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(20))));
                    {
                        const SChar* copy = S("LoopUI renders crisp native typography with semantic accent spans and inline code like UI::BeginToolbar.");
                        const UI::RichText::Span spans[] = {
                            { .Start = 15, .Length = 23, .FontWeight = Renderer::FontWeight::Bold },
                            { .Start = 53, .Length = 12, .TextColor = UI::Theme::GetColor(UI::Theme::ColorToken::Accent), .FontWeight = Renderer::FontWeight::Bold },
                            { .Start = 87, .Length = 16, .FontFamily = UI::Theme::MonoFontFamily() },
                        };
                        UI::RichText::Build(S("stage_rich"), Label(copy), spans, 3, UI::RichText::Options{}.Selectable());
                    }
                    UI::EndContainer();

                    UI::Divider(S("tb_d2"));

                    UI::BeginStatusBar(S("stage_sb"));
                    UI::StatusBarText(S("sb_branch"), Label(S("main")));
                    UI::ToolbarSeparator(S("sb_s1"));
                    UI::StatusBarText(S("sb_enc"), Label(S("UTF-8")));
                    UI::ToolbarSpacer(S("sb_sp"));
                    UI::StatusBarItem(S("sb_ok"), Label(S("Ready")), UI::IconId::Checkmark);
                    UI::EndStatusBar();
                }
                UI::EndContainer();
            }
            EndStage();
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::Tabs: BuildTabsPage(); break;
                case PageId::SplitView: BuildSplitViewPage(); break;
                case PageId::Accordion: BuildAccordionPage(); break;
                case PageId::Card: BuildCardPage(); break;
                case PageId::Navigation: BuildNavigationPage(); break;
                case PageId::ToolbarStatus: BuildToolbarStatusPage(); break;
                default: BuildTabsPage(); break;
            }
        }

        void Shutdown()
        {
            UI::Tabs::ReleaseState(g->DocTabs);
            UI::Tabs::ReleaseState(g->RailTabs);
            UI::SplitView::ReleaseState(g->HSplit);
            UI::SplitView::ReleaseState(g->VSplit);
            UI::Accordion::ReleaseState(g->Acc);
        }
    }

    const DomainModule LayoutModule = {
        .Initialize = Layout::Initialize,
        .BuildPage = Layout::BuildPage,
        .Shutdown = Layout::Shutdown,
    };
}
