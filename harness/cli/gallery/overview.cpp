#include "harness/cli/gallery/state.h"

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
            UI::BeginContainer(S("overview_hero"), PanelOptions().AlignItems(UI::AlignItems::Center)
                .Padding(UI::Padding(UI::Sp(36), UI::Sp(24))));
            {
                if (::Image::IsValid(g->Host->Logo))
                {
                    const UI::Size sz = UI::SizePixels(UI::Sp(56));
                    UI::Image(S("hero_logo"), g->Host->Logo, UI::ImageOptions{}.Width(sz).Height(sz).BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(14))));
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
        }

        void ColorChip(const SChar* id, Color color, u16 size, u16 radius)
        {
            const auto side = UI::SizePixels(UI::Sp(size));
            UI::MakeElement(id, UI::ElementOptions{}.Width(side).Height(side).BackgroundColor(color)
                .BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(radius))).Border(UI::Border(1))
                .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)));
        }

        void ThemePicker(const SChar* id)
        {
            const SChar* themes[] = { S("System"), S("Dark"), S("Light") };
            const i32 picked = Segmented(id, themes, (i32)UI::Settings::GetSelectedThemeOptionIndex());
            if (picked >= 0) UI::Settings::SetTheme(UI::Settings::GetThemeOptionId(picked));
        }

        void SizePicker(const SChar* id)
        {
            const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
            const i32 picked = Segmented(id, sizes, (i32)UI::Settings::GetDefaultComponentSize());
            if (picked >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)picked);
        }

        void BackdropPicker(const SChar* id)
        {
            constexpr const SChar* choices[] = { S("Solid"), S("Subtle"), S("Layered"), S("Frosted") };
            const i32 picked = Segmented(id, choices, (i32)UI::Settings::GetWindowBackdrop());
            if (picked >= 0) UI::Settings::SetWindowBackdrop((UI::WindowBackdrop)picked);
        }

        void AccentSwatches(bool compact)
        {
            const bool custom = UI::Settings::GetCustomAccent().Set != 0;
            const auto current = UI::Settings::GetAccent();
            const auto variant = compact ? UI::Button::Variant::Ghost : UI::Button::Variant::Outline;
            for (u32 i = 0; i < (u32)UI::Theme::Accent::Count; ++i)
            {
                const auto accent = (UI::Theme::Accent)i;
                const bool selected = !custom && current == accent;
                auto options = UI::Button::Options{}.Small().Toggled(selected);
                if (!selected) options.Variant(variant);
                if (compact) options.Padding(UI::Padding(UI::Sp(4)));
                UI::Button::Begin(UI::KeyedID(compact ? S("sp_sw") : S("swatch"), i), options);
                const u16 radius = compact ? 7 : 6;
                ColorChip(compact ? S("d") : S("dot"), UI::Theme::GetAccentSwatch(accent).Fill, 2 * radius, radius);
                if (!compact) UI::Text(S("nm"), Label(UI::Theme::AccentName(accent)));
                if (UI::Button::End().Activated()) UI::Settings::SetAccent(accent);
            }
        }

        void SurfaceControls(const SChar* appearanceId, const SChar* cornersId, const SChar* shadowsId)
        {
            const SChar* choices[] = { S("Solid"), S("Frost"), S("Liquid Glass") };
            const i32 picked = Segmented(appearanceId, choices, (i32)UI::Settings::GetSurfaceAppearance());
            if (picked >= 0) UI::Settings::SetSurfaceAppearance((UI::SurfaceAppearance)picked);
            const bool corners = UI::Settings::IsRoundedCornersEnabled();
            const bool shadows = UI::Settings::IsShadowsEnabled();
            if (UI::Toggle::Build(cornersId, corners, Label(S("Rounded corners"))).Toggled)
                UI::Settings::SetRoundedCornersEnabled(!corners);
            if (UI::Toggle::Build(shadowsId, shadows, Label(S("Shadows"))).Toggled)
                UI::Settings::SetShadowsEnabled(!shadows);
        }

        void RoundnessSlider(const SChar* id)
        {
            UI::BeginContainer(S("radius_row"), RowOptions().MaxWidth(UI::SizePixels(UI::Sp(320))));
            UI::Text(S("label"), Label(S("Roundness (%)")), SecondaryText());
            const auto slider = UI::Slider::Build(id, (f32)UI::Settings::GetRoundnessPercent(), UI::Slider::Options{}.Width(UI::SizeFill())
                .Range(0, UI::Settings::MaxRoundnessPercent).Step(10).ShowValue().Decimals(0).Disabled(!UI::Settings::IsRoundedCornersEnabled()));
            if (slider.Changed) UI::Settings::SetRoundnessPercent((u32)slider.Value);
            UI::EndContainer();
        }

        namespace RoundnessPresets
        {
            struct Options : UI::OptionsBase<Options, UI::OptionCap::Box | UI::OptionCap::Surface | UI::OptionCap::Size> {};

            struct Result : UI::ElementResult
            {
                static constexpr const SChar* TypeName = S("roundnessPresets");
                Opt<u32> Picked;
            };

            Result Build(const SChar* id, u32 percent, const Options& options = {})
            {
                auto panel = options.WithDefaults(UI::Chrome::Panel(options._Size).Row().Width(UI::SizeFit()).Gap(0));
                const auto region = UI::Chrome::InsetRegion(panel);
                const auto height = UI::ControlMinHeight(panel._Size);
                const u16 radius = region.RowRadius(height.Value);
                const auto padding = UI::Chrome::RowPadding(radius, height.Value);
                UI::BeginContainer<Result>(id, panel.Padding(region.Insets));
                Opt<u32> picked;
                auto preset = [&](const SChar* key, const SChar* label, u32 value) {
                    const auto button = UI::Button::Build(key, Label(label), UI::Button::Options{}.Ghost().Toggled(percent == value)
                        .Height(height).Padding(padding).Border(0).BorderRadius(radius));
                    if (button.Activated()) picked = value;
                };
                preset(S("square"), S("Square"), 0);
                preset(S("default"), S("Default"), 100);
                preset(S("max"), S("Max"), UI::Settings::MaxRoundnessPercent);
                auto result = UI::MakeResult<Result>(UI::EndContainer());
                result.Picked = picked;
                return result;
            }
        }

        void BuildThemeStudio()
        {
            StoryHeader(S("START"), S("Theme Studio"),
                S("Adjust appearance, accent, density, motion, and surfaces live across the entire gallery."));

            UI::BeginContainer(S("studio_settings"), PanelOptions().Gap(UI::Sp(UI::Theme::Spacing::L)).Padding(UI::Padding(UI::Sp(24))));
            {
                UI::BeginGrid(S("studio_top"), UI::GridOptions{}.MinColWidth(UI::Sp(220)).Gap(UI::Sp(UI::Theme::Spacing::L)).Width(UI::SizeFill()));
                {
                    UI::BeginContainer(S("col_theme"), UI::ElementOptions{}.Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                    SectionLabel(S("lbl"), S("APPEARANCE"));
                    ThemePicker(S("seg_theme"));
                    UI::EndContainer();

                    UI::BeginContainer(S("col_size"), UI::ElementOptions{}.Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                    SectionLabel(S("lbl"), S("DENSITY"));
                    SizePicker(S("seg_size"));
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
                    AccentSwatches(false);
                    if (UI::ColorPicker::Build(S("custom_accent"), g->CustomAccentPicker, &g->CustomColor,
                            UI::ColorPicker::Options{}.SwatchOnly()).Changed)
                        UI::Settings::SetCustomAccent(g->CustomColor);
                }
                UI::EndContainer();
                UI::EndContainer();

                UI::BeginContainer(S("backdrop_row"), WrapRowOptions());
                SectionLabel(S("backdrop_lbl"), S("WINDOW BACKDROP"));
                BackdropPicker(S("seg_backdrop"));
                const auto backdrop = UI::Settings::GetWindowBackdrop();
                if (backdrop != UI::WindowBackdrop::Solid && UI::Button::Build(S("reset_backdrop"), Label(S("Reset backdrop")),
                        UI::Button::Options{}.Small().Ghost()).Activated())
                    UI::Effects::SetWindowBackdropPreset(backdrop, {});
                UI::EndContainer();
                if (backdrop != UI::WindowBackdrop::Solid) BuildBackdropControls(backdrop);
            }
            UI::EndContainer();

            UI::BeginContainer(S("surface_playground"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::Text(S("surface_lbl"), Label(S("Surface Playground")), UI::TextOptions{}
                    .FontSize(UI::Em(UI::Theme::Type::Large)).FontWeight(Renderer::FontWeight::SemiBold));
                UI::BeginContainer(S("surf_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    SurfaceControls(S("seg_surface"), S("tog_corners"), S("tog_shadows"));
                    if (UI::Button::Build(S("btn_reset_theme"), Label(S("Reset all")), UI::Button::Options{}.Small().Ghost()).Activated())
                    {
                        constexpr UI::WindowBackdrop materials[] = {
                            UI::WindowBackdrop::Subtle, UI::WindowBackdrop::Layered, UI::WindowBackdrop::Frosted
                        };
                        for (auto material : materials)
                            UI::Effects::SetWindowBackdropPreset(material, {});
                        UI::Effects::SetFrostPreset({});
                        UI::Effects::SetLiquidGlassPreset({});
                        UI::Settings::ResetToDefaults();
                    }
                }
                UI::EndContainer();
                UI::BeginContainer(S("roundness_controls"), WrapRowOptions());
                RoundnessSlider(S("roundness"));
                const auto presets = RoundnessPresets::Build(S("roundness_presets"), UI::Settings::GetRoundnessPercent(),
                    RoundnessPresets::Options{}.Disabled(!UI::Settings::IsRoundedCornersEnabled()));
                if (presets.Picked) UI::Settings::SetRoundnessPercent(*presets.Picked);
                UI::EndContainer();
                BuildSurfacePlayground();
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
                UI::BeginContainer(UI::KeyedID(S("tok"), i), PanelOptions().Row().AlignItems(UI::AlignItems::Center)
                    .Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(10)))
                    .BorderRadius(UI::BorderRadius(UI::ControlCornerRadius())));
                ColorChip(S("sw"), UI::Theme::GetColor(roles[i].Token), 18, 4);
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

    void BuildQuickAppearance()
    {
        UI::Text(S("sp_title"), Label(S("Quick Appearance")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
        Overview::ThemePicker(S("sp_theme"));
        Overview::SizePicker(S("sp_size"));
        SectionLabel(S("sp_acc_lbl"), S("ACCENT"));
        UI::BeginContainer(S("sp_accents"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XS)));
        Overview::AccentSwatches(true);
        UI::EndContainer();
        UI::Divider(S("sp_div"));
        SectionLabel(S("sp_backdrop_lbl"), S("WINDOW BACKDROP"));
        Overview::BackdropPicker(S("sp_backdrop"));
        SectionLabel(S("sp_surface_lbl"), S("SURFACE APPEARANCE"));
        Overview::SurfaceControls(S("sp_surface"), S("sp_corners"), S("sp_shadows"));
        Overview::RoundnessSlider(S("sp_roundness"));
    }

    const DomainModule OverviewModule = {
        .Initialize = Overview::Initialize,
        .BuildPage = Overview::BuildPage,
        .Shutdown = Overview::Shutdown,
    };
}
