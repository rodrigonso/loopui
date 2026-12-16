#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "loopui_gallery_icon.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        const PageMeta c_pages[(u32)PageId::Count] = {
            { PageId::Overview,        S("Overview"),          S("Start")        },
            { PageId::ThemeStudio,     S("Theme Studio"),      S("Start")        },

            { PageId::Text,            S("Text"),              S("Foundations")  },
            { PageId::Icons,           S("Icons"),             S("Foundations")  },

            { PageId::Button,          S("Button"),            S("Actions")      },
            { PageId::SegmentedButton, S("Segmented Button"),  S("Actions")      },
            { PageId::LinkHotKey,      S("Link & HotKey"),     S("Actions")      },

            { PageId::Checkbox,        S("Checkbox"),          S("Selection")    },
            { PageId::Switch,          S("Switch"),            S("Selection")    },
            { PageId::RadioGroup,      S("Radio Group"),       S("Selection")    },

            { PageId::TextInput,       S("Text Input"),        S("Inputs")       },
            { PageId::FormField,       S("Form Field"),        S("Inputs")       },
            { PageId::NumberField,     S("Number Field"),      S("Inputs")       },
            { PageId::Slider,          S("Slider"),            S("Inputs")       },
            { PageId::TextEditor,      S("Text Editor"),       S("Inputs")       },
            { PageId::TagInput,        S("Tag Input"),         S("Inputs")       },
            { PageId::FileDropZone,    S("File Drop Zone"),    S("Inputs")       },

            { PageId::ComboBox,        S("ComboBox"),          S("Pickers")      },
            { PageId::MultiSelect,     S("MultiSelect"),       S("Pickers")      },
            { PageId::TreeSelect,      S("TreeSelect"),        S("Pickers")      },
            { PageId::DateCalendar,    S("Date & Calendar"),   S("Pickers")      },
            { PageId::TimePicker,      S("Time Picker"),       S("Pickers")      },
            { PageId::ColorPicker,     S("Color Picker"),      S("Pickers")      },

            { PageId::Tabs,            S("Tabs"),              S("Layout & Nav") },
            { PageId::SplitView,       S("SplitView"),         S("Layout & Nav") },
            { PageId::Accordion,       S("Accordion"),         S("Layout & Nav") },
            { PageId::Card,            S("Card"),              S("Layout & Nav") },
            { PageId::Navigation,      S("Navigation"),        S("Layout & Nav") },
            { PageId::ToolbarStatus,   S("Toolbar & Status"),  S("Layout & Nav") },

            { PageId::ProgressSpinner, S("Progress & Spinner"), S("Feedback")    },
            { PageId::AlertBanner,     S("Alert & Banner"),    S("Feedback")     },
            { PageId::BadgeChip,       S("Badge & Chip"),      S("Feedback")     },
            { PageId::Avatar,          S("Avatar"),            S("Feedback")     },
            { PageId::EmptyState,      S("Empty State"),       S("Feedback")     },

            { PageId::Modal,           S("Modal"),             S("Overlays")     },
            { PageId::Sheet,           S("Sheet"),             S("Overlays")     },
            { PageId::PopoverTooltip,  S("Popover & Tooltip"), S("Overlays")     },
            { PageId::Menus,           S("Menus"),             S("Overlays")     },
            { PageId::Toast,           S("Toast"),             S("Overlays")     },

            { PageId::ListView,        S("ListView"),          S("Collections")  },
            { PageId::TreeView,        S("TreeView"),          S("Collections")  },
            { PageId::TableView,       S("TableView"),         S("Collections")  },
            { PageId::Desktop,         S("Desktop"),           S("Platform")    },

            { PageId::CustomShaders,   S("Custom shaders"),    S("Graphics")    },
        };

        const DomainModule* ModuleFor(PageId page)
        {
            switch (page)
            {
                case PageId::Overview:
                case PageId::ThemeStudio:
                    return &OverviewModule;
                case PageId::Text:
                case PageId::Icons:
                    return &FoundationsModule;
                case PageId::Button:
                case PageId::SegmentedButton:
                case PageId::LinkHotKey:
                case PageId::Checkbox:
                case PageId::Switch:
                case PageId::RadioGroup:
                    return &ControlsModule;
                case PageId::TextInput:
                case PageId::FormField:
                case PageId::NumberField:
                case PageId::Slider:
                case PageId::TextEditor:
                case PageId::TagInput:
                case PageId::FileDropZone:
                    return &InputsModule;
                case PageId::ComboBox:
                case PageId::MultiSelect:
                case PageId::TreeSelect:
                case PageId::DateCalendar:
                case PageId::TimePicker:
                case PageId::ColorPicker:
                    return &PickersModule;
                case PageId::Tabs:
                case PageId::SplitView:
                case PageId::Accordion:
                case PageId::Card:
                case PageId::Navigation:
                case PageId::ToolbarStatus:
                    return &LayoutModule;
                case PageId::ProgressSpinner:
                case PageId::AlertBanner:
                case PageId::BadgeChip:
                case PageId::Avatar:
                case PageId::EmptyState:
                    return &FeedbackModule;
                case PageId::Modal:
                case PageId::Sheet:
                case PageId::PopoverTooltip:
                case PageId::Menus:
                case PageId::Toast:
                case PageId::ListView:
                case PageId::TreeView:
                case PageId::TableView:
                    return &OverlaysModule;
                case PageId::Desktop: return &DesktopModule;
                case PageId::CustomShaders: return &ShadersModule;
                case PageId::Count:
                    break;
            }
            return &OverviewModule;
        }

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
        };

        struct ShellState
        {
            GalleryHost Host = {};
            PageId ActivePage = PageId::Overview;
            UI::Popover::State* StudioPopover = nullptr;
            Rect32 StudioAnchor = {};
        };

        ShellState* g = nullptr;

        void NavigateTo(PageId page)
        {
            if ((u32)page < (u32)PageId::Count) g->ActivePage = page;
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
                        UI::Image(S("app_logo"), g->Host.Logo, UI::ImageOptions{}.Width(sz).Height(sz).BorderRadius(UI::BorderRadius(UI::Sp(4))));
                    }
                    UI::Text(S("title"), Label(S("LoopUI Gallery")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
                }
                UI::EndContainer();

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
                    for (u32 i = 0; i < (u32)PageId::Count; i++)
                    {
                        const PageMeta& p = c_pages[i];
                        if (!lastGroup || SStr_Compare(lastGroup, p.Group) != 0)
                        {
                            lastGroup = p.Group;
                            if (i > 0)
                            {
                                UI::BeginContainer(UI::KeyedID(S("grp_div"), i),
                                    UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(4), UI::Sp(8), UI::Sp(2), UI::Sp(8))));
                                UI::Divider(S("d"));
                                UI::EndContainer();
                            }
                            UI::BeginContainer(UI::KeyedID(S("grp"), i),
                                UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(2), UI::Sp(10), UI::Sp(2), UI::Sp(10))));
                            UI::Text(S("lbl"), Label(p.Group),
                                MutedText().FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::Medium));
                            UI::EndContainer();
                        }

                        const bool active = g->ActivePage == p.Id;
                        if (UI::Button::Build(UI::KeyedID(S("nav_item"), i), Label(p.Name),
                                UI::Button::Options{}
                                    .Variant(active ? UI::Button::Variant::Secondary : UI::Button::Variant::Ghost)
                                    .Width(UI::SizeFill())
                                    .JustifyContent(UI::JustifyContent::Start))
                                .Activated())
                        {
                            g->ActivePage = p.Id;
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
                    UI::Popover::Options{}.Side(UI::Overlay::Anchor::Top).Width(UI::SizePixels(UI::Sp(280))));
            if (UI::Popover::AcceptsContent(g->StudioPopover))
            {
                UI::Text(S("sp_title"), Label(S("Quick Appearance")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold));

                const SChar* themes[] = { S("System"), S("Dark"), S("Light") };
                const i32 curTheme = (i32)UI::Settings::GetSelectedThemeOptionIndex();
                const i32 pt = Segmented(S("sp_theme"), themes, curTheme);
                if (pt >= 0) UI::Settings::SetTheme(UI::Settings::GetThemeOptionId(pt));

                const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                const i32 ps = Segmented(S("sp_size"), sizes, (i32)UI::Settings::GetDefaultComponentSize());
                if (ps >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)ps);

                SectionLabel(S("sp_acc_lbl"), S("ACCENT"));
                UI::BeginContainer(S("sp_accents"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    const bool hasCustom = UI::Settings::GetCustomAccent().Set != 0;
                    const UI::Theme::Accent current = UI::Settings::GetAccent();
                    for (u32 i = 0; i < (u32)UI::Theme::Accent::Count; i++)
                    {
                        const auto accent = (UI::Theme::Accent)i;
                        const UI::Theme::AccentSwatch sw = UI::Theme::GetAccentSwatch(accent);
                        const bool sel = !hasCustom && current == accent;
                        UI::Button::Begin(UI::KeyedID(S("sp_sw"), i),
                            UI::Button::Options{}
                                .Small()
                                .Variant(sel ? UI::Button::Variant::Secondary : UI::Button::Variant::Ghost)
                                .Toggled(sel)
                                .Padding(UI::Padding(UI::Sp(4))));
                        {
                            const UI::Size dot = UI::SizePixels(UI::Sp(14));
                            UI::BeginContainer(S("d"), UI::ElementOptions{}
                                                           .Width(dot)
                                                           .Height(dot)
                                                           .BackgroundColor(sw.Fill)
                                                           .BorderRadius(UI::BorderRadius(UI::Sp(7)))
                                                           .Border(UI::Border(1))
                                                           .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)));
                            UI::EndContainer();
                        }
                        if (UI::Button::End().Activated()) UI::Settings::SetAccent(accent);
                    }
                }
                UI::EndContainer();

                UI::Divider(S("sp_div"));
                if (UI::Toggle::Build(S("sp_frost"), UI::Settings::IsFrostedLayersEnabled(), Label(S("Frosted overlays"))).Toggled)
                    UI::Settings::SetFrostedLayersEnabled(!UI::Settings::IsFrostedLayersEnabled());
                if (UI::Toggle::Build(S("sp_corners"), UI::Settings::IsRoundedCornersEnabled(), Label(S("Rounded corners"))).Toggled)
                    UI::Settings::SetRoundedCornersEnabled(!UI::Settings::IsRoundedCornersEnabled());
                if (UI::Toggle::Build(S("sp_shadows"), UI::Settings::IsShadowsEnabled(), Label(S("Shadows"))).Toggled)
                    UI::Settings::SetShadowsEnabled(!UI::Settings::IsShadowsEnabled());
            }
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

                const DomainModule* mod = ModuleFor(g->ActivePage);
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
                    mod->BuildPage(g->ActivePage);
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
