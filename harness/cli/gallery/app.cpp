#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "harness/cli/studio.h"
#include "loopui_gallery_icon.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        constexpr u16 c_sidebarWidth = 224;
        constexpr u16 c_footerHeight = 44;

        struct Page
        {
            PageId Id;
            UI::IconId Icon;
            const SChar* Name;
            const SChar* Group;
            const DomainModule& Module;
        };

        using UI::IconId;
        constexpr Page c_pages[] = {
            { PageId::Overview,        IconId::Grid,            S("Overview"),           S("Start"),        OverviewModule },
            { PageId::ThemeStudio,     IconId::FontColor,       S("Theme Studio"),       S("Start"),        OverviewModule },
            { PageId::Automation,      IconId::Remote,          S("Automation"),         S("Start"),        AutomationModule },
            { PageId::Text,            IconId::Font,            S("Text"),               S("Foundations"),  FoundationsModule },
            { PageId::Icons,           IconId::Emoji,           S("Icons"),              S("Foundations"),  FoundationsModule },
            { PageId::Button,          IconId::TouchPointer,    S("Button"),             S("Actions"),      ControlsModule },
            { PageId::SegmentedButton, IconId::Library,         S("Segmented Button"),   S("Actions"),      ControlsModule },
            { PageId::LinkHotKey,      IconId::Link,            S("Link & HotKey"),      S("Actions"),      ControlsModule },
            { PageId::Checkbox,        IconId::Checkmark,       S("Checkbox"),           S("Selection"),    ControlsModule },
            { PageId::Switch,          IconId::Power,           S("Switch"),             S("Selection"),    ControlsModule },
            { PageId::RadioGroup,      IconId::Bullseye,        S("Radio Group"),        S("Selection"),    ControlsModule },
            { PageId::TextInput,       IconId::Edit,            S("Text Input"),         S("Inputs"),       InputsModule },
            { PageId::FormField,       IconId::Document,        S("Form Field"),         S("Inputs"),       InputsModule },
            { PageId::NumberField,     IconId::Calculator,      S("Number Field"),       S("Inputs"),       InputsModule },
            { PageId::Slider,          IconId::Ruler,           S("Slider"),             S("Inputs"),       InputsModule },
            { PageId::TextEditor,      IconId::Code,            S("Text Editor"),        S("Inputs"),       InputsModule },
            { PageId::TagInput,        IconId::Tag,             S("Tag Input"),          S("Inputs"),       InputsModule },
            { PageId::FileDropZone,    IconId::Upload,          S("File Drop Zone"),     S("Inputs"),       InputsModule },
            { PageId::ComboBox,        IconId::ChevronDown,     S("ComboBox"),           S("Pickers"),      PickersModule },
            { PageId::MultiSelect,     IconId::GroupList,       S("MultiSelect"),        S("Pickers"),      PickersModule },
            { PageId::TreeSelect,      IconId::FolderOpen,      S("TreeSelect"),         S("Pickers"),      PickersModule },
            { PageId::DateCalendar,    IconId::Calendar,        S("Date & Calendar"),    S("Pickers"),      PickersModule },
            { PageId::TimePicker,      IconId::Clock,           S("Time Picker"),        S("Pickers"),      PickersModule },
            { PageId::ColorPicker,     IconId::FontColor,       S("Color Picker"),       S("Pickers"),      PickersModule },
            { PageId::Tabs,            IconId::Library,         S("Tabs"),               S("Layout & Nav"), LayoutModule },
            { PageId::SplitView,       IconId::DockBottom,      S("SplitView"),          S("Layout & Nav"), LayoutModule },
            { PageId::Accordion,       IconId::ChevronDown,     S("Accordion"),          S("Layout & Nav"), LayoutModule },
            { PageId::Card,            IconId::Page,            S("Card"),               S("Layout & Nav"), LayoutModule },
            { PageId::Navigation,      IconId::Menu,            S("Navigation"),         S("Layout & Nav"), LayoutModule },
            { PageId::ToolbarStatus,   IconId::DockBottom,      S("Toolbar & Status"),   S("Layout & Nav"), LayoutModule },
            { PageId::ProgressSpinner, IconId::Sync,            S("Progress & Spinner"), S("Feedback"),     FeedbackModule },
            { PageId::AlertBanner,     IconId::Warning,         S("Alert & Banner"),     S("Feedback"),     FeedbackModule },
            { PageId::BadgeChip,       IconId::Label,           S("Badge & Chip"),       S("Feedback"),     FeedbackModule },
            { PageId::Avatar,          IconId::Contact,         S("Avatar"),             S("Feedback"),     FeedbackModule },
            { PageId::EmptyState,      IconId::Info,            S("Empty State"),        S("Feedback"),     FeedbackModule },
            { PageId::Modal,           IconId::OpenInNewWindow, S("Modal"),              S("Overlays"),     OverlaysModule },
            { PageId::Sheet,           IconId::NewWindow,       S("Sheet"),              S("Overlays"),     OverlaysModule },
            { PageId::PopoverTooltip,  IconId::Comment,         S("Popover & Tooltip"),  S("Overlays"),     OverlaysModule },
            { PageId::Menus,           IconId::Menu,            S("Menus"),              S("Overlays"),     OverlaysModule },
            { PageId::Toast,           IconId::Message,         S("Toast"),              S("Overlays"),     OverlaysModule },
            { PageId::ListView,        IconId::List,            S("ListView"),           S("Collections"),  OverlaysModule },
            { PageId::TreeView,        IconId::Network,         S("TreeView"),           S("Collections"),  OverlaysModule },
            { PageId::TableView,       IconId::Grid,            S("TableView"),          S("Collections"),  OverlaysModule },
            { PageId::Desktop,         IconId::Devices,         S("Desktop"),            S("Platform"),     DesktopModule },
            { PageId::CustomShaders,   IconId::Picture,         S("Custom shaders"),     S("Graphics"),     ShadersModule },
        };
        static_assert(sizeof(c_pages) / sizeof(Page) == (u32)PageId::Count);

        const DomainModule* const c_modules[] = {
            &OverviewModule,
            &FoundationsModule,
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
            UI::TextInput::State* Search = nullptr;
            UI::Input::ActionHandle FindPage = {};
            Studio::SidePanel Sidebar;
            UI::Animation::Float SidebarReveal = {};
            bool ResetScroll = false;
            UI::Modal::State* Settings = nullptr;
        };

        ShellState* g = nullptr;

        const Page& FindPage(PageId id)
        {
            for (const Page& page : c_pages)
                if (page.Id == id) return page;
            S_FAIL(S("Unknown Gallery page"));
        }

        void NavigateTo(PageId id)
        {
            if (UI::Popover::IsOpen(g->Sidebar.Flyout)) UI::Popover::Close(g->Sidebar.Flyout);
            g->ActivePage = &FindPage(id);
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
                    const auto extent = UI::SizePixels(UI::Button::IconExtent(IconId::DockBottom));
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
                    .Column().Padding(UI::Padding(UI::Sp(10), inset)).Gap(UI::Sp(2)).Overflow(UI::Overflow::Auto));
                {
                    if (search.Changed) UI::ScrollTo(nav.ID, {});
                    const Page* first = nullptr;
                    const SChar* lastGroup = S("Start");
                    for (const Page& p : c_pages)
                    {
                        if (!ContainsCI(p.Name, query) && !ContainsCI(p.Group, query)) continue;
                        if (!first) first = &p;
                        if (SStr_Compare(lastGroup, p.Group) != 0)
                        {
                            lastGroup = p.Group;
                            UI::Text(UI::KeyedID(S("grp"), (u32)p.Id), Label(p.Group), SecondaryText()
                                .FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::SemiBold)
                                .Margin(UI::Margin(UI::Sp(12), 0, UI::Sp(4), UI::Sp(10))));
                        }

                        const bool active = g->ActivePage == &p;
                        auto item = UI::Button::Options{}.Ghost().Width(UI::SizeFill()).JustifyContent(UI::JustifyContent::Start)
                            .Leading(UI::Button::Affix{}.Icon(p.Icon)).Gap(UI::Sp(10)).Selected(active);
                        if (active) item.BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Selection));
                        if (UI::Button::Build(UI::KeyedID(S("nav_item"), (u32)p.Id), Label(p.Name), item).Activated()) NavigateTo(p.Id);
                    }
                    if (!first) UI::Text(S("no_matches"), Label(S("No matching pages")), SecondaryText());
                    else if (search.Submitted) NavigateTo(first->Id);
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
                    // Slide the full-width pane offscreen without reflowing its labels.
                    const i32 x = (i32)roundf((reveal - 1.0f) * sidebarWidth);
                    BuildSidebar(find, UI::ElementOptions{}.Position(UI::Position::Absolute)
                        .Inset(UI::Inset(bar, UI::InsetAuto, rim, x)).Width(UI::SizePixels(sidebarWidth)));
                }

                const Page& page = *g->ActivePage;
                const bool overview = page.Id == PageId::Overview;
                const u16 pad = UI::Sp(UI::GetWindowSize().Width < UI::Sp(1000) ? 16 : 24);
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
                                                               .MaxWidth(UI::SizePixels(UI::Sp(overview ? 1080 : 880)))
                                                               .Column()
                                                               .Gap(UI::Sp(UI::Theme::Spacing::XL)));
                    if (!overview)
                    {
                        UI::BeginContainer(S("breadcrumb"), RowOptions());
                        if (UI::Button::Build(S("back_overview"), Label(S("Overview")),
                                UI::Button::Options{}.Ghost().Small().Leading(UI::Button::Affix{}.Icon(IconId::ArrowLeft))).Activated())
                            NavigateTo(PageId::Overview);
                        UI::EndContainer();
                    }
                    page.Module.BuildPage(page.Id);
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
            UI::Popover::ReleaseState(g->Sidebar.Flyout);
            UI::TextInput::ReleaseState(g->Search);
            UI::Toast::ReleaseState(g->Host.Toasts);
            ::Image::Release(&g->Logo);
        }
    }

    const SChar* PageName(PageId id) { return FindPage(id).Name; }

    void BeginStage(const SChar* id, u16 minHeight, bool centered)
    {
        auto opts = PanelOptions().BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Background))
            .MinHeight(UI::SizePixels(UI::Sp(minHeight))).Padding(UI::Padding(UI::Sp(24)));
        if (centered) opts.AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
        UI::BeginContainer(id, opts);
        Studio::Dots(12, 0.055f);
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
