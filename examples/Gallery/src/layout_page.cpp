#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/card.h"
#include "loopui/ui/components/internal/chrome.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/grid.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/controls/link.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/controls/toolbar.h"

namespace Gallery
{
    namespace
    {
        struct State
        {
            UI::SplitView::State* Split;
            UI::SplitView::State* Stack;
            UI::Accordion::State* Faq;
            UI::Accordion::State* Settings;
            UI::Accordion::State* Files;
            u32 OpenFiles;
            u32 CardClicks;
            u32 ToolClicks;
            u32 CrumbClicks;
            i32 LastCrumb;
            u32 LinkClicks;
        };

        State* g = nullptr;

        constexpr const SChar* c_crumbLabels[] = { S("Home"), S("Projects"), S("LoopUI"), S("Components") };
        constexpr u32 c_crumbCount = sizeof(c_crumbLabels) / sizeof(c_crumbLabels[0]);

        constexpr const SChar* c_longCrumbLabels[] = { S("Workspace"), S("A folder with a rather long name"), S("Another deeply nested folder"),
            S("Quarterly report final v2.txt") };
        constexpr u32 c_longCrumbCount = sizeof(c_longCrumbLabels) / sizeof(c_longCrumbLabels[0]);

        SString Count(const SChar* format, u32 n)
        {
            SChar buffer[96];
            SStr_Format(buffer, format, n);
            return SString_FromCStr(UI::GetArena(), buffer);
        }

        void Paragraph(const SChar* id, const SChar* text)
        {
            UI::Text(id, Label(text),
                UI::TextOptions{}
                    .Width(UI::SizeFill())
                    .TextWrap(UI::TextWrap::Wrap)
                    .FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
        }

        void Hint(const SChar* id, const SChar* text)
        {
            UI::Text(id, Label(text),
                UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Small)).FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted)));
        }

        UI::ElementOptions PaneOptions()
        {
            return UI::ElementOptions{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::L))).Gap(UI::Sp(UI::Theme::Spacing::S)).Overflow(UI::Overflow::Auto);
        }

        void PaneTitle(const SChar* id, const SChar* text) { UI::Text(id, Label(text), UI::TextOptions{}.Bold()); }

        void SplitViews()
        {
            BeginSection(S("split_section"), S("Split view"));
            UI::BeginContainer(S("split_frame"),
                UI::Chrome::Surface(UI::Chrome::SurfaceRole::Panel).Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(220))));
            {
                UI::SplitView::Begin(S("split_view"), g->Split, UI::SplitView::Options{}.MinFirst(120).MinSecond(160).Step(8));

                UI::SplitView::BeginItem(g->Split, 0, PaneOptions());
                PaneTitle(S("nav_title"), S("Folders"));
                const SChar* folders[] = { S("Inbox"), S("Drafts"), S("Sent"), S("Archive") };
                for (u32 i = 0; i < 4; i++)
                {
                    UI::Text(UI::KeyedID(S("folder"), i), Label(folders[i]),
                        UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
                }
                UI::SplitView::EndItem(g->Split);

                UI::SplitView::BeginItem(g->Split, 1);
                {
                    UI::SplitView::Begin(S("split_stack"), g->Stack, UI::SplitView::Options{}.Column().MinFirst(48).MinSecond(48));
                    UI::SplitView::BeginItem(g->Stack, 0, PaneOptions());
                    PaneTitle(S("editor_title"), S("Editor"));
                    Paragraph(S("editor_text"), S("Panes sit side by side or stacked. Drag a divider, or focus it and use the arrow keys, "
                                                  "Home and End. Double-click a divider to restore its starting split."));
                    UI::SplitView::EndItem(g->Stack);
                    UI::SplitView::BeginItem(g->Stack, 1, PaneOptions());
                    PaneTitle(S("output_title"), S("Output"));
                    Paragraph(S("output_text"), S("Each pane keeps a minimum size, and the split holds as the window resizes."));
                    UI::SplitView::EndItem(g->Stack);
                    UI::SplitView::End(g->Stack);
                }
                UI::SplitView::EndItem(g->Split);

                UI::SplitView::End(g->Split);
            }
            UI::EndContainer();
            EndSection();
        }

        void Accordions()
        {
            BeginSection(S("accordion_section"), S("Accordion"));
            UI::BeginContainer(S("accordion_row"), RowOptions().AlignItems(UI::AlignItems::Start));
            {
                UI::Accordion::Begin(S("accordion"), g->Faq);
                if (UI::Accordion::BeginItem(g->Faq, 1, Label(S("What is LoopUI?"))))
                    Paragraph(S("faq_what"), S("An immediate-mode UI framework for desktop apps on Windows and macOS."));
                UI::Accordion::EndItem(g->Faq);
                if (UI::Accordion::BeginItem(g->Faq, 2, Label(S("Getting started"))))
                {
                    Paragraph(S("faq_start"), S("Build the Gallery, start it with the loopui CLI, and drive it from the command line."));
                    UI::Button(S("faq_button"), Label(S("Read more")), UI::ButtonOptions{}.Small());
                }
                UI::Accordion::EndItem(g->Faq);
                if (UI::Accordion::BeginItem(g->Faq, 3, Label(S("Keyboard support"))))
                    Paragraph(S("faq_keys"), S("Up and Down move between headers. Enter or Space opens and closes a section."));
                UI::Accordion::EndItem(g->Faq);
                if (UI::Accordion::BeginItem(g->Faq, 4, Label(S("Theming and accents"))))
                    Paragraph(S("faq_theme"), S("Every colour comes from the theme, so sections follow the light and dark appearance."));
                UI::Accordion::EndItem(g->Faq);
                UI::Accordion::End(g->Faq);

                UI::Accordion::Begin(S("accordion_multi"), g->Settings, UI::Accordion::Options{}.AllowMultiple());
                if (UI::Accordion::BeginItem(g->Settings, 1, Label(S("Notifications"))))
                    Paragraph(S("multi_notify"), S("Several sections can stay open at once in this one."));
                UI::Accordion::EndItem(g->Settings);
                if (UI::Accordion::BeginItem(g->Settings, 2, Label(S("Privacy"))))
                    Paragraph(S("multi_privacy"), S("Opening this section leaves the others as they are."));
                UI::Accordion::EndItem(g->Settings);
                if (UI::Accordion::BeginItem(g->Settings, 3, Label(S("Storage"))))
                    Paragraph(S("multi_storage"), S("Nothing to configure here yet."));
                UI::Accordion::EndItem(g->Settings);
                UI::Accordion::End(g->Settings);

                UI::Accordion::Begin(S("accordion_custom"), g->Files, UI::Accordion::Options{}.AllowMultiple().Dividers(false));
                constexpr const SChar* names[] = { S("readme.md"), S("build.log"), S("empty.txt") };
                constexpr const SChar* sizes[] = { S("2 KB"), S("14 KB"), S("0 KB") };
                constexpr const SChar* bodies[] = { S("How to build and run the project."), S("The last build's output, with two warnings."), S("") };
                for (u32 i = 0; i < 3; i++)
                {
                    const bool empty = i == 2;
                    UI::Accordion::BeginHeader(
                        g->Files, i + 1, UI::Accordion::ItemOptions{}.Expanded((g->OpenFiles >> i) & 1u).Static(empty));
                    UI::Text(S("file_name"), Label(names[i]), UI::TextOptions{}.Width(UI::SizeFill()));
                    UI::Text(S("file_size"), Label(sizes[i]), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted)));
                    UI::Accordion::Chevron(g->Files);
                    if (UI::Accordion::EndHeader(g->Files)) Paragraph(S("file_body"), bodies[i]);
                    if (UI::Accordion::EndItem(g->Files).Toggled) g->OpenFiles ^= 1u << i;
                }
                UI::Accordion::End(g->Files);
            }
            UI::EndContainer();
            EndSection();
        }

        void CardBody(const SChar* id, const SChar* title, const SChar* subtitle, const SChar* body)
        {
            UI::CardHeader(UI::KeyedID(id, 0), Label(title), Label(subtitle));
            Paragraph(UI::KeyedID(id, 1), body);
        }

        void Cards()
        {
            BeginSection(S("card_section"), S("Cards"));
            UI::BeginContainer(S("card_row"), RowOptions().Height(UI::SizeFit()).AlignItems(UI::AlignItems::Stretch));
            {
                UI::BeginCard(S("card_outlined"));
                CardBody(S("outlined"), S("Outlined"), S("The default"), S("A quiet edge on the panel surface."));
                UI::EndCard();

                UI::BeginCard(S("card_elevated"), UI::CardOptions{}.Elevated());
                CardBody(S("elevated"), S("Elevated"), S("Lifted with a shadow"), S("For content that has to stand out."));
                UI::EndCard();

                UI::BeginCard(S("card_filled"), UI::CardOptions{}.Filled());
                CardBody(S("filled"), S("Filled"), S("A muted fill"), S("No visible edge; it reads as a group."));
                UI::EndCard();
            }
            UI::EndContainer();

            UI::BeginContainer(S("card_row_interactive"), RowOptions().Height(UI::SizeFit()).AlignItems(UI::AlignItems::Stretch));
            {
                UI::BeginCard(S("card_clickable"), UI::CardOptions{}.Clickable());
                CardBody(S("clickable"), S("Clickable card"), S("The whole card is one target"), S("Hover, press, or focus it and press Enter."));
                UI::Text(S("card_clicks"), Count(S("Times opened: %u"), g->CardClicks),
                    UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Small)).FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent)));
                if (UI::EndCard().Activated()) g->CardClicks++;

                UI::BeginCard(S("card_disabled"), UI::CardOptions{}.Clickable().Disabled());
                CardBody(S("disabled_card"), S("Disabled card"), S("Not available"), S("A clickable card that cannot be used right now."));
                UI::EndCard();

                UI::BeginCard(S("card_small"), UI::CardOptions{}.Small().Filled());
                CardBody(S("small_card"), S("Compact card"), S("Small size"), S("Tighter padding for dense layouts."));
                UI::EndCard();
            }
            UI::EndContainer();
            EndSection();
        }

        void Grids()
        {
            BeginSection(S("grid_section"), S("Grid: as many columns as fit, at least 160 pixels each"));
            UI::BeginGrid(S("grid"), UI::GridOptions{}.MinColWidth(UI::Sp(160)).Uniform().Gap(UI::Sp(UI::Theme::Spacing::M)));
            for (u32 i = 0; i < 9; i++)
            {
                SChar title[16];
                SStr_Format(title, S("Tile %u"), i + 1);
                UI::BeginCard(UI::KeyedID(S("tile"), i), UI::CardOptions{}.Filled());
                UI::Text(S("title"), Label(title), UI::TextOptions{}.Bold());
                UI::Text(S("body"), Label(i % 3 == 0 ? S("Tiles in a row share its height.") : S("Resize the window to change the column count.")),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
                UI::EndCard();
            }
            UI::EndGrid();
            EndSection();
        }

        void CustomScrollbar()
        {
            BeginSection(S("scrollbar_section"), S("A scrolling area that places its own scrollbar"));
            UI::BeginContainer(S("scroll_row"), RowOptions().Width(UI::SizeFit()).Height(UI::SizePixels(UI::Sp(140))).AlignItems(UI::AlignItems::Stretch).Gap(UI::Sp(UI::Theme::Spacing::S)));
            UI::Element& log = UI::BeginContainer(S("scroll_log"), UI::ElementOptions{}
                                                                  .Width(UI::SizePixels(UI::Sp(360)))
                                                                  .Height(UI::SizeFill())
                                                                  .Column()
                                                                  .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S)))
                                                                  .BorderRadius(UI::BorderRadius(UI::Sp(6)))
                                                                  .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                                  .Overflow(UI::Overflow::Scroll)
                                                                  .HideScrollbar());
            UI::BeginContainer(S("entries"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().FlexShrink(0).Gap(UI::Sp(UI::Theme::Spacing::XS)));
            for (u32 i = 0; i < 20; i++)
            {
                SChar line[32];
                SStr_Format(line, S("Entry %u"), i + 1);
                UI::Text(UI::KeyedID(S("entry"), i), Label(line));
            }
            UI::EndContainer();
            UI::EndContainer();
            UI::BeginContainer(S("scroll_rail"), UI::ElementOptions{}
                                                     .Width(UI::SizePixels(UI::Sp(12)))
                                                     .Height(UI::SizeFill())
                                                     .BorderRadius(UI::BorderRadius(UI::Sp(6)))
                                                     .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceMuted)));
            UI::Scrollbar(&log);
            UI::EndContainer();
            UI::EndContainer();
            EndSection();
        }

        bool Tool(const SChar* id, UI::IconId icon) { return UI::IconButton(id, icon, UI::ButtonOptions{}.Ghost()).Activated(); }

        void Bars()
        {
            BeginSection(S("bars_section"), S("Toolbar and status bar"));
            UI::BeginContainer(S("bars_frame"), UI::Chrome::Surface(UI::Chrome::SurfaceRole::Panel).Width(UI::SizeFill()).Column());
            {
                UI::BeginToolbar(S("layout_toolbar"), UI::ToolbarOptions{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS))));
                {
                    const UI::IconId tools[] = { UI::IconId::Add, UI::IconId::Save, UI::IconId::Copy, UI::IconId::Undo, UI::IconId::Redo,
                        UI::IconId::Bold, UI::IconId::Italic, UI::IconId::Underline };
                    for (u32 i = 0; i < 8; i++)
                    {
                        if (i == 3) UI::ToolbarSeparator(S("tool_sep_edit"));
                        if (i == 5) UI::ToolbarSeparator(S("tool_sep_format"));
                        if (Tool(UI::KeyedID(S("tool"), i), tools[i])) g->ToolClicks++;
                    }
                    UI::ToolbarSpacer(S("tool_spacer"));
                    if (Tool(S("tool_search"), UI::IconId::Search)) g->ToolClicks++;
                    if (Tool(S("tool_more"), UI::IconId::More)) g->ToolClicks++;
                }
                UI::EndToolbar();
                UI::Divider(S("bars_rule"));

                UI::BeginContainer(S("bars_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(72))).Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::L))));
                Paragraph(S("bars_text"), S("A toolbar holds icon buttons in groups; the arrow keys move between them. The status bar below "
                                            "carries muted text and small clickable items."));
                UI::EndContainer();

                const u16 panel = UI::Theme::PanelRadius();
                const u16 inner = panel > 1 ? (u16)(panel - 1) : 0;
                UI::BeginStatusBar(S("status_bar"), UI::StatusBarOptions{}.BorderRadius(UI::BorderRadius(0, 0, inner, inner)));
                {
                    if (UI::StatusBarItem(S("status_branch"), Label(S("main")), UI::IconId::Sync).Activated()) g->ToolClicks++;
                    UI::StatusBarText(S("status_text"), Count(S("Actions: %u"), g->ToolClicks));
                    UI::ToolbarSpacer(S("status_spacer"));
                    UI::StatusBarText(S("status_position"), Label(S("Ln 12, Col 4")));
                    UI::StatusBarItem(S("status_problems"), Label(S("No problems")), UI::IconId::Checkmark);
                }
                UI::EndStatusBar();
            }
            UI::EndContainer();
            EndSection();
        }

        void Breadcrumbs()
        {
            BeginSection(S("breadcrumb_section"), S("Breadcrumb"));
            UI::BreadcrumbItem crumbs[c_crumbCount] = {};
            for (u32 i = 0; i < c_crumbCount; i++) crumbs[i] = { Label(c_crumbLabels[i]), i == 0 ? Icons::Icon(UI::IconId::Home) : Icons::Icon() };
            const UI::BreadcrumbResult result = UI::Breadcrumb(S("breadcrumb"), crumbs, c_crumbCount);
            if (result.Clicked >= 0)
            {
                g->CrumbClicks++;
                g->LastCrumb = result.Clicked;
            }
            UI::BeginContainer(S("crumb_row"), RowOptions().Height(UI::SizeFit()));
            UI::Text(S("crumb_clicks"), Count(S("Breadcrumb clicks: %u"), g->CrumbClicks), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
            if (g->LastCrumb >= 0) UI::Text(S("crumb_last"), Label(c_crumbLabels[g->LastCrumb]), UI::TextOptions{}.Bold());
            UI::EndContainer();

            UI::BreadcrumbItem longCrumbs[c_longCrumbCount] = {};
            for (u32 i = 0; i < c_longCrumbCount; i++) longCrumbs[i] = { Label(c_longCrumbLabels[i]) };
            UI::Breadcrumb(S("breadcrumb_narrow"), longCrumbs, c_longCrumbCount, UI::BreadcrumbOptions{}.Small().MaxWidth(UI::SizePixels(UI::Sp(360))));
            Hint(S("breadcrumb_hint"), S("Small, in a narrow space: labels truncate rather than wrap."));
            EndSection();
        }

        void Links()
        {
            BeginSection(S("link_section"), S("Links"));
            UI::BeginContainer(S("link_row"), RowOptions().Height(UI::SizeFit()).Gap(UI::Sp(UI::Theme::Spacing::XS)));
            {
                UI::Text(S("link_lead"), Label(S("Read the")));
                if (UI::Link(S("link_docs"), Label(S("documentation"))).Activated()) g->LinkClicks++;
                UI::Text(S("link_middle"), Label(S("or the")));
                if (UI::Link(S("link_guide"), Label(S("design guide")), UI::LinkOptions{}.Underline()).Activated()) g->LinkClicks++;
                UI::Link(S("link_disabled"), Label(S("Unavailable link")), UI::LinkOptions{}.Disabled());
            }
            UI::EndContainer();
            UI::Text(S("link_clicks"), Count(S("Links followed: %u"), g->LinkClicks), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_PushAndZeroStruct(permanentArena, State);
            g->Split = UI::SplitView::MakeState(permanentArena, 0.3f);
            g->Stack = UI::SplitView::MakeState(permanentArena, 0.5f);
            g->Faq = UI::Accordion::MakeState(permanentArena);
            g->Settings = UI::Accordion::MakeState(permanentArena);
            g->Files = UI::Accordion::MakeState(permanentArena);
            g->LastCrumb = -1;
            UI::Accordion::SetExpanded(g->Faq, 1, true);
            UI::Accordion::SetExpanded(g->Settings, 1, true);
        }

        void Build()
        {
            SplitViews();
            Accordions();
            Cards();
            Grids();
            Bars();
            Breadcrumbs();
            Links();
            CustomScrollbar();
        }

        void BuildLayers() {}
    }

    const Page LayoutPage = { S("Layout"), Initialize, Build, BuildLayers };
}
