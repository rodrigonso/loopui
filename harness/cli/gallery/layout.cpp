#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include <algorithm>

namespace Harness::Cli::GalleryApp
{
    namespace Layout
    {
        constexpr u32 c_initialDocCount = 4;
        constexpr u32 c_crossfadeMs = 100;

        struct DocumentFade
        {
            u32 Current = 0;
            u32 Previous = 0;
            UI::Animation::Float Progress = {};
            u32 Frame = 0;

            void Update(u32 key)
            {
                const u32 frame = UI::GetCurrentFrame();
                const bool continuous = Frame + 1 == frame;
                Frame = frame;
                if (!continuous || !key || !Current)
                {
                    Current = key;
                    UI::Animation::Snap(&Progress, 1.0f);
                    return;
                }

                constexpr auto linear = UI::Animation::Easing::Linear;
                const f32 t = UI::Animation::To(&Progress, 1.0f, c_crossfadeMs, linear);
                if (key == Current) return;

                // Reverse from the visible mix; for a third tab keep only the dominant text.
                const bool reverse = key == Previous;
                if (reverse || t >= 0.5f) Previous = Current;
                Current = key;
                const f32 start = reverse ? 1.0f - t : 0.0f;
                UI::Animation::From(&Progress, start, 1.0f, c_crossfadeMs * (1.0f - start), linear);
            }
        };

        struct State
        {
            UI::Tabs::State* DocTabs = nullptr;
            UI::Tabs::State* RailTabs = nullptr;
            u32 DocOrder[c_initialDocCount + 1] = { 0, 1, 2, 3, 4 };
            u32 DocCount = c_initialDocCount;
            i32 ActiveDoc = 0;
            u32 RailOrder[4] = { 0, 1, 2, 3 };
            u32 RailCount = std::size(RailOrder);
            i32 ActiveRail = 0;
            i32 TabMode = 0;
            bool RailCollapsed = false;
            bool RailExpandOnHover = true;
            bool TabFolderEffect = true;
            bool InactiveTabDividers = true;
            bool ShowNewTabButton = true;
            bool ShowNewTabDivider = true;
            bool ShowCloseButtons = true;
            bool CloseOnMiddleClick = false;
            bool TabDragShadow = true;
            bool Crossfade = true;
            DocumentFade Fade = {};
            bool TabsAllowReorder = false;
            bool TabsAllowTearOut = false;
            SChar TabStatus[128] = {};

            UI::SplitView::State* HSplit = nullptr;
            UI::SplitView::State* VSplit = nullptr;
            i32 SplitDir = 0;

            UI::Accordion::State* Acc = nullptr;
            bool AccMulti = false;

            UI::ComboBox::State* CardVariantPicker = nullptr;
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
            g->CardVariantPicker = MakeChoice();
            UI::Accordion::SetExpanded(g->Acc, 1, true);
        }

        void UpdateTabs(const UI::Tabs::BarResult& bar, const UI::Tabs::Item* items, const SChar* const* labels,
                        u32* order, u32& count, i32& active)
        {
            if (bar.ClickedIndex >= 0 && (u32)bar.ClickedIndex < count) active = bar.ClickedIndex;
            const bool tornOut = g->TabsAllowTearOut && bar.Drag.EndedOutside;
            if (!tornOut && bar.TabsReordered)
            {
                const i32 from = bar.ReorderFromIndex, to = bar.ReorderToIndex;
                if ((u32)from >= count || (u32)to >= count || from == to) return;
                const u32 selected = order[active];
                if (from < to) std::rotate(order + from, order + from + 1, order + to + 1);
                else std::rotate(order + to, order + from, order + from + 1);
                active = (i32)(std::find(order, order + count, selected) - order);
                SStr_Format(g->TabStatus, S("Reordered \"%s\" (%d -> %d)"), labels[order[to]], from + 1, to + 1);
                return;
            }
            i32 index = bar.ClosedIndex;
            if (tornOut)
            {
                index = 0;
                while (index < (i32)count && items[index].StableID != bar.Drag.StableID) ++index;
            }
            if (index < 0 || index >= (i32)count) return;

            // Keep closed documents at the end so + reopens the most recent one.
            std::rotate(order + index, order + index + 1, order + count);
            --count;
            if (index < active || active == (i32)count) --active;
            SStr_Format(g->TabStatus, S("%s \"%s\""), tornOut ? S("Torn out") : S("Closed"), labels[order[count]]);
        }

        void RestoreTabs()
        {
            for (u32 i = 0; i < std::size(g->DocOrder); ++i) g->DocOrder[i] = i;
            for (u32 i = 0; i < std::size(g->RailOrder); ++i) g->RailOrder[i] = i;
            g->DocCount = c_initialDocCount;
            g->RailCount = std::size(g->RailOrder);
            g->ActiveDoc = 0;
            g->ActiveRail = 0;
            g->Fade = {};
            g->TabStatus[0] = 0;
        }

        void BuildDocumentPanel(const SChar* const* bodies)
        {
            const u32 key = (u32)g->ActiveDoc < g->DocCount ? g->DocOrder[g->ActiveDoc] + 1 : 0;
            const SChar* empty = g->ShowNewTabButton
                ? S("No open documents. Use + to reopen a tab.")
                : S("No open documents. Use Restore tabs to reopen them.");
            const SChar* body = key ? bodies[key - 1] : empty;
            const u16 pad = UI::Sp(16);
            if (!g->Crossfade)
            {
                UI::Tabs::BeginContent(g->DocTabs, S("tab_panel"), UI::ElementOptions{}.Padding(UI::Padding(pad)));
                UI::Text(S("tab_body"), Label(body), SecondaryText());
                UI::Tabs::EndContent(g->DocTabs);
                return;
            }

            auto& fade = g->Fade;
            fade.Update(key);

            // Use one stationary surface instead of the standard sliding content wrapper.
            UI::BeginContainer(S("tab_panel"), UI::Chrome::Panel().Width(UI::SizeFill()).Height(UI::SizeFill()).Overflow(UI::Overflow::Hidden));
            auto text = SecondaryText().Position(UI::Position::Absolute).Inset(UI::Inset(pad, pad, UI::InsetAuto, pad));
            if (!fade.Progress.Finished)
                UI::Text(S("tab_outgoing"), Label(bodies[fade.Previous - 1]), text.Opacity(1.0f - fade.Progress.Value));
            UI::Text(S("tab_body"), Label(body), text.Opacity(fade.Progress.Value));
            UI::EndContainer();
        }

        void BuildTabStage()
        {
            SChar dragHint[128] = {};
            BeginStage(S("tabs_stage"), 240, false);
            {
                if (g->TabMode == 0)
                {
                    const SChar* titles[] = { S("Overview"), S("Activity"), S("Settings"), S("Audit Log"), S("Releases") };
                    const SChar* bodies[] = {
                        S("Project overview showing build health, recent merges, and deployment readiness."),
                        S("Latest commits, pull request reviews, and CI pipeline runs across all branches."),
                        S("Workspace defaults, team permissions, and release channel configuration."),
                        S("Immutable timeline of configuration changes and signed release artifacts."),
                        S("Published versions and upcoming release dates."),
                    };
                    constexpr u32 capacity = std::size(titles);
                    static_assert(capacity == std::size(bodies) && capacity == c_initialDocCount + 1);
                    UI::Tabs::Item items[capacity] = {};
                    for (u32 i = 0; i < g->DocCount; i++)
                        items[i] = { .Label = Label(titles[g->DocOrder[i]]), .StableID = 1 + g->DocOrder[i] };

                    UI::Tabs::Begin(S("stage_doc_tabs"), g->DocTabs,
                        UI::Tabs::Options{}
                            .ShowCoverStrip(g->TabFolderEffect)
                            .ShowInactiveTabDividers(g->InactiveTabDividers)
                            .ShowNewTabButton(g->ShowNewTabButton && g->DocCount < capacity)
                            .ShowNewTabDivider(g->ShowNewTabDivider)
                            .ShowCloseButtons(g->ShowCloseButtons)
                            .CloseOnMiddleClick(g->CloseOnMiddleClick)
                            .ShowDragShadow(g->TabDragShadow)
                            .AllowReorder(g->TabsAllowReorder)
                            .AllowTearOut(g->TabsAllowTearOut)
                            .Width(UI::SizeFill()));
                    UI::Tabs::BeginBar(g->DocTabs, items, g->DocCount, g->ActiveDoc);
                    for (u32 i = 0; i < g->DocCount; ++i)
                    {
                        if (g->DocOrder[i] != 1)
                        {
                            UI::Tabs::BuildItem(g->DocTabs, i);
                            continue;
                        }
                        UI::Tabs::BeginItem(g->DocTabs, i);
                        const auto& ctx = UI::Tabs::GetItemContext(g->DocTabs);
                        UI::Icon(S("activity"), UI::IconId::Checkmark,
                            UI::IconOptions{}.FontSize(ctx.IconSize).FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Success)));
                        UI::Text(S("title"), items[i].Label, UI::TextOptions{}.FontColor(ctx.TextColor));
                        UI::Tabs::EndItem(g->DocTabs);
                    }
                    const UI::Tabs::BarResult bar = UI::Tabs::EndBar(g->DocTabs);
                    const u32 previousCount = g->DocCount;
                    UpdateTabs(bar, items, titles, g->DocOrder, g->DocCount, g->ActiveDoc);
                    if (g->DocCount < previousCount) g->Fade = {};
                    if (g->TabsAllowTearOut && bar.Drag.Active && bar.Drag.OutsideBar && bar.Drag.StableID >= 1 && bar.Drag.StableID <= capacity)
                        SStr_Format(dragHint, S("Release to tear out \"%s\""), titles[bar.Drag.StableID - 1]);
                    if (bar.NewTabClicked && g->DocCount < capacity)
                    {
                        g->ActiveDoc = (i32)g->DocCount++;
                        SStr_Format(g->TabStatus, S("Opened \"%s\""), titles[g->DocOrder[g->ActiveDoc]]);
                    }

                    BuildDocumentPanel(bodies);
                    UI::Tabs::End(g->DocTabs);
                }
                else
                {
                    const SChar* labels[] = { S("Inbox"), S("Issues"), S("Releases"), S("Metrics") };
                    const UI::IconId icons[] = { UI::IconId::Mail, UI::IconId::Edit, UI::IconId::Send, UI::IconId::Search };
                    UI::Tabs::Item items[std::size(labels)] = {};
                    for (u32 i = 0; i < g->RailCount; i++)
                        items[i] = { .Label = Label(labels[g->RailOrder[i]]), .StableID = 10 + g->RailOrder[i], .Icon = icons[g->RailOrder[i]], .Closable = false };

                    UI::Tabs::Begin(S("stage_rail"), g->RailTabs,
                        UI::Tabs::Options{}
                            .Orientation(UI::Tabs::Orientation::Vertical)
                            .ShowCoverStrip(g->TabFolderEffect)
                            .ShowDragShadow(g->TabDragShadow)
                            .AllowReorder(g->TabsAllowReorder)
                            .AllowTearOut(g->TabsAllowTearOut)
                            .Collapsed(g->RailCollapsed)
                            .AutoExpandOnHover(g->RailExpandOnHover)
                            .Width(UI::SizeFill())
                            .Height(UI::SizePixels(UI::Sp(224))));
                    const UI::Tabs::BarResult bar = UI::Tabs::BuildBar(g->RailTabs, items, g->RailCount, g->ActiveRail);
                    UpdateTabs(bar, items, labels, g->RailOrder, g->RailCount, g->ActiveRail);
                    if (g->TabsAllowTearOut && bar.Drag.Active && bar.Drag.OutsideBar && bar.Drag.StableID >= 10 && bar.Drag.StableID < 10 + std::size(labels))
                        SStr_Format(dragHint, S("Release to tear out \"%s\""), labels[bar.Drag.StableID - 10]);

                    UI::Tabs::BeginContent(g->RailTabs, S("rail_pane"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(UI::Theme::Spacing::XS)));
                    const bool hasActive = g->ActiveRail >= 0 && (u32)g->ActiveRail < g->RailCount;
                    UI::Text(S("rp_t"), Label(hasActive ? labels[g->RailOrder[g->ActiveRail]] : S("No tabs")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
                    UI::Text(S("rp_d"), Label(hasActive ? S("Active rail destination content.") : S("All rail tabs torn out. Use Restore tabs below.")), SecondaryText());
                    UI::Tabs::EndContent(g->RailTabs);
                    UI::Tabs::End(g->RailTabs);
                }

                const SChar* status = dragHint[0] ? dragHint : g->TabStatus;
                if (status[0]) UI::Text(S("tabs_status"), Label(status), MutedText().FontSize(UI::Em(UI::Theme::Type::Caption)));
            }
            EndStage();
        }

        void BuildTabsPage()
        {
            StoryHeader(S("Horizontal document tab strips and collapsible vertical navigation rails."));
            BuildTabStage();

            BeginControls();
            {
                const auto row = WrapRowOptions().ColumnGap(UI::Sp(UI::Theme::Spacing::XL));
                const auto toggle = [](const SChar* id, bool& value, SString label, bool disabled = false)
                {
                    if (UI::Toggle::Build(id, value, label, UI::Toggle::Options{}.Disabled(disabled)).Toggled) value = !value;
                };
                UI::BeginContainer(S("c_row"), row);
                {
                    const SChar* modes[] = { S("Document Strip"), S("Vertical Rail") };
                    const i32 mode = Segmented(S("ctrl_tab_mode"), modes, g->TabMode);
                    if (mode >= 0) g->TabMode = mode;
                    toggle(S("ctrl_tabs_folder"), g->TabFolderEffect, Label(S("Folder effect")));
                    if (g->TabMode == 0)
                        toggle(S("ctrl_tabs_crossfade"), g->Crossfade, FormatU32(S("Crossfade (%u ms)"), c_crossfadeMs));
                    else
                    {
                        toggle(S("ctrl_rail_col"), g->RailCollapsed, Label(S("Collapsed rail")));
                        toggle(S("ctrl_rail_expand"), g->RailExpandOnHover, Label(S("Expand on hover")), !g->RailCollapsed);
                    }
                }
                UI::EndContainer();
                if (g->TabMode == 0)
                {
                    UI::BeginContainer(S("document_controls"), row);
                    toggle(S("ctrl_tabs_dividers"), g->InactiveTabDividers, Label(S("Inactive tab dividers")));
                    toggle(S("ctrl_tabs_new_button"), g->ShowNewTabButton, Label(S("New tab button (+)")));
                    toggle(S("ctrl_tabs_new_divider"), g->ShowNewTabDivider, Label(S("Divider before +")), !g->ShowNewTabButton);
                    toggle(S("ctrl_tabs_close"), g->ShowCloseButtons, Label(S("Close buttons")));
                    toggle(S("ctrl_tabs_middle"), g->CloseOnMiddleClick, Label(S("Middle-click to close")));
                    UI::EndContainer();
                }
                UI::BeginContainer(S("drag_controls"), row);
                {
                    toggle(S("ctrl_tabs_reorder"), g->TabsAllowReorder, Label(S("Allow reorder")));
                    toggle(S("ctrl_tabs_tearout"), g->TabsAllowTearOut, Label(S("Allow tear-out")));
                    toggle(S("ctrl_tabs_shadow"), g->TabDragShadow, Label(S("Drag shadow")));
                    if (g->DocCount != c_initialDocCount || g->RailCount != std::size(g->RailOrder) ||
                        !std::is_sorted(std::begin(g->DocOrder), std::end(g->DocOrder)) ||
                        !std::is_sorted(std::begin(g->RailOrder), std::end(g->RailOrder)))
                    {
                        if (UI::Button::Build(S("ctrl_tabs_restore"), Label(S("Restore tabs")), UI::Button::Options{}.Outline()).Activated())
                            RestoreTabs();
                    }
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildSplitViewPage()
        {
            StoryHeader(S("Resizable multi-pane split containers with drag handles and minimum pane constraints."));

            BeginStage(S("sp_stage"), 260, false);
            {
                UI::SplitView::State* st = g->SplitDir == 0 ? g->HSplit : g->VSplit;
                UI::SplitView::Options opts = g->SplitDir == 0
                                                  ? UI::SplitView::Options{}.MinFirst(140).MinSecond(140)
                                                  : UI::SplitView::Options{}.Column().MinFirst(70).MinSecond(70);
                UI::SplitView::Begin(S("stage_split"), st, opts.Height(UI::SizePixels(UI::Sp(220)))
                                                              .Border(UI::Border(1))
                                                              .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                                                              .BorderRadius(UI::BorderRadius(UI::PanelCornerRadius())));
                {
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
                }
                UI::SplitView::End(st);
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
            StoryHeader(S("Collapsible disclosure sections supporting single-open or multi-expand modes."));

            BeginPlayground(S("acc_stage"));
            {
                UI::Accordion::Begin(S("stage_acc"), g->Acc, UI::Accordion::Options{}.Width(UI::SizeFill()).AllowMultiple(g->AccMulti));
                UI::Accordion::BeginItem(g->Acc, 1);
                UI::Accordion::BuildHeader(g->Acc, Label(S("What makes LoopUI fast?")));
                if (UI::Accordion::AcceptsContent(g->Acc))
                    UI::Text(S("a0_t"), Label(S("Single-pass flexbox layout, pooled arenas, and GPU-batched primitives keep frame times under 1 ms.")), SecondaryText());
                UI::Accordion::EndItem(g->Acc);

                UI::Accordion::BeginItem(g->Acc, 2);
                UI::Accordion::BuildHeader(g->Acc, Label(S("How does theming work?")));
                if (UI::Accordion::AcceptsContent(g->Acc))
                    UI::Text(S("a1_t"), Label(S("Every component reads semantic tokens from UI::Theme so light, dark, and custom accents update instantly.")), SecondaryText());
                UI::Accordion::EndItem(g->Acc);

                UI::Accordion::BeginItem(g->Acc, 3);
                UI::Accordion::BuildHeader(g->Acc, Label(S("Can apps be tested automatically?")));
                if (UI::Accordion::AcceptsContent(g->Acc))
                    UI::Text(S("a2_t"), Label(S("Yes: the loopui CLI and offscreen harness drive real input, assertions, and pixel checks headlessly.")), SecondaryText());
                UI::Accordion::EndItem(g->Acc);
                UI::Accordion::End(g->Acc);
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_acc_mul"), S("Allow multiple open"), g->AccMulti);
            }
            EndPlayground();
        }

        void BuildCardPage()
        {
            StoryHeader(S("Surface containers with elevated, outlined, and filled styles plus optional click affordance."));

            BeginPlayground(S("card_stage"));
            {
                using Variant = UI::Card::Variant;
                constexpr Variant variants[] = { Variant::Elevated, Variant::Outlined, Variant::Filled };
                UI::Card::Begin(S("stage_card"), UI::Card::Options{}.Width(UI::SizeFill()).MaxWidth(UI::SizePixels(UI::Sp(340)))
                    .Variant(variants[UI::ComboBox::SelectedIndex(g->CardVariantPicker)]).Clickable(g->CardClickable));
                UI::BeginContainer(S("card_top"), RowOptions().JustifyContent(UI::JustifyContent::SpaceBetween));
                UI::Text(S("ct"), Label(S("Release v" LOOPUI_GALLERY_VERSION)), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
                UI::Badge::Build(S("cb"), Label(S("Ready")), UI::Badge::Options{}.Success());
                UI::EndContainer();
                UI::Text(S("cd"), Label(S("All checks passing across Windows x64 and macOS ARM64.")), SecondaryText());
                if (UI::Card::End().Activated()) g->CardClicks++;

                if (g->CardClicks > 0)
                    UI::Text(S("card_cnt"), FormatU32(S("Activated %u time(s)"), g->CardClicks), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                const SChar* vars[] = { S("Elevated"), S("Outlined"), S("Filled") };
                ChoiceProperty(S("ctrl_card_var"), S("Variant"), vars, g->CardVariantPicker);
                ToggleProperty(S("ctrl_card_clk"), S("Clickable"), g->CardClickable);
            }
            EndPlayground();
        }

        void BuildNavigationPage()
        {
            StoryHeader(S("Breadcrumbs for hierarchy, pagination for result sets, and steppers for multi-step flows."));

            BeginStage(S("nav_stage"), 260, false);
            {
                UI::BeginContainer(S("nav_col"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* crumbs[] = { S("Workspace"), S("Packages"), S("loopui-core"), S("widgets") };
                    UI::Breadcrumb::Item items[4] = {};
                    const u32 count = (u32)g->NavCrumb + 1;
                    for (u32 i = 0; i < count; i++) items[i] = { Label(crumbs[i]), i == 0 ? Icons::Icon(UI::IconId::Home) : Icons::Icon() };
                    const UI::Breadcrumb::Result br = UI::Breadcrumb::Build(S("stage_crumbs"), items, count);
                    if (br.Clicked >= 0) g->NavCrumb = br.Clicked;

                    UI::Divider(S("nd1"));

                    const UI::Pagination::Result pr = UI::Pagination::Build(S("stage_pages"), g->NavPage, 12, UI::Pagination::Options{}.ShowEdges());
                    if (pr.Changed) g->NavPage = pr.Page;

                    UI::Divider(S("nd2"));

                    const UI::Stepper::Item steps[] = {
                        { .Label = Label(S("Configure")), .Description = Label(S("Select target")) },
                        { .Label = Label(S("Build")),     .Description = Label(S("Compile & link")) },
                        { .Label = Label(S("Verify")),    .Description = Label(S("Run harness")) },
                        { .Label = Label(S("Ship")),      .Description = Label(S("Publish SDK")) },
                    };
                    const UI::Stepper::Result sr = UI::Stepper::Build(S("stage_stepper"), steps, 4, g->NavStep, UI::Stepper::Options{}.Interactive().AllowFutureNavigation(true));
                    if (sr.Clicked >= 0) g->NavStep = (u32)sr.Clicked;
                }
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    if (UI::Button::Build(S("ctrl_nav_reset"), Label(S("Reset Path")), UI::Button::Options{}.Outline().Small()).Activated()) g->NavCrumb = 3;
                    if (UI::Button::Build(S("ctrl_step_prev"), Label(S("Previous Step")), UI::Button::Options{}.Outline().Small().Disabled(g->NavStep == 0)).Activated()) g->NavStep--;
                    if (UI::Button::Build(S("ctrl_step_next"), Label(S("Next Step")), UI::Button::Options{}.Primary().Small().Disabled(g->NavStep >= 3)).Activated()) g->NavStep++;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildToolbarStatusPage()
        {
            StoryHeader(S("Command toolbars, status bar regions, and inline styled rich text runs."));

            BeginStage(S("tb_stage"), 240, false);
            {
                UI::BeginContainer(S("tb_demo"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Column()
                                                     .Border(UI::Border(1))
                                                     .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                                                     .BorderRadius(UI::BorderRadius(UI::PanelCornerRadius())));
                {
                    UI::Toolbar::Begin(S("stage_tb"), UI::Toolbar::Options{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS))));
                    if (UI::Button::BuildIcon(S("tb_b"), UI::IconId::Bold, UI::Button::Options{}.Ghost().Toggled(g->TbBold)).Activated()) g->TbBold = !g->TbBold;
                    if (UI::Button::BuildIcon(S("tb_i"), UI::IconId::Italic, UI::Button::Options{}.Ghost().Toggled(g->TbItalic)).Activated()) g->TbItalic = !g->TbItalic;
                    if (UI::Button::BuildIcon(S("tb_u"), UI::IconId::Underline, UI::Button::Options{}.Ghost().Toggled(g->TbUnder)).Activated()) g->TbUnder = !g->TbUnder;
                    UI::Toolbar::Separator(S("tb_sep"));
                    const SChar* aligns[] = { S("Left"), S("Center"), S("Right") };
                    const i32 pa = Segmented(S("tb_align"), aligns, g->TbAlign, UI::SegmentedButton::Options{}.Small());
                    if (pa >= 0) g->TbAlign = pa;
                    UI::Toolbar::Spacer(S("tb_sp"));
                    UI::Button::Build(S("tb_share"), Label(S("Share")), UI::Button::Options{}.Primary().Small());
                    UI::Toolbar::End();

                    UI::Divider(S("tb_d1"));

                    UI::BeginContainer(S("tb_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(20))));
                    {
                        const SChar* copy = S("LoopUI renders crisp native typography with semantic accent spans and inline code like UI::Toolbar::Begin.");
                        const UI::RichText::Span spans[] = {
                            { .Start = 15, .Length = 23, .FontWeight = Renderer::FontWeight::Bold },
                            { .Start = 53, .Length = 12, .TextColor = UI::Theme::GetColor(UI::Theme::ColorToken::Accent), .FontWeight = Renderer::FontWeight::Bold },
                            { .Start = 87, .Length = 18, .FontFamily = UI::Theme::MonoFontFamily() },
                        };
                        UI::RichText::Build(S("stage_rich"), Label(copy), spans, 3, UI::RichText::Options{}.Selectable());
                    }
                    UI::EndContainer();

                    UI::Divider(S("tb_d2"));

                    UI::StatusBar::Begin(S("stage_sb"));
                    UI::StatusBar::Text(S("sb_branch"), Label(S("main")));
                    UI::Toolbar::Separator(S("sb_s1"));
                    UI::StatusBar::Text(S("sb_enc"), Label(S("UTF-8")));
                    UI::Toolbar::Spacer(S("sb_sp"));
                    UI::StatusBar::BuildItem(S("sb_ok"), Label(S("Ready")), UI::IconId::Checkmark);
                    UI::StatusBar::End();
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
                default: S_FAIL(S("Unknown Layout example"));
            }
        }

        void Shutdown()
        {
            UI::Tabs::ReleaseState(g->DocTabs);
            UI::Tabs::ReleaseState(g->RailTabs);
            UI::SplitView::ReleaseState(g->HSplit);
            UI::SplitView::ReleaseState(g->VSplit);
            UI::Accordion::ReleaseState(g->Acc);
            UI::ComboBox::ReleaseState(g->CardVariantPicker);
        }
    }

    const DomainModule LayoutModule = {
        .Initialize = Layout::Initialize,
        .BuildPage = Layout::BuildPage,
        .Shutdown = Layout::Shutdown,
    };
}
