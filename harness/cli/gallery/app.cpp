#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "loopui_gallery_icon.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        struct Page
        {
            PageId Id;
            const SChar* Name;
            const SChar* Group;
            const DomainModule& Module;
        };

        constexpr Page c_pages[(u32)PageId::Count] = {
            { PageId::Overview,        S("Overview"),           S("Start"),        OverviewModule },
            { PageId::ThemeStudio,     S("Theme Studio"),       S("Start"),        OverviewModule },
            { PageId::Automation,      S("Automation"),         S("Start"),        AutomationModule },

            { PageId::Text,            S("Text"),               S("Foundations"),  FoundationsModule },
            { PageId::Icons,           S("Icons"),              S("Foundations"),  FoundationsModule },

            { PageId::Button,          S("Button"),             S("Actions"),      ControlsModule },
            { PageId::SegmentedButton, S("Segmented Button"),   S("Actions"),      ControlsModule },
            { PageId::LinkHotKey,      S("Link & HotKey"),      S("Actions"),      ControlsModule },

            { PageId::Checkbox,        S("Checkbox"),           S("Selection"),    ControlsModule },
            { PageId::Switch,          S("Switch"),             S("Selection"),    ControlsModule },
            { PageId::RadioGroup,      S("Radio Group"),        S("Selection"),    ControlsModule },

            { PageId::TextInput,       S("Text Input"),         S("Inputs"),       InputsModule },
            { PageId::FormField,       S("Form Field"),         S("Inputs"),       InputsModule },
            { PageId::NumberField,     S("Number Field"),       S("Inputs"),       InputsModule },
            { PageId::Slider,          S("Slider"),             S("Inputs"),       InputsModule },
            { PageId::TextEditor,      S("Text Editor"),        S("Inputs"),       InputsModule },
            { PageId::TagInput,        S("Tag Input"),          S("Inputs"),       InputsModule },
            { PageId::FileDropZone,    S("File Drop Zone"),     S("Inputs"),       InputsModule },

            { PageId::ComboBox,        S("ComboBox"),           S("Pickers"),      PickersModule },
            { PageId::MultiSelect,     S("MultiSelect"),        S("Pickers"),      PickersModule },
            { PageId::TreeSelect,      S("TreeSelect"),         S("Pickers"),      PickersModule },
            { PageId::DateCalendar,    S("Date & Calendar"),    S("Pickers"),      PickersModule },
            { PageId::TimePicker,      S("Time Picker"),        S("Pickers"),      PickersModule },
            { PageId::ColorPicker,     S("Color Picker"),       S("Pickers"),      PickersModule },

            { PageId::Tabs,            S("Tabs"),               S("Layout & Nav"), LayoutModule },
            { PageId::SplitView,       S("SplitView"),          S("Layout & Nav"), LayoutModule },
            { PageId::Accordion,       S("Accordion"),          S("Layout & Nav"), LayoutModule },
            { PageId::Card,            S("Card"),               S("Layout & Nav"), LayoutModule },
            { PageId::Navigation,      S("Navigation"),         S("Layout & Nav"), LayoutModule },
            { PageId::ToolbarStatus,   S("Toolbar & Status"),   S("Layout & Nav"), LayoutModule },

            { PageId::ProgressSpinner, S("Progress & Spinner"), S("Feedback"),     FeedbackModule },
            { PageId::AlertBanner,     S("Alert & Banner"),     S("Feedback"),     FeedbackModule },
            { PageId::BadgeChip,       S("Badge & Chip"),       S("Feedback"),     FeedbackModule },
            { PageId::Avatar,          S("Avatar"),             S("Feedback"),     FeedbackModule },
            { PageId::EmptyState,      S("Empty State"),        S("Feedback"),     FeedbackModule },

            { PageId::Modal,           S("Modal"),              S("Overlays"),     OverlaysModule },
            { PageId::Sheet,           S("Sheet"),              S("Overlays"),     OverlaysModule },
            { PageId::PopoverTooltip,  S("Popover & Tooltip"),  S("Overlays"),     OverlaysModule },
            { PageId::Menus,           S("Menus"),              S("Overlays"),     OverlaysModule },
            { PageId::Toast,           S("Toast"),              S("Overlays"),     OverlaysModule },

            { PageId::ListView,        S("ListView"),           S("Collections"),  OverlaysModule },
            { PageId::TreeView,        S("TreeView"),           S("Collections"),  OverlaysModule },
            { PageId::TableView,       S("TableView"),          S("Collections"),  OverlaysModule },
            { PageId::Desktop,         S("Desktop"),            S("Platform"),     DesktopModule },

            { PageId::CustomShaders,   S("Custom shaders"),     S("Graphics"),     ShadersModule },
        };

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
            const Page* ActivePage = &c_pages[0];
            UI::Popover::State* StudioPopover = nullptr;
            Rect32 StudioAnchor = {};
        };

        ShellState* g = nullptr;

        void NavigateTo(PageId id)
        {
            for (const Page& page : c_pages)
            {
                if (page.Id != id) continue;
                g->ActivePage = &page;
                return;
            }
            S_FAIL(S("Unknown Gallery page"));
        }

        void BuildAppBar()
        {
            UI::AppBar::Begin(S("app_bar"), UI::AppBar::Options{}
                                              .JustifyContent(UI::JustifyContent::SpaceBetween)
                                              .ContentPadding(UI::Padding(0, UI::Sp(UI::Theme::Spacing::M)))
                                              .Border(UI::Border(0, 0, 1, 0))
                                              .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                UI::BeginContainer(S("brand"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    if (::Image::IsValid(g->Host.Logo))
                    {
                        const UI::Size sz = UI::SizePixels(UI::Sp(18));
                        UI::Image(S("app_logo"), g->Host.Logo, UI::ImageOptions{}.Width(sz).Height(sz).BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(4))));
                    }
                    UI::Text(S("title"), Label(S("LoopUI Gallery")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
                }
                UI::EndContainer();

                if (Host::GetAutomationState().Authorized &&
                    UI::Button::Build(S("stop_sharing"), Label(S("Stop sharing")), UI::Button::Options{}.Small().Outline()).Activated())
                    Host::RevokeAutomation();
                UI::AppBar::PlatformControls();
            }
            UI::AppBar::End();
        }

        void BuildSidebar()
        {
            UI::BeginContainer(S("sidebar"), UI::ElementOptions{}
                                                 .Width(UI::SizePixels(UI::Sp(224)))
                                                 .Height(UI::SizeFill())
                                                 .FlexShrink(0)
                                                 .Column()
                                                 .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                 .Border(UI::Border(0, 1, 0, 0))
                                                 .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                UI::BeginContainer(S("nav_list"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Height(UI::SizeFill())
                                                      .Column()
                                                      .Padding(UI::Padding(UI::Sp(8), UI::Sp(10)))
                                                      .Gap(UI::Sp(2))
                                                      .Overflow(UI::Overflow::Auto));
                {
                    const SChar* lastGroup = nullptr;
                    for (const Page& p : c_pages)
                    {
                        if (!lastGroup || SStr_Compare(lastGroup, p.Group) != 0)
                        {
                            if (lastGroup)
                            {
                                UI::BeginContainer(UI::KeyedID(S("grp_div"), (u32)p.Id),
                                    UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(4), UI::Sp(8), UI::Sp(2), UI::Sp(8))));
                                UI::Divider(S("d"));
                                UI::EndContainer();
                            }
                            lastGroup = p.Group;
                            UI::BeginContainer(UI::KeyedID(S("grp"), (u32)p.Id),
                                UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(2), UI::Sp(10), UI::Sp(2), UI::Sp(10))));
                            UI::Text(S("lbl"), Label(p.Group),
                                MutedText().FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::Medium));
                            UI::EndContainer();
                        }

                        const bool active = g->ActivePage == &p;
                        if (UI::Button::Build(UI::KeyedID(S("nav_item"), (u32)p.Id), Label(p.Name),
                                UI::Button::Options{}
                                    .Variant(active ? UI::Button::Variant::Secondary : UI::Button::Variant::Ghost)
                                    .Width(UI::SizeFill())
                                    .JustifyContent(UI::JustifyContent::Start))
                                .Activated())
                        {
                            g->ActivePage = &p;
                        }
                    }
                }
                UI::EndContainer();

                UI::Divider(S("nav_foot_div"));
                UI::BeginContainer(S("nav_foot"), RowOptions().Padding(UI::Padding(UI::Sp(6), UI::Sp(10), UI::Sp(6), UI::Sp(14))).Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    UI::Text(S("ver"), Label(S("LoopUI v" LOOPUI_GALLERY_VERSION)), MutedText().FontSize(UI::Em(UI::Theme::Type::Caption)));
                    UI::BeginContainer(S("f_sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
                    UI::EndContainer();

                    const bool isDark = UI::Settings::IsEffectiveThemeDark();
                    const UI::Button::Result themeBtn = UI::Button::BuildIcon(S("bar_theme"),
                        isDark ? UI::IconId::Brightness : UI::IconId::Contrast, UI::Button::Options{}.Ghost().Small());
                    UI::Tooltip::Build(S("bar_theme_tip"), themeBtn, Label(isDark ? S("Switch to Light theme") : S("Switch to Dark theme")), UI::Tooltip::Options{}.Top());
                    if (themeBtn.Activated())
                        UI::Settings::SetTheme(isDark ? UI::Theme::Light : UI::Theme::Dark);

                    const UI::Button::Result studioBtn = UI::Button::BuildIcon(S("bar_studio"), UI::IconId::Settings, UI::Button::Options{}.Ghost().Small());
                    g->StudioAnchor = UI::DropdownMenu::Params::FromResult(studioBtn).AnchorRect;
                    UI::Tooltip::Build(S("bar_studio_tip"), studioBtn, Label(S("Appearance & Density")), UI::Tooltip::Options{}.Top());
                    if (studioBtn.Activated()) UI::Popover::Toggle(g->StudioPopover);
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildStudioPopover()
        {
            UI::Popover::Begin(S("studio_popover"), g->StudioPopover, g->StudioAnchor,
                    UI::Popover::Options{}.Side(UI::Overlay::Anchor::Top).Width(UI::SizePixels(UI::Sp(336))));
            if (UI::Popover::AcceptsContent(g->StudioPopover)) BuildQuickAppearance();
            UI::Popover::End(g->StudioPopover);
        }

        void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<ShellState>(permanentArena);
            g->Host.Toasts = UI::Toast::MakeState();
            g->Host.Navigate = NavigateTo;
            g->StudioPopover = UI::Popover::MakeState();

            const ::Image::LoadResult logo = ::Image::LoadFromMemory(g_loopui_gallery_icon_png, (u32)sizeof(g_loopui_gallery_icon_png));
            if (logo.Succeeded()) g->Host.Logo = logo.Image;

            for (const DomainModule* mod : c_modules) mod->Initialize(permanentArena, &g->Host);
        }

        void Build()
        {
            BuildAppBar();

            UI::BeginContainer(S("shell"), UI::ElementOptions{}
                                               .Width(UI::SizeFill())
                                               .Height(UI::SizeFill())
                                               .Row()
                                               .Padding(UI::Padding(UI::AppBar::Height(), 0, 0, 0)));
            {
                BuildSidebar();

                const Page& page = *g->ActivePage;
                const u16 padX = UI::Sp(40);
                const u16 padY = UI::Sp(32);
                UI::BeginContainer(S("content_scroll"), UI::ElementOptions{}
                                                            .Width(UI::SizeFill())
                                                            .Height(UI::SizeFill())
                                                            .Column()
                                                            .AlignItems(UI::AlignItems::Center)
                                                            .Padding(UI::Padding(padY, padX, UI::Sp(48), padX))
                                                            .Overflow(UI::Overflow::Auto));
                {
                    UI::BeginContainer(S("content_inner"), UI::ElementOptions{}
                                                               .Width(UI::SizeFill())
                                                               .MaxWidth(UI::SizePixels(UI::Sp(880)))
                                                               .Column()
                                                               .Gap(UI::Sp(UI::Theme::Spacing::XL)));
                    page.Module.BuildPage(page.Id);
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            for (const DomainModule* mod : c_modules)
                if (mod->BuildLayers) mod->BuildLayers();
            BuildStudioPopover();
            UI::Toast::Build(S("gal_toasts"), g->Host.Toasts);
        }

        void Shutdown()
        {
            for (const DomainModule* mod : c_modules)
                if (mod->Shutdown) mod->Shutdown();
            UI::Popover::ReleaseState(g->StudioPopover);
            UI::Toast::ReleaseState(g->Host.Toasts);
            ::Image::Release(&g->Host.Logo);
        }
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
