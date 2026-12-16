#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"
#include "loopui_shaders/Grayscale.h"

namespace Harness::Cli::GalleryApp
{
    namespace Overview
    {
        struct State
        {
            GalleryHost* Host = nullptr;
            UI::ColorPicker::State* CustomAccentPicker = nullptr;
            Color CustomColor = Color(0x63, 0x66, 0xF1);
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
            g->CustomAccentPicker = UI::ColorPicker::MakeState();
        }

        void BuildOverview()
        {
            UI::BeginContainer(S("overview_hero"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .Column()
                                                       .AlignItems(UI::AlignItems::Center)
                                                       .Gap(UI::Sp(UI::Theme::Spacing::M))
                                                       .Padding(UI::Padding(UI::Sp(36), UI::Sp(24)))
                                                       .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                       .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                       .Border(UI::Border(1))
                                                       .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                if (::Image::IsValid(g->Host->Logo))
                {
                    const UI::Size sz = UI::SizePixels(UI::Sp(56));
                    UI::Image(S("hero_logo"), g->Host->Logo, UI::ImageOptions{}.Width(sz).Height(sz).BorderRadius(UI::BorderRadius(UI::Sp(14))));
                }
                UI::Text(S("hero_title"), Label(S("LoopUI Gallery")),
                    UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Title)).FontWeight(Renderer::FontWeight::SemiBold));
                UI::Text(S("hero_sub"),
                    Label(S("Explore every native component one at a time and tune global appearance live.")),
                    SecondaryText().TextAlign(Renderer::TextAlign::TopCenter));

                if (UI::Button::Build(S("hero_studio"), Label(S("Theme Studio")),
                        UI::Button::Options{}.Primary().Margin(UI::Margin(UI::Sp(4), 0, 0, 0)))
                        .Activated())
                    g->Host->Navigate(PageId::ThemeStudio);
            }
            UI::EndContainer();

            UI::BeginContainer(S("featured_sec"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            SectionLabel(S("feat_lbl"), S("FEATURED COMPONENTS"));

            struct Highlight
            {
                PageId Id;
                UI::IconId Icon;
                const SChar* Title;
                const SChar* Desc;
            };
            const Highlight items[] = {
                { PageId::Button,       UI::IconId::TouchPointer,    S("Button"),          S("Variants, icons, loading & states") },
                { PageId::TextEditor,   UI::IconId::Code,            S("Text Editor"),     S("Code editing with find & replace") },
                { PageId::DateCalendar, UI::IconId::Calendar,        S("Date & Calendar"), S("Inline month grid & range picker") },
                { PageId::Tabs,         UI::IconId::Library,         S("Tabs"),            S("Document strip & collapsible rail") },
                { PageId::Modal,        UI::IconId::OpenInNewWindow, S("Modal"),           S("Scrim dialogs & nested confirms") },
                { PageId::TableView,    UI::IconId::List,            S("TableView"),       S("Sortable virtualized data tables") },
            };

            UI::BeginGrid(S("featured_grid"), UI::GridOptions{}.Columns(3).Gap(UI::Sp(UI::Theme::Spacing::M)).Width(UI::SizeFill()));
            for (u32 i = 0; i < 6; i++)
            {
                UI::Card::Begin(UI::KeyedID(S("feat_card"), i), UI::Card::Options{}.Clickable().Width(UI::SizeFill()));
                UI::BeginContainer(S("top"), RowOptions().Gap(UI::Sp(UI::Theme::Spacing::S)));
                UI::Icon(S("ic"), items[i].Icon, UI::IconOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent)));
                UI::Text(S("t"), Label(items[i].Title), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
                UI::EndContainer();
                UI::Text(S("d"), Label(items[i].Desc), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
                if (UI::Card::End().Activated()) g->Host->Navigate(items[i].Id);
            }
            UI::EndGrid();
            UI::EndContainer();

            if (::Image::IsValid(g->Host->Logo))
            {
                SectionLabel(S("effects_lbl"), S("IMAGE TRANSFORMS AND SHADERS"));
                UI::BeginContainer(S("effects"), WrapRowOptions());
                const auto side = UI::SizePixels(UI::Sp(56));
                UI::Image(S("mirrored"), g->Host->Logo, UI::ImageOptions{}.Width(side).Height(side).Transform(Matrix3x2::Scale(-1, 1)));
                UI::Image(S("skewed"), g->Host->Logo, UI::ImageOptions{}.Width(side).Height(side).Transform({ 0.75f, 0, -0.25f, 1 }));
                UI::Image(S("rotated_gray"), g->Host->Logo, UI::ImageOptions{}.Width(side).Height(side)
                    .Transform(Matrix3x2::Scale(0.75f, 0.75f) * Matrix3x2::Rotation(LoopUI::PI / 6))
                    .Shader(ImageShaders::Grayscale, { 1 }));
                UI::EndContainer();
            }
        }

        void BuildThemeStudio()
        {
            StoryHeader(S("START"), S("Theme Studio"),
                S("Adjust appearance, accent, density, motion, and surfaces live across the entire gallery."));

            UI::BeginContainer(S("studio_card"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Column()
                                                     .Gap(UI::Sp(UI::Theme::Spacing::L))
                                                     .Padding(UI::Padding(UI::Sp(24)))
                                                     .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                     .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                     .Border(UI::Border(1))
                                                     .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                UI::BeginGrid(S("studio_top"), UI::GridOptions{}.Columns(3).Gap(UI::Sp(UI::Theme::Spacing::L)).Width(UI::SizeFill()));
                {
                    UI::BeginContainer(S("col_theme"), UI::ElementOptions{}.Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                    SectionLabel(S("lbl"), S("APPEARANCE"));
                    const SChar* themes[] = { S("System"), S("Dark"), S("Light") };
                    const i32 curTheme = (i32)UI::Settings::GetSelectedThemeOptionIndex();
                    const i32 picked = Segmented(S("seg_theme"), themes, curTheme);
                    if (picked >= 0) UI::Settings::SetTheme(UI::Settings::GetThemeOptionId(picked));
                    UI::EndContainer();

                    UI::BeginContainer(S("col_size"), UI::ElementOptions{}.Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                    SectionLabel(S("lbl"), S("DENSITY"));
                    const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                    const i32 pickedSize = Segmented(S("seg_size"), sizes, (i32)UI::Settings::GetDefaultComponentSize());
                    if (pickedSize >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)pickedSize);
                    UI::EndContainer();

                    UI::BeginContainer(S("col_motion"), UI::ElementOptions{}.Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                    SectionLabel(S("lbl"), S("MOTION"));
                    const SChar* motions[] = { S("System"), S("Full"), S("Reduced") };
                    const i32 pickedMotion = Segmented(S("seg_motion"), motions, (i32)UI::Settings::GetMotionPreference());
                    if (pickedMotion >= 0) UI::Settings::SetMotionPreference((UI::Settings::MotionPreference)pickedMotion);
                    UI::EndContainer();
                }
                UI::EndGrid();

                UI::Divider(S("studio_div_1"));

                UI::BeginContainer(S("acc_sec"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                SectionLabel(S("acc_lbl"), S("ACCENT COLOR"));
                UI::BeginContainer(S("acc_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    const bool hasCustom = UI::Settings::GetCustomAccent().Set != 0;
                    const UI::Theme::Accent current = UI::Settings::GetAccent();
                    for (u32 i = 0; i < (u32)UI::Theme::Accent::Count; i++)
                    {
                        const auto accent = (UI::Theme::Accent)i;
                        const UI::Theme::AccentSwatch sw = UI::Theme::GetAccentSwatch(accent);
                        const bool selected = !hasCustom && current == accent;
                        UI::Button::Begin(UI::KeyedID(S("swatch"), i),
                            UI::Button::Options{}
                                .Small()
                                .Variant(selected ? UI::Button::Variant::Secondary : UI::Button::Variant::Outline)
                                .Toggled(selected));
                        {
                            const UI::Size dot = UI::SizePixels(UI::Sp(12));
                            UI::BeginContainer(S("dot"), UI::ElementOptions{}
                                                             .Width(dot)
                                                             .Height(dot)
                                                             .BackgroundColor(sw.Fill)
                                                             .BorderRadius(UI::BorderRadius(UI::Sp(6)))
                                                             .Border(UI::Border(1))
                                                             .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)));
                            UI::EndContainer();
                            UI::Text(S("nm"), Label(UI::Theme::AccentName(accent)));
                        }
                        if (UI::Button::End().Activated()) UI::Settings::SetAccent(accent);
                    }

                    if (UI::ColorPicker::Build(S("custom_accent"), g->CustomAccentPicker, &g->CustomColor,
                            UI::ColorPicker::Options{}.SwatchOnly()).Changed)
                        UI::Settings::SetCustomAccent(g->CustomColor);
                }
                UI::EndContainer();
                UI::EndContainer();

                UI::Divider(S("studio_div_2"));

                UI::BeginContainer(S("surf_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    if (UI::Toggle::Build(S("tog_corners"), UI::Settings::IsRoundedCornersEnabled(), Label(S("Rounded corners"))).Toggled)
                        UI::Settings::SetRoundedCornersEnabled(!UI::Settings::IsRoundedCornersEnabled());
                    if (UI::Toggle::Build(S("tog_shadows"), UI::Settings::IsShadowsEnabled(), Label(S("Shadows"))).Toggled)
                        UI::Settings::SetShadowsEnabled(!UI::Settings::IsShadowsEnabled());
                    if (UI::Toggle::Build(S("tog_frost"), UI::Settings::IsFrostedLayersEnabled(), Label(S("Frosted overlays"))).Toggled)
                        UI::Settings::SetFrostedLayersEnabled(!UI::Settings::IsFrostedLayersEnabled());
                    if (UI::Button::Build(S("btn_reset_theme"), Label(S("Reset")), UI::Button::Options{}.Small().Ghost()).Activated())
                    {
                        UI::Settings::SetTheme(UI::Theme::System);
                        UI::Settings::SetAccent(UI::Theme::Accent::Neutral);
                        UI::Settings::SetDefaultComponentSize(UI::ComponentSize::Medium);
                        UI::Settings::SetMotionPreference(UI::Settings::MotionPreference::System);
                        UI::Settings::SetRoundedCornersEnabled(true);
                        UI::Settings::SetShadowsEnabled(true);
                        UI::Settings::SetFrostedLayersEnabled(false);
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            UI::BeginContainer(S("tokens_sec"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            SectionLabel(S("tok_lbl"), S("SEMANTIC COLOR TOKENS"));
            struct RoleInfo { const SChar* Name; UI::Theme::ColorToken Token; };
            const RoleInfo roles[] = {
                { S("Background"), UI::Theme::ColorToken::Background },
                { S("Surface"),    UI::Theme::ColorToken::Surface },
                { S("Raised"),     UI::Theme::ColorToken::SurfaceRaised },
                { S("Accent"),     UI::Theme::ColorToken::Accent },
                { S("Border"),     UI::Theme::ColorToken::Border },
                { S("Success"),    UI::Theme::ColorToken::Success },
                { S("Warning"),    UI::Theme::ColorToken::Warning },
                { S("Danger"),     UI::Theme::ColorToken::Danger },
            };
            UI::BeginGrid(S("tok_grid"), UI::GridOptions{}.Columns(4).Gap(UI::Sp(UI::Theme::Spacing::S)).Width(UI::SizeFill()));
            for (u32 i = 0; i < 8; i++)
            {
                UI::BeginContainer(UI::KeyedID(S("tok"), i), UI::ElementOptions{}
                                                                 .Width(UI::SizeFill())
                                                                 .Row()
                                                                 .AlignItems(UI::AlignItems::Center)
                                                                 .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                                 .Padding(UI::Padding(UI::Sp(10)))
                                                                 .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                                 .BorderRadius(UI::BorderRadius(UI::Theme::ControlRadius()))
                                                                 .Border(UI::Border(1))
                                                                 .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
                const UI::Size chip = UI::SizePixels(UI::Sp(18));
                UI::BeginContainer(S("sw"), UI::ElementOptions{}
                                                .Width(chip)
                                                .Height(chip)
                                                .BackgroundColor(UI::Theme::GetColor(roles[i].Token))
                                                .BorderRadius(UI::BorderRadius(UI::Sp(4)))
                                                .Border(UI::Border(1))
                                                .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)));
                UI::EndContainer();
                UI::Text(S("n"), Label(roles[i].Name), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Small)));
                UI::EndContainer();
            }
            UI::EndGrid();
            UI::EndContainer();
        }

        void BuildPage(PageId page)
        {
            if (page == PageId::ThemeStudio) BuildThemeStudio();
            else BuildOverview();
        }

        void Shutdown()
        {
            UI::ColorPicker::ReleaseState(g->CustomAccentPicker);
        }
    }

    const DomainModule OverviewModule = {
        .Initialize = Overview::Initialize,
        .BuildPage = Overview::BuildPage,
        .Shutdown = Overview::Shutdown,
    };
}
