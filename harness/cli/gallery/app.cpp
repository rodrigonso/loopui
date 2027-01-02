#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "harness/cli/studio.h"
#include "loopui_gallery_icon.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        constexpr u16 c_sidebarWidth = 224;
        constexpr u16 c_sectionInset = 10;
        constexpr u16 c_sectionIconSize = 14;
        constexpr u16 c_extraIconGap = 4;
        constexpr u16 c_footerHeight = 44;
        constexpr u16 c_propertiesWidth = 268;
        constexpr u16 c_playgroundGap = 16;

        using UI::IconId;
        enum class Group : u32 { Start, Foundations, Controls, Inputs, Pickers, Layout, Feedback, Overlays, Collections, Tools, Count };
        struct GroupInfo
        {
            const SChar* Title;
            IconId Icon;
        };
        constexpr GroupInfo c_groups[] = {
            { S("Start"), IconId::None },
            { S("Foundations"), IconId::Library },
            { S("Controls"), IconId::TouchPointer },
            { S("Inputs"), IconId::Keyboard },
            { S("Pickers"), IconId::Calendar },
            { S("Layout & Nav"), IconId::DockBottom },
            { S("Feedback"), IconId::Comment },
            { S("Overlays"), IconId::NewWindow },
            { S("Collections"), IconId::Grid },
            { S("Tools"), IconId::Repair },
        };
        static_assert(LoopUI::ArrayCount(c_groups) == (u32)Group::Count);

        struct Example
        {
            PageId Id = PageId::Count;
            const DomainModule* Module = nullptr;
            const SChar* Tab = nullptr;
        };

        struct Page
        {
            static constexpr u32 MaxExamples = 3;
            Group Section;
            const SChar* Title;
            Example Items[MaxExamples];
            IconId StartIcon = IconId::None;

            constexpr u32 Count() const
            {
                u32 count = 0;
                while (count < MaxExamples && Items[count].Module) ++count;
                return count;
            }
        };

        constexpr Page c_pages[] = {
            { Group::Start, S("Overview"), {{ PageId::Overview, &OverviewModule }}, IconId::Home },
            { Group::Start, S("Theme Studio"), {{ PageId::ThemeStudio, &OverviewModule }}, IconId::Color },
            { Group::Foundations, S("Text"), {{ PageId::Text, &FoundationsModule }} },
            { Group::Foundations, S("Markdown"), {{ PageId::Markdown, &DocumentsModule }} },
            { Group::Foundations, S("Icons"), {{ PageId::Icons, &FoundationsModule }} },
            { Group::Controls, S("Buttons"), {
                { PageId::Button, &ControlsModule, S("Button") },
                { PageId::SegmentedButton, &ControlsModule, S("Segmented Button") } } },
            { Group::Controls, S("Selection Controls"), {
                { PageId::Checkbox, &ControlsModule, S("Checkbox") },
                { PageId::Switch, &ControlsModule, S("Switch") },
                { PageId::RadioGroup, &ControlsModule, S("Radio Group") } } },
            { Group::Controls, S("Link & HotKey"), {{ PageId::LinkHotKey, &ControlsModule }} },
            { Group::Inputs, S("Text Fields"), {
                { PageId::TextInput, &InputsModule, S("Text Input") },
                { PageId::FormField, &InputsModule, S("Form Field") },
                { PageId::NumberField, &InputsModule, S("Number Field") } } },
            { Group::Inputs, S("Slider"), {{ PageId::Slider, &InputsModule }} },
            { Group::Inputs, S("Text Editor"), {{ PageId::TextEditor, &InputsModule }} },
            { Group::Inputs, S("Tag Input"), {{ PageId::TagInput, &InputsModule }} },
            { Group::Inputs, S("File Drop Zone"), {{ PageId::FileDropZone, &InputsModule }} },
            { Group::Pickers, S("Dropdowns"), {
                { PageId::ComboBox, &PickersModule, S("ComboBox") },
                { PageId::MultiSelect, &PickersModule, S("MultiSelect") },
                { PageId::TreeSelect, &PickersModule, S("TreeSelect") } } },
            { Group::Pickers, S("Date & Time"), {
                { PageId::DateCalendar, &PickersModule, S("Date & Calendar") },
                { PageId::TimePicker, &PickersModule, S("Time Picker") } } },
            { Group::Pickers, S("Color Picker"), {{ PageId::ColorPicker, &PickersModule }} },
            { Group::Layout, S("Tabs"), {{ PageId::Tabs, &LayoutModule }} },
            { Group::Layout, S("SplitView"), {{ PageId::SplitView, &LayoutModule }} },
            { Group::Layout, S("Accordion"), {{ PageId::Accordion, &LayoutModule }} },
            { Group::Layout, S("Card"), {{ PageId::Card, &LayoutModule }} },
            { Group::Layout, S("Navigation"), {{ PageId::Navigation, &LayoutModule }} },
            { Group::Layout, S("Toolbar & Status"), {{ PageId::ToolbarStatus, &LayoutModule }} },
            { Group::Feedback, S("Progress & Spinner"), {{ PageId::ProgressSpinner, &FeedbackModule }} },
            { Group::Feedback, S("Notifications"), {
                { PageId::AlertBanner, &FeedbackModule, S("Alert & Banner") },
                { PageId::Toast, &OverlaysModule, S("Toast") } } },
            { Group::Feedback, S("Indicators"), {
                { PageId::BadgeChip, &FeedbackModule, S("Badge & Chip") },
                { PageId::Avatar, &FeedbackModule, S("Avatar") } } },
            { Group::Feedback, S("Empty State"), {{ PageId::EmptyState, &FeedbackModule }} },
            { Group::Overlays, S("Dialogs"), {
                { PageId::Modal, &OverlaysModule, S("Modal") },
                { PageId::Sheet, &OverlaysModule, S("Sheet") } } },
            { Group::Overlays, S("Popover & Tooltip"), {{ PageId::PopoverTooltip, &OverlaysModule }} },
            { Group::Overlays, S("Menus"), {{ PageId::Menus, &OverlaysModule }} },
            { Group::Collections, S("ListView"), {{ PageId::ListView, &OverlaysModule }} },
            { Group::Collections, S("ChatView"), {{ PageId::ChatView, &ChatModule }} },
            { Group::Collections, S("TreeView"), {{ PageId::TreeView, &OverlaysModule }} },
            { Group::Collections, S("TableView"), {{ PageId::TableView, &OverlaysModule }} },
            { Group::Tools, S("Automation"), {{ PageId::Automation, &AutomationModule }} },
            { Group::Tools, S("Desktop"), {{ PageId::Desktop, &DesktopModule }} },
            { Group::Tools, S("Custom shaders"), {{ PageId::CustomShaders, &ShadersModule }} },
        };
        static_assert([] {
            bool seen[(u32)PageId::Count] = {};
            for (const Page& page : c_pages)
            {
                const u32 count = page.Count();
                if (!count) return false;
                for (u32 i = 0; i < count; ++i)
                {
                    const auto id = (u32)page.Items[i].Id;
                    if (id >= LoopUI::ArrayCount(seen) || seen[id] || (count > 1 && !page.Items[i].Tab)) return false;
                    seen[id] = true;
                }
            }
            for (bool present : seen) if (!present) return false;
            return true;
        }(), "Each Gallery example needs exactly one destination");

        const DomainModule* const c_modules[] = {
            &OverviewModule,
            &FoundationsModule,
            &DocumentsModule,
            &ChatModule,
            &ControlsModule,
            &InputsModule,
            &PickersModule,
            &LayoutModule,
            &FeedbackModule,
            &OverlaysModule,
            &DesktopModule,
            &ShadersModule,
            &AutomationModule,
        };

        struct ShellState
        {
            GalleryHost Host = {};
            Image::Handle Logo = {};
            const Page* ActivePage = &c_pages[0];
            u32 ActiveTab = 0;
            UI::Accordion::State* Groups = nullptr;
            UI::Tabs::State* Examples = nullptr;
            UI::TextInput::State* Search = nullptr;
            UI::Input::ActionHandle FindPage = {};
            Studio::SidePanel Sidebar;
            UI::Animation::Float SidebarReveal = {};
            bool ResetScroll = false;
            bool StackProperties = false;
            UI::Modal::State* Settings = nullptr;
        };

        ShellState* g = nullptr;

        const Page& FindPage(PageId id, u32& tab)
        {
            for (const Page& page : c_pages)
            {
                const u32 count = page.Count();
                for (tab = 0; tab < count; ++tab)
                    if (page.Items[tab].Id == id) return page;
            }
            S_FAIL(S("Unknown Gallery page"));
        }

        void NavigateTo(PageId id)
        {
            if (UI::Popover::IsOpen(g->Sidebar.Flyout)) UI::Popover::Close(g->Sidebar.Flyout);
            g->ActivePage = &FindPage(id, g->ActiveTab);
            g->ResetScroll = true;
            UI::RequestNextFrame(UI::FrameReason::Layout);
        }

        void BuildAppBar(u16 height)
        {
            Studio::BeginBar(height);
            {
                UI::BeginContainer(S("bar_leading"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center)
                    .FlexShrink(1).MinWidth(UI::SizePixels(0)).Gap(UI::Sp(8)));
                {
                    const bool open = g->Sidebar.IsOpen();
                    const SString label = Label(open ? S("Collapse sidebar") : S("Expand sidebar"));
                    const auto extent = UI::Button::IconExtent(IconId::DockBottom);
                    auto& dock = UI::Button::Begin<UI::Button::IconResult>(S("toggle_sidebar"), UI::Button::Options{}.Ghost()
                        .Width(extent).Height(extent).FlexShrink(0).Padding(UI::Padding(0)));
                    dock.DataAs<UI::Button::IconResult>().Label = label;
                    Studio::DockIcon(UI::Sheet::Side::Left, *UI::GetInheritedStyle().Text.FontColor);
                    const auto toggle = UI::Button::End<UI::Button::IconResult>();
                    UI::AppBar::AddControlArea(dock.Geometry.BorderRect);
                    UI::Tooltip::Build(S("panel_tip"), toggle, label, UI::Tooltip::Options{}.Bottom());
                    if (toggle.Activated()) g->Sidebar.Toggle();
                    Studio::Brand(g->Logo, S("LoopUI Gallery"));
                }
                UI::EndContainer();

                if (Host::GetAutomationState().Authorized)
                {
                    const auto stop = UI::Button::Build(S("stop_sharing"), Label(S("Stop sharing")), UI::Button::Options{}.Small().Outline().FlexShrink(0));
                    UI::AppBar::AddControlArea(stop.Box->Geometry.BorderRect);
                    if (stop.Activated()) Host::RevokeAutomation();
                }
                UI::AppBar::PlatformControls();
            }
            UI::AppBar::End();
        }

        void BuildFooter(u16 inset)
        {
            UI::BeginContainer(S("nav_foot"), RowOptions().Margin(UI::Margin(0, inset)).Height(UI::SizePixels(UI::Sp(c_footerHeight))).FlexShrink(0).Gap(UI::Sp(4))
                .Border(UI::Border(1, 0, 0, 0)).BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)));
            {
                UI::Text(S("ver"), Label(S("LoopUI v" LOOPUI_GALLERY_VERSION)), MutedText().FontSize(UI::Em(UI::Theme::Type::Caption))
                    .Width(UI::SizeFill()).MinWidth(UI::SizePixels(0)).TextOverflow(Renderer::TextOverflow::Ellipsis));

                const auto button = UI::Button::Options{}.Ghost().Small();
                const bool isDark = UI::Settings::IsEffectiveThemeDark();
                const auto themeBtn = UI::Button::BuildIcon(S("bar_theme"), isDark ? IconId::Brightness : IconId::Contrast, button);
                UI::Tooltip::Build(S("bar_theme_tip"), themeBtn, Label(isDark ? S("Switch to Light theme") : S("Switch to Dark theme")), UI::Tooltip::Options{}.Top());
                if (themeBtn.Activated())
                    UI::Settings::SetTheme(isDark ? UI::Theme::Light : UI::Theme::Dark);

                const auto settings = UI::Button::BuildIcon(S("bar_studio"), IconId::Settings, button);
                UI::Tooltip::Build(S("bar_studio_tip"), settings, Label(S("Settings")), UI::Tooltip::Options{}.Top());
                if (settings.Activated()) UI::Modal::Open(g->Settings);
            }
            UI::EndContainer();
        }

        void NavHeading(IconId icon, const SChar* title)
        {
            const u16 size = UI::Sp(c_sectionIconSize);
            UI::Icon(S("section_icon"), icon, UI::IconOptions{}.Width(UI::SizePixels(size))
                .FontSize(size).Margin(UI::Margin(0, UI::Sp(c_extraIconGap), 0, 0)));
            UI::Text(S("section_title"), Label(title),
                UI::TextOptions{}.Width(UI::SizeFill()).TextOverflow(Renderer::TextOverflow::Ellipsis));
        }

        UI::Button::Options NavButton(bool active)
        {
            auto item = UI::Button::Options{}.Ghost().Width(UI::SizeFill()).JustifyContent(UI::JustifyContent::Start).Selected(active);
            if (active) item.BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Selection));
            return item;
        }

        UI::Element* NavLink(PageId id, const SChar* title, const UI::Button::Options& options)
        {
            const auto link = UI::Button::Build(UI::KeyedID(S("nav_item"), (u32)id), Label(title), options);
            if (link.Activated()) NavigateTo(id);
            return link.Box;
        }

        void DrawSectionGuide(UI::Element* content)
        {
            const auto* last = UI::LastChildOf(content);
            if (!last) return;
            const Color color = UI::Theme::GetColor(UI::Theme::ColorToken::ControlTrack).ScaleAlpha(0.7f);
            const auto bounds = content->Geometry.ContentRect;
            const i32 x = bounds.Left + UI::ToPhysical(UI::Sp(c_sectionInset)) + UI::ToPhysical(UI::Sp(c_sectionIconSize)) / 2;
            const auto rect = last->Geometry.BorderRect;
            const i32 line = UI::ToPhysical(1);
            Renderer::FillRect({ x, bounds.Top, x + line, (rect.Top + rect.Bottom) / 2 + line }, color);
        }

        void BuildNavigation()
        {
            const auto metrics = UI::GetControlMetrics();
            const auto rowHeight = metrics.Height;
            const u16 inset = UI::Sp(c_sectionInset);
            const auto indentPadding = [](UI::Element& item, i32 indent) {
                item.Layout.Padding.Left = (u16)(indent - item.Layout.Border.Left);
            };
            for (const Page& page : c_pages)
            {
                if (page.Section != Group::Start) continue;
                const auto id = page.Items[0].Id;
                indentPadding(UI::Button::Begin(UI::KeyedID(S("nav_item"), (u32)id),
                    NavButton(g->ActivePage == &page).Height(rowHeight).Padding(UI::Padding(0, inset))), UI::ToPhysical(inset));
                NavHeading(page.StartIcon, page.Title);
                if (UI::Button::End().Activated()) NavigateTo(id);
            }

            const i32 childIndent = UI::ToPhysical(inset) + UI::ToPhysical(UI::Sp(c_sectionIconSize))
                + UI::ToPhysical(metrics.Gap) + UI::ToPhysical(UI::Sp(c_extraIconGap));
            UI::Accordion::Begin(S("nav_groups"), g->Groups, UI::Accordion::Options{}.Bare().Dividers(false)
                .AllowMultiple().Padding(UI::Padding(0)).Content(UI::ElementOptions{}.Padding(UI::Padding(0))
                    .Gap(UI::Sp(2)).RenderForeground(DrawSectionGuide)));
            for (u32 group = 1; group < LoopUI::ArrayCount(c_groups); ++group)
            {
                UI::Accordion::BeginItem(g->Groups, group);
                UI::Accordion::BeginHeader(g->Groups, UI::Accordion::ItemOptions{}.Height(rowHeight).Padding(UI::Padding(0, inset)));
                NavHeading(c_groups[group].Icon, c_groups[group].Title);
                UI::Accordion::Chevron(g->Groups);
                UI::Accordion::EndHeader(g->Groups);
                if (UI::Accordion::AcceptsContent(g->Groups))
                {
                    for (const Page& page : c_pages)
                        if ((u32)page.Section == group)
                            indentPadding(*NavLink(page.Items[0].Id, page.Title,
                                NavButton(g->ActivePage == &page).Padding(UI::Padding(0, inset))), childIndent);
                }
                UI::Accordion::EndItem(g->Groups);
            }
            UI::Accordion::End(g->Groups);
        }

        void BuildSearchResults(SString query, bool submitted)
        {
            PageId first = PageId::Count;
            const auto result = [&](PageId id, const SChar* title, bool active) {
                if (first == PageId::Count) first = id;
                NavLink(id, title, NavButton(active));
            };
            for (const Page& page : c_pages)
            {
                bool matchedTab = false;
                for (u32 i = 0, count = page.Count(); i < count; ++i)
                {
                    const Example& item = page.Items[i];
                    if (!item.Tab || !ContainsCI(item.Tab, query)) continue;
                    result(item.Id, item.Tab, g->ActivePage == &page && g->ActiveTab == i);
                    matchedTab = true;
                }
                if (!matchedTab && (ContainsCI(page.Title, query) || ContainsCI(c_groups[(u32)page.Section].Title, query)))
                    result(page.Items[0].Id, page.Title, g->ActivePage == &page);
            }
            if (first == PageId::Count) UI::Text(S("no_matches"), Label(S("No matching components")), SecondaryText());
            else if (submitted) NavigateTo(first);
        }

        void BuildSidebar(bool focusSearch, UI::ElementOptions layout)
        {
            const u16 inset = UI::Sp(UI::Theme::Spacing::M);
            UI::BeginContainer(S("sidebar"), layout.FlexShrink(0).Column());
            {
                UI::TextInput::Begin(S("page_search"), g->Search, UI::TextInput::Options{}
                    .Width(UI::SizeFill()).MinHeight(UI::SizePixels(UI::Sp(34))).Margin(UI::Margin(0, inset, UI::Sp(UI::Theme::Spacing::S)))
                    .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceSunken))
                    .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle))
                    .LeadingIcon(IconId::Search).Placeholder(S("Search components")).Clearable());
                const auto bindings = UI::Input::GetBindings(g->FindPage);
                if (bindings.Count && SString_IsEmpty(UI::TextInput::Text(g->Search)))
                {
                    UI::TextInput::BeginTrailing(g->Search);
                    UI::Badge::BuildHotKey(S("search_shortcut"), bindings.Items[0].Chord);
                    UI::TextInput::EndTrailing(g->Search);
                }
                const auto search = UI::TextInput::End(g->Search);
                if (focusSearch) UI::SetKeyboardFocus(search.Box->ID);
                const SString query = UI::TextInput::Text(g->Search);
                auto& nav = UI::BeginContainer(S("nav_list"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill())
                    .Column().Padding(UI::Padding(UI::Sp(2), inset, UI::Sp(10))).Gap(UI::Sp(2)).Overflow(UI::Overflow::Auto));
                {
                    if (search.Changed) UI::ScrollTo(nav.ID, {});
                    if (SString_IsEmpty(query))
                    {
                        BuildNavigation();
                        if (search.Submitted) NavigateTo(PageId::Overview);
                    }
                    else BuildSearchResults(query, search.Submitted);
                }
                UI::EndContainer();

                BuildFooter(inset);
            }
            UI::EndContainer();
        }

        void BuildSettingsModal()
        {
            const bool narrow = UI::GetWindowSize().Width < UI::Sp(520);
            UI::Modal::Begin(S("settings_modal"), g->Settings, UI::Modal::Options{}
                .Width(UI::SizePixels(UI::Sp(512))).Size(narrow ? UI::ComponentSize::Small : UI::ComponentSize::Medium)
                .Gap(UI::Sp(narrow ? 8 : 12)));
            if (UI::Modal::AcceptsContent(g->Settings))
            {
                UI::BeginContainer(S("settings_header"), RowOptions());
                UI::Text(S("settings_title"), Label(S("Settings")), UI::TextOptions{}
                    .Width(UI::SizeFill()).FontSize(UI::Em(UI::Theme::Type::Title)).FontWeight(Renderer::FontWeight::SemiBold));
                const auto close = UI::Button::BuildIcon(S("settings_close"), IconId::Close, UI::Button::Options{}.Small().Ghost());
                UI::Tooltip::Build(S("settings_close_tip"), close, Label(S("Close settings")));
                if (close.Activated()) UI::Modal::Close(g->Settings);
                UI::EndContainer();
                BuildSettingsForm(narrow);
            }
            UI::Modal::End(g->Settings);
        }

        void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<ShellState>(permanentArena);
            g->Host.Toasts = UI::Toast::MakeState();
            g->Host.Navigate = NavigateTo;
            g->Search = UI::TextInput::MakeState(80);
            g->Groups = UI::Accordion::MakeState();
            for (u32 group = 1; group < LoopUI::ArrayCount(c_groups); ++group) UI::Accordion::SetExpanded(g->Groups, group, true);
            g->Examples = UI::Tabs::MakeState();
            g->Sidebar.Flyout = UI::Popover::MakeState();
            g->FindPage = UI::Input::RegisterAction(S("gallery.findPage"), UI::Input::ActionOptions{}
                .Label(S("Find a page")).Default(::Input::PrimaryChord(::Input::Keys::Character(u'k'))));
            g->Settings = UI::Modal::MakeState();

            const ::Image::LoadResult logo = ::Image::LoadFromMemory(g_loopui_gallery_icon_png, (u32)sizeof(g_loopui_gallery_icon_png));
            S_FAIL_IF(!logo.Succeeded(), S("Cannot decode the Gallery icon"));
            g->Logo = logo.Image;

            for (const DomainModule* mod : c_modules) mod->Initialize(permanentArena, &g->Host);
        }

        void Build()
        {
            const bool find = UI::Input::Use(g->FindPage);
            if (find) g->Sidebar.Show();
            const u16 bar = Studio::BarHeight(46);
            BuildAppBar(bar);
            const u16 rim = Studio::Rim();
            const u16 sidebarWidth = UI::Sp(c_sidebarWidth);
            const bool docked = g->Sidebar.Docked();
            const f32 reveal = UI::Animation::To(&g->SidebarReveal, docked ? 1.0f : 0.0f,
                g->Sidebar.Compact() ? 0.0f : UI::Motion::Expand, UI::Animation::Easing::SmoothStep);
            const u16 left = (u16)roundf(rim + (sidebarWidth - rim) * reveal);
            UI::BeginContainer(S("shell"), Studio::Frame().Row().Padding(UI::Padding(bar, rim, rim, left)));
            {
                if (docked || reveal > 0.0f)
                {
                    const i32 x = (i32)roundf((reveal - 1.0f) * sidebarWidth);
                    BuildSidebar(find, UI::ElementOptions{}.Position(UI::Position::Absolute)
                        .Inset(UI::Inset(bar, UI::InsetAuto, rim, x)).Width(UI::SizePixels(sidebarWidth)));
                }

                const Example& example = g->ActivePage->Items[g->ActiveTab];
                const bool overview = example.Id == PageId::Overview;
                const u16 pad = UI::Sp(UI::GetWindowSize().Width < UI::Sp(1000) ? 16 : 24);
                g->StackProperties = UI::GetWindowSize().Width < left + rim + 2 * pad + UI::Sp(480 + c_playgroundGap + c_propertiesWidth);
                auto& content = UI::BeginContainer(S("content_scroll"), Studio::Workspace(UI::Theme::ColorToken::Surface)
                    .Column().AlignItems(UI::AlignItems::Center).Padding(UI::Padding(pad)).Overflow(UI::Overflow::Auto));
                {
                    if (g->ResetScroll)
                    {
                        UI::ScrollTo(content.ID, {});
                        g->ResetScroll = false;
                    }
                    UI::BeginContainer(S("content_inner"), UI::ElementOptions{}
                                                               .Width(UI::SizeFill())
                                                               .Height(example.Id == PageId::Icons ? UI::SizeFill() : UI::SizeFit())
                                                               .MaxWidth(UI::SizePixels(UI::Sp(overview ? 1080 : 880)))
                                                               .Column()
                                                               .Gap(UI::Sp(UI::Theme::Spacing::XL)));
                    example.Module->BuildPage(example.Id);
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            for (const DomainModule* mod : c_modules)
                if (mod->BuildLayers) mod->BuildLayers();
            g->Sidebar.BuildFlyout(sidebarWidth, bar, rim, UI::Sheet::Side::Left, [&] {
                BuildSidebar(find, UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            });
            BuildSettingsModal();
            UI::Toast::Build(S("gal_toasts"), g->Host.Toasts);
        }

        void Shutdown()
        {
            for (const DomainModule* mod : c_modules)
                if (mod->Shutdown) mod->Shutdown();
            UI::Modal::ReleaseState(g->Settings);
            UI::Tabs::ReleaseState(g->Examples);
            UI::Accordion::ReleaseState(g->Groups);
            UI::Popover::ReleaseState(g->Sidebar.Flyout);
            UI::TextInput::ReleaseState(g->Search);
            UI::Toast::ReleaseState(g->Host.Toasts);
            ::Image::Release(&g->Logo);
        }
    }

    const SChar* PageName(PageId id)
    {
        u32 tab = 0;
        const Page& page = FindPage(id, tab);
        return page.Items[tab].Tab ? page.Items[tab].Tab : page.Title;
    }

    void StoryHeader(const SChar* subtitle)
    {
        const Page& page = *g->ActivePage;
        UI::BeginContainer(S("story_header"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(6)));
        UI::Text(S("title"), Label(page.Title), UI::TextOptions{}.FontSize(UI::Em(2)).FontWeight(Renderer::FontWeight::SemiBold));
        UI::Text(S("subtitle"), Label(subtitle), SecondaryText().Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap));
        UI::EndContainer();

        const u32 count = page.Count();
        if (count < 2) return;
        UI::Tabs::Item tabs[Page::MaxExamples] = {};
        for (u32 i = 0; i < count; ++i)
            tabs[i] = { .Label = Label(page.Items[i].Tab), .StableID = (u32)page.Items[i].Id, .Closable = false };
        auto options = UI::Tabs::Options{}.Height(UI::SizeFit()).ShowCoverStrip(false);
        options.Bar.Padding = UI::Padding(0);
        options.Tab.HorizontalMinWidth = UI::SizePixels(UI::Sp(count == 2 ? 144 : 120));
        options.Tab.HorizontalShrinkWidth = UI::SizePixels(UI::Sp(104));
        UI::Tabs::Begin(S("example_tabs"), g->Examples, options);
        const auto bar = UI::Tabs::BuildBar(g->Examples, tabs, count, (i32)g->ActiveTab);
        UI::Tabs::End(g->Examples);
        if (bar.ClickedIndex >= 0 && bar.ClickedIndex != (i32)g->ActiveTab) NavigateTo(page.Items[bar.ClickedIndex].Id);
    }

    void BeginStage(const SChar* id, u16 minHeight, bool centered)
    {
        auto opts = PanelOptions().BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Background))
            .MinHeight(UI::SizePixels(UI::Sp(minHeight))).Padding(UI::Padding(UI::Sp(24)));
        if (centered) opts.AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
        UI::BeginContainer(id, opts);
        Studio::Dots(12, 0.055f);
    }

    void BeginPlayground(const SChar* id, u16 minHeight)
    {
        auto layout = UI::ElementOptions{}.Width(UI::SizeFill()).Gap(UI::Sp(c_playgroundGap));
        if (g->StackProperties) layout.Column();
        else layout.Row().AlignItems(UI::AlignItems::Stretch);
        UI::BeginContainer(S("playground"), layout);
        BeginStage(id, minHeight);
    }

    void BeginProperties()
    {
        EndStage();
        const auto width = g->StackProperties ? UI::SizeFill() : UI::SizePixels(UI::Sp(c_propertiesWidth));
        BeginControls(PanelOptions().Width(width).FlexShrink(0).Padding(UI::Padding(UI::Sp(16))));
    }

    void EndPlayground()
    {
        EndControls();
        UI::EndContainer();
    }

    Host::Config CreateConfig()
    {
        Host::Config config = {};
        config.AppName = S("LoopUI Gallery");
        config.LogName = S("loopui-gallery");
        config.Automation = Host::AutomationMode::Attach;
        config.OnAutomationAction = OnAutomationAction;
#if defined(_WIN32)
        config.AppIconResource = S("LOOPUI_GALLERY_ICON");
#elif defined(__APPLE__)
        config.AppIconPng = g_loopui_gallery_icon_png;
        config.AppIconPngSize = (u32)sizeof(g_loopui_gallery_icon_png);
#endif
        config.Initialize = Initialize;
        config.Build = Build;
        config.Shutdown = Shutdown;
        return config;
    }
}
