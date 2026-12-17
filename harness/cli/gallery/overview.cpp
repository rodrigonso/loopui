#include "harness/cli/gallery/state.h"
#include "harness/cli/studio.h"
#include "loopui_ribbon.h"

namespace Harness::Cli::GalleryApp
{
    namespace Overview
    {
        struct State
        {
            GalleryHost* Host = nullptr;
            Image::Handle Ribbon = {};
            bool List = false;
            UI::ComboBox::State* Theme = nullptr;
            UI::ComboBox::State* Size = nullptr;
            UI::ComboBox::State* Backdrop = nullptr;
            UI::ComboBox::State* Surface = nullptr;
            UI::ColorPicker::State* Accent = nullptr;
            UI::ColorPicker::State* CustomAccentPicker = nullptr;
            Color CustomColor = Color(0x63, 0x66, 0xF1);
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
            const auto image = Image::LoadFromMemory(g_loopui_ribbon_png, sizeof(g_loopui_ribbon_png));
            S_FAIL_IF(!image.Succeeded(), S("Cannot decode the Gallery ribbon"));
            g->Ribbon = image.Image;
            g->Theme = UI::ComboBox::MakeState();
            g->Size = UI::ComboBox::MakeState();
            g->Backdrop = UI::ComboBox::MakeState();
            g->Surface = UI::ComboBox::MakeState();
            g->Accent = UI::ColorPicker::MakeState();
            g->CustomAccentPicker = UI::ColorPicker::MakeState();
        }

        void RenderHero(UI::Element* element)
        {
            const Rect32 rect = element->Geometry.BorderRect;
            const u16 r = UI::PanelCornerRadius();
            const bool dark = UI::Settings::IsEffectiveThemeDark();
            Renderer::PushClipRect(rect, r, r, r, r);
            Renderer::FillGradient(rect, { dark ? Color(0x1c2133) : Color(0xf2f5ff), dark ? Color(0x3c376c) : Color(0xcfd4ff), 12.0f });
            const f32 width = (rect.Right - rect.Left) * 0.54f;
            const auto ribbon = Image::GetInfo(g->Ribbon);
            const f32 height = width * ribbon.Height / ribbon.Width;
            const f32 top = (rect.Top + rect.Bottom - height) * 0.5f;
            const f32 right = rect.Right + width * 0.02f;
            Renderer::DrawImage(g->Ribbon, { right - width, top, right, top + height });
            Renderer::PopClipRect();
        }

        void RenderSlider(UI::Element* element)
        {
            auto rect = element->Geometry.BorderRect;
            const u16 radius = UI::Sp(3);
            const Color accent = UI::Theme::GetColor(UI::Theme::ColorToken::Accent);
            Renderer::FillRect(rect, UI::Theme::GetColor(UI::Theme::ColorToken::ControlTrack), radius, radius, radius, radius);
            rect.Right = rect.Left + (rect.Right - rect.Left) * 65 / 100;
            Renderer::FillRect(rect, accent, radius, radius, radius, radius);
            const f32 y = (rect.Top + rect.Bottom) * 0.5f;
            Renderer::FillEllipse((f32)rect.Right, y, UI::Sp(9), UI::Sp(9), UI::Theme::GetColor(UI::Theme::ColorToken::Surface));
            Renderer::FillEllipse((f32)rect.Right, y, UI::Sp(6), UI::Sp(6), accent);
        }

        void BuildSample(PageId page)
        {
            using Token = UI::Theme::ColorToken;
            const auto button = UI::Button::Options{}.Clickable(false).Hoverable(false).KeyboardFocusable(false);
            switch (page)
            {
            case PageId::Button:
                UI::Button::Build(S("add"), Label(S("Add item")), UI::Button::Options(button).Primary().Large()
                    .Leading(UI::Button::Affix{}.Icon(UI::IconId::Add)));
                break;
            case PageId::Switch:
            {
                const auto toggle = UI::Toggle::Options{}.Large().Clickable(false).Hoverable(false).KeyboardFocusable(false);
                UI::Toggle::Build(S("on"), true, toggle);
                UI::Toggle::Build(S("off"), false, toggle);
                break;
            }
            case PageId::Slider:
                UI::MakeElement(S("track"), UI::ElementOptions{}.Width(UI::SizePercent(62)).MaxWidth(UI::SizePixels(UI::Sp(210)))
                    .Height(UI::SizePixels(UI::Sp(5))).RenderBackground(RenderSlider));
                break;
            case PageId::TextInput:
                UI::Button::Build(S("search"), Label(S("Search...")), UI::Button::Options(button)
                    .Width(UI::SizePercent(75)).MaxWidth(UI::SizePixels(UI::Sp(184))).JustifyContent(UI::JustifyContent::Start)
                    .FontColor(UI::Theme::GetColor(Token::TextMuted)).Leading(UI::Button::Affix{}.Icon(UI::IconId::Search)));
                break;
            case PageId::SegmentedButton:
                UI::BeginContainer(S("period"), UI::ElementOptions{}.Row().Padding(UI::Padding(UI::Sp(3)))
                    .BackgroundColor(UI::Theme::GetColor(Token::SurfaceSunken)).BorderRadius(UI::BorderRadius(UI::ControlCornerRadius())));
                UI::Button::Build(S("day"), Label(S("Day")), UI::Button::Options(button).Small().Ghost());
                UI::Button::Build(S("week"), Label(S("Week")), UI::Button::Options(button).Small());
                UI::Button::Build(S("month"), Label(S("Month")), UI::Button::Options(button).Small().Ghost());
                UI::EndContainer();
                break;
            case PageId::DateCalendar:
            {
                constexpr const SChar* days[] = { S("M"), S("T"), S("W"), S("T"), S("F") };
                UI::BeginContainer(S("dates"), UI::ElementOptions{}.Row().Gap(UI::Sp(2)));
                for (u32 i = 0; i < 5; ++i)
                {
                    UI::BeginContainer(UI::KeyedID(S("date"), i), UI::ElementOptions{}.Column().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(4)));
                    UI::Text(S("day"), Label(days[i]), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Caption)));
                    auto options = UI::Button::Options(button).Small().Padding(UI::Padding(0)).Width(UI::SizePixels(UI::Sp(26)));
                    UI::Button::Build(S("number"), FormatU32(S("%u"), 12 + i), i == 2 ? options.Primary() : options.Ghost());
                    UI::EndContainer();
                }
                UI::EndContainer();
                break;
            }
            default: S_FAIL(S("Missing featured component sample"));
            }
        }

        void BuildCaption(PageId page)
        {
            auto options = RowOptions();
            if (g->List) options.Width(UI::SizePercent(40)).FlexShrink(0);
            else options.Padding(UI::Padding(UI::Sp(12), UI::Sp(10))).JustifyContent(UI::JustifyContent::SpaceBetween);
            UI::BeginContainer(S("caption"), options);
            UI::Text(S("t"), Label(PageName(page)), UI::TextOptions{}.FontWeight(Renderer::FontWeight::Medium));
            UI::Icon(S("next"), UI::IconId::ChevronRightSmall, UI::IconOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
            UI::EndContainer();
        }

        void BuildFeaturedCard(u32 index, PageId page, u16 sampleHeight)
        {
            auto card = UI::Card::Options{}.Clickable().Padding(UI::Padding(0)).Gap(0).Overflow(UI::Overflow::Hidden);
            if (g->List) card.Row().AlignItems(UI::AlignItems::Center).Border(UI::Border(0, 0, 1, 0)).BorderRadius(UI::BorderRadius(0));
            UI::Card::Begin(UI::KeyedID(S("feat_card"), index), card);
            {
                if (g->List) BuildCaption(page);
                auto sample = RowOptions().Height(UI::SizePixels(sampleHeight)).Gap(UI::Sp(12)).JustifyContent(UI::JustifyContent::Center);
                if (!g->List) sample.BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Background));
                UI::BeginContainer(S("sample"), sample);
                if (!g->List) Studio::Dots(12, 0.055f);
                BuildSample(page);
                UI::EndContainer();
                if (!g->List) BuildCaption(page);
            }
            if (UI::Card::End().Activated()) g->Host->Navigate(page);
        }

        void BuildOverview()
        {
            const Size32 window = UI::GetWindowSize();
            const bool compact = window.Height < UI::Sp(740) || window.Width < UI::Sp(940);
            const u16 pad = UI::Sp(compact ? 18 : 28);
            const u16 heroHeight = (u16)clamp(window.Height / 4, (u32)UI::Sp(144), (u32)UI::Sp(232));
            UI::BeginContainer(S("overview_hero"), UI::ElementOptions{}.Width(UI::SizeFill()).Column()
                .MinHeight(UI::SizePixels(heroHeight)).JustifyContent(UI::JustifyContent::Center).AlignItems(UI::AlignItems::Start)
                .Padding(UI::Padding(pad)).Gap(UI::Sp(6)).RenderBackground(RenderHero));
            UI::Text(S("hero_title"), Label(S("Component gallery")), UI::TextOptions{}
                .MaxWidth(UI::SizePercent(55)).FontSize(UI::Em(window.Width < UI::Sp(900) ? 1.7f : 2.4f)).FontWeight(Renderer::FontWeight::Bold));
            UI::Text(S("hero_sub"), Label(S("Explore native controls and tune their appearance.")), SecondaryText().MaxWidth(UI::SizePercent(50)));
            if (UI::Button::Build(S("hero_studio"), Label(S("Theme Studio")), UI::Button::Options{}.Large()
                    .Leading(UI::Button::Affix{}.Icon(UI::IconId::FontColor)).Trailing(UI::Button::Affix{}.Icon(UI::IconId::ArrowRight))
                    .Margin(UI::Margin(UI::Sp(10), 0, 0, 0))).Activated())
                g->Host->Navigate(PageId::ThemeStudio);
            UI::EndContainer();

            UI::BeginContainer(S("featured_sec"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(12)));
            UI::BeginContainer(S("featured_header"), WrapRowOptions().JustifyContent(UI::JustifyContent::SpaceBetween));
            UI::Text(S("feat_lbl"), Label(S("Featured components")), UI::TextOptions{}
                .FontSize(UI::Em(UI::Theme::Type::Title)).FontWeight(Renderer::FontWeight::SemiBold));
            const UI::SegmentedButton::Item modes[] = { { {}, UI::IconId::Grid }, { {}, UI::IconId::List } };
            const i32 mode = UI::SegmentedButton::Build(S("featured_mode"), modes, 2, g->List ? 1 : 0,
                UI::SegmentedButton::Options{}.Small()).ClickedIndex;
            if (mode >= 0) g->List = mode == 1;
            UI::EndContainer();

            const u8 columns = g->List || window.Width < UI::Sp(400) ? 1 : window.Width < UI::Sp(940) ? 2 : 3;
            const u16 sampleHeight = g->List ? UI::Sp(64) : columns < 3 ? UI::Sp(86) :
                (u16)clamp(((i32)window.Height - heroHeight - UI::Sp(280)) / 2, (i32)UI::Sp(76), (i32)UI::Sp(176));
            const u16 gap = g->List ? 0 : UI::Sp(compact ? 10 : 14);
            UI::BeginContainer(S("featured_grid"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).Gap(gap));
            constexpr PageId items[] = {
                PageId::Button, PageId::Switch, PageId::Slider, PageId::TextInput, PageId::SegmentedButton, PageId::DateCalendar
            };
            constexpr u32 count = sizeof(items) / sizeof(items[0]);
            for (u32 row = 0; row < count; row += columns)
            {
                UI::BeginContainer(UI::KeyedID(S("featured_row"), row), RowOptions().Gap(gap).AlignItems(UI::AlignItems::Stretch));
                for (u32 i = row; i < min(row + columns, count); ++i) BuildFeaturedCard(i, items[i], sampleHeight);
                UI::EndContainer();
            }
            UI::EndContainer();
            UI::EndContainer();
        }

        void ColorChip(const SChar* id, Color color, u16 size, u16 radius)
        {
            const auto side = UI::SizePixels(UI::Sp(size));
            UI::MakeElement(id, UI::ElementOptions{}.Width(side).Height(side).BackgroundColor(color)
                .BorderRadius(UI::BorderRadius(UI::Theme::CornerRadius(radius))).Border(UI::Border(1))
                .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)));
        }

        template <u32 N>
        i32 SettingChoice(const SChar* id, const SChar* (&labels)[N], i32 selected, UI::ComboBox::State* combo)
        {
            if (!combo) return Segmented(id, labels, selected);

            const auto labelAt = [](i64 index, void* context) { return Label(static_cast<const SChar* const*>(context)[index]); };
            UI::ComboBox::SetSelectedIndex(combo, selected);
            UI::ComboBox::BuildTrigger(id, combo, { .ItemCount = N, .LabelAt = labelAt, .LabelContext = labels },
                UI::ComboBox::TriggerOptions{}.Width(UI::SizeFill()).SelectedLabel(Label(labels[selected])));
            SChar popupId[64];
            SStr_Format(popupId, S("%s_popup"), id);
            UI::ComboBox::Begin(popupId, combo);
            if (UI::ComboBox::AcceptsContent(combo))
            {
                const i64 last = UI::ComboBox::LastVisibleRow(combo);
                for (i64 i = UI::ComboBox::FirstVisibleRow(combo); i < last && i < N; ++i)
                    UI::ComboBox::BuildItem(combo, i, Label(labels[i]));
            }
            const auto result = UI::ComboBox::End(combo);
            return result.SelectionChanged ? (i32)result.SelectedIndex : -1;
        }

        void ThemePicker(const SChar* id, UI::ComboBox::State* combo = nullptr)
        {
            const SChar* themes[] = { S("System"), S("Dark"), S("Light") };
            const i32 picked = SettingChoice(id, themes, (i32)UI::Settings::GetSelectedThemeOptionIndex(), combo);
            if (picked >= 0) UI::Settings::SetTheme(UI::Settings::GetThemeOptionId(picked));
        }

        void SizePicker(const SChar* id, UI::ComboBox::State* combo = nullptr)
        {
            const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
            const i32 picked = SettingChoice(id, sizes, (i32)UI::Settings::GetDefaultComponentSize(), combo);
            if (picked >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)picked);
        }

        void BackdropPicker(const SChar* id, UI::ComboBox::State* combo = nullptr)
        {
            const SChar* choices[] = { S("Solid"), S("Subtle"), S("Layered"), S("Frosted") };
            const i32 picked = SettingChoice(id, choices, (i32)UI::Settings::GetWindowBackdrop(), combo);
            if (picked >= 0) UI::Settings::SetWindowBackdrop((UI::WindowBackdrop)picked);
        }

        void AccentPicker()
        {
            constexpr u32 count = (u32)UI::Theme::Accent::Count;
            Color presets[count];
            for (u32 i = 0; i < count; ++i)
                presets[i] = UI::Theme::GetAccentSwatch((UI::Theme::Accent)i).Fill;
            const Color current = UI::Settings::GetCustomAccent().Or(presets[(u32)UI::Settings::GetAccent()]);
            const auto picked = UI::ColorPicker::Build(S("sp_accent"), g->Accent, current,
                UI::ColorPicker::Options{}.Width(UI::SizeFill()).Presets(presets, count));
            if (!picked.Changed) return;

            // Preserve theme-aware accents when a preset is picked or restored with Escape.
            for (u32 i = 0; i < count; ++i)
            {
                if (picked.Value != presets[i]) continue;
                UI::Settings::SetAccent((UI::Theme::Accent)i);
                return;
            }
            UI::Settings::SetCustomAccent(picked.Value);
        }

        void AccentSwatches()
        {
            const bool custom = UI::Settings::GetCustomAccent().Set != 0;
            const auto current = UI::Settings::GetAccent();
            for (u32 i = 0; i < (u32)UI::Theme::Accent::Count; ++i)
            {
                const auto accent = (UI::Theme::Accent)i;
                const auto fill = UI::Theme::GetAccentSwatch(accent).Fill;
                const bool selected = !custom && current == accent;
                auto options = UI::Button::Options{}.Small().Toggled(selected);
                if (!selected) options.Outline();
                UI::Button::Begin(UI::KeyedID(S("swatch"), i), options);
                ColorChip(S("dot"), fill, 12, 6);
                UI::Text(S("nm"), Label(UI::Theme::AccentName(accent)));
                if (UI::Button::End().Activated()) UI::Settings::SetAccent(accent);
            }
        }

        void SurfacePicker(const SChar* id, UI::ComboBox::State* combo = nullptr)
        {
            const SChar* choices[] = { S("Solid"), S("Frost"), S("Liquid Glass") };
            const i32 picked = SettingChoice(id, choices, (i32)UI::Settings::GetSurfaceAppearance(), combo);
            if (picked >= 0) UI::Settings::SetSurfaceAppearance((UI::SurfaceAppearance)picked);
        }

        void SurfaceToggles(const SChar* cornersId, const SChar* shadowsId, const UI::Toggle::Options& options = {})
        {
            const bool corners = UI::Settings::IsRoundedCornersEnabled();
            const bool shadows = UI::Settings::IsShadowsEnabled();
            if (UI::Toggle::Build(cornersId, corners, Label(S("Rounded corners")), options).Toggled)
                UI::Settings::SetRoundedCornersEnabled(!corners);
            if (UI::Toggle::Build(shadowsId, shadows, Label(S("Shadows")), options).Toggled)
                UI::Settings::SetShadowsEnabled(!shadows);
        }

        void RoundnessSlider(const SChar* id)
        {
            const auto slider = UI::Slider::Build(id, (f32)UI::Settings::GetRoundnessPercent(), UI::Slider::Options{}.Width(UI::SizeFill())
                .Range(0, UI::Settings::MaxRoundnessPercent).Step(10).ShowValue().Decimals(0).Disabled(!UI::Settings::IsRoundedCornersEnabled()));
            if (slider.Changed) UI::Settings::SetRoundnessPercent((u32)slider.Value);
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
                    AccentSwatches();
                    g->CustomColor = UI::Settings::GetCustomAccent().Or(g->CustomColor);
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
                    SurfacePicker(S("seg_surface"));
                    SurfaceToggles(S("tog_corners"), S("tog_shadows"));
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
                UI::BeginContainer(S("radius_row"), RowOptions().MaxWidth(UI::SizePixels(UI::Sp(320))));
                UI::Text(S("label"), Label(S("Roundness (%)")), SecondaryText());
                RoundnessSlider(S("roundness"));
                UI::EndContainer();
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
            Image::Release(&g->Ribbon);
            UI::ComboBox::ReleaseState(g->Theme);
            UI::ComboBox::ReleaseState(g->Size);
            UI::ComboBox::ReleaseState(g->Backdrop);
            UI::ComboBox::ReleaseState(g->Surface);
            UI::ColorPicker::ReleaseState(g->Accent);
            UI::ColorPicker::ReleaseState(g->CustomAccentPicker);
        }
    }

    void BuildSettingsForm(bool narrow)
    {
        const auto row = [&](const SChar* id, const SChar* label, auto build) {
            auto layout = RowOptions();
            if (narrow) layout.Column().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(4));
            UI::BeginContainer(id, layout);
            UI::Text(S("label"), Label(label), UI::TextOptions{}.Width(narrow ? UI::SizeFit() : UI::SizePixels(UI::Sp(240))));
            build();
            UI::EndContainer();
        };
        row(S("theme_row"), S("Theme"), [] { Overview::ThemePicker(S("sp_theme"), Overview::g->Theme); });
        row(S("size_row"), S("Component size"), [] { Overview::SizePicker(S("sp_size"), Overview::g->Size); });
        row(S("accent_row"), S("Accent color"), Overview::AccentPicker);

        UI::Divider(S("sp_div"), UI::DividerOptions{}.Margin(UI::Margin(UI::Sp(4), 0)));
        row(S("backdrop_row"), S("Window backdrop"), [] { Overview::BackdropPicker(S("sp_backdrop"), Overview::g->Backdrop); });
        row(S("surface_row"), S("Surface appearance"), [] { Overview::SurfacePicker(S("sp_surface"), Overview::g->Surface); });
        row(S("radius_row"), S("Roundness (%)"), [] { Overview::RoundnessSlider(S("sp_roundness")); });
        Overview::SurfaceToggles(S("sp_corners"), S("sp_shadows"), UI::Toggle::Options{}.Width(UI::SizeFill())
            .LabelSide(UI::Toggle::LabelSide::Left).Label(UI::TextOptions{}.Width(UI::SizeFill())));
    }

    const DomainModule OverviewModule = {
        .Initialize = Overview::Initialize,
        .BuildPage = Overview::BuildPage,
        .Shutdown = Overview::Shutdown,
    };
}
