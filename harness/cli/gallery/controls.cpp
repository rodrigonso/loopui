#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Controls
    {
        struct State
        {
            GalleryHost* Host = nullptr;

            UI::ComboBox::State* BtnVariantPicker = nullptr;
            UI::ComboBox::State* BtnSizePicker = nullptr;
            bool BtnDisabled = false;
            bool BtnLoading = false;
            bool BtnIcon = true;
            u32 BtnClicks = 0;

            i32 SegPeriod = 1;
            UI::ComboBox::State* SegSizePicker = nullptr;
            bool SegDisabled = false;

            bool LinkDisabled = false;

            bool ChkChecked = true;
            bool ChkMixed = false;
            bool ChkCard = false;
            bool ChkDisabled = false;

            bool SwOn = true;
            UI::ComboBox::State* SwSizePicker = nullptr;
            bool SwDisabled = false;

            i32 RadioVal = 1;
            UI::ComboBox::State* RadioLayoutPicker = nullptr;
            bool RadioDisabled = false;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
            g->BtnVariantPicker = MakeChoice();
            g->BtnSizePicker = MakeChoice((i32)UI::ComponentSize::Medium);
            g->SegSizePicker = MakeChoice((i32)UI::ComponentSize::Medium);
            g->SwSizePicker = MakeChoice((i32)UI::ComponentSize::Medium);
            g->RadioLayoutPicker = MakeChoice();
        }

        void BuildButtonPage()
        {
            StoryHeader(S("Trigger actions with semantic variants, sizes, leading icons, loading spinners, and disabled states."));

            BeginPlayground(S("btn_stage"));
            {
                using Variant = UI::Button::Variant;
                constexpr Variant variants[] = { Variant::Primary, Variant::Secondary, Variant::Outline, Variant::Ghost, Variant::Danger };
                auto iconOpts = UI::Button::Options{}.Size(SelectedSize(g->BtnSizePicker)).Disabled(g->BtnDisabled);
                auto opts = iconOpts;
                opts.Variant(variants[UI::ComboBox::SelectedIndex(g->BtnVariantPicker)]).Loading(g->BtnLoading);
                if (g->BtnIcon) opts.Leading(UI::Button::Affix{}.Icon(UI::IconId::Send));

                if (UI::Button::Build(S("stage_btn"), Label(S("Deploy Release")), opts).Activated())
                {
                    g->BtnClicks++;
                    UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Release deployed")), .Kind = UI::Toast::Kind::Success });
                }

                UI::BeginContainer(S("btn_icons_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(8), 0, 0, 0)));
                {
                    UI::Button::BuildIcon(S("ic_add"), UI::IconId::Add, iconOpts.Primary());
                    UI::Button::BuildIcon(S("ic_edit"), UI::IconId::Edit, iconOpts.Secondary());
                    UI::Button::BuildIcon(S("ic_copy"), UI::IconId::Copy, iconOpts.Outline());
                    UI::Button::BuildIcon(S("ic_del"), UI::IconId::Delete, iconOpts.Danger());
                }
                UI::EndContainer();

                if (g->BtnClicks > 0)
                    UI::Text(S("btn_clicks"), FormatU32(S("Clicked %u time(s)"), g->BtnClicks), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                const SChar* variants[] = { S("Primary"), S("Secondary"), S("Outline"), S("Ghost"), S("Danger") };
                ChoiceProperty(S("ctrl_btn_var"), S("Variant"), variants, g->BtnVariantPicker);
                SizeProperty(S("ctrl_btn_sz"), g->BtnSizePicker);
                ToggleProperty(S("ctrl_btn_ic"), S("Leading icon"), g->BtnIcon);
                ToggleProperty(S("ctrl_btn_ld"), S("Loading"), g->BtnLoading);
                ToggleProperty(S("ctrl_btn_dis"), S("Disabled"), g->BtnDisabled);
            }
            EndPlayground();
        }

        void BuildSegmentedPage()
        {
            StoryHeader(S("Compact single-choice mode switcher with keyboard navigation and smooth selection state."));

            BeginPlayground(S("seg_stage"));
            {
                const SChar* labels[] = { S("Day"), S("Week"), S("Month"), S("Quarter") };
                const auto opts = UI::SegmentedButton::Options{}.Size(SelectedSize(g->SegSizePicker)).Disabled(g->SegDisabled);
                const i32 picked = Segmented(S("stage_seg"), labels, g->SegPeriod, opts);
                if (picked >= 0) g->SegPeriod = picked;

                UI::Text(S("seg_val"), Label(labels[g->SegPeriod]), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                SizeProperty(S("ctrl_seg_sz"), g->SegSizePicker);
                ToggleProperty(S("ctrl_seg_dis"), S("Disabled"), g->SegDisabled);
            }
            EndPlayground();
        }

        void BuildLinkHotKeyPage()
        {
            StoryHeader(S("Inline navigational hyperlinks paired with platform-aware keyboard shortcut keycaps."));

            BeginPlayground(S("lnk_stage"));
            {
                UI::BeginContainer(S("lnk_row"), WrapRowOptions().JustifyContent(UI::JustifyContent::Center));
                {
                    UI::Link::Options opts = UI::Link::Options{}.Disabled(g->LinkDisabled);
                    if (UI::Link::Build(S("stage_link"), Label(S("Read the LoopUI documentation")), opts).Activated())
                        UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Documentation link activated")), .Kind = UI::Toast::Kind::Info });
                    if (UI::Link::Build(S("stage_link_ext"), Label(S("Release notes")), opts.Underline()).Activated())
                        UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Release notes link activated")), .Kind = UI::Toast::Kind::Info });
                }
                UI::EndContainer();

                UI::BeginContainer(S("hk_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::M)).Padding(UI::Padding(UI::Sp(8), 0, 0, 0)));
                {
                    UI::Text(S("hk_lbl"), Label(S("Shortcuts")), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
                    UI::Badge::BuildHotKey(S("hk_1"), ::Input::PrimaryChord(::Input::Keys::Character(u'k')));
                    UI::Badge::BuildHotKey(S("hk_2"), ::Input::PrimaryChord(::Input::Keys::Character(u's')));
                    UI::Badge::BuildHotKey(S("hk_3"), ::Input::PrimaryChord(::Input::Keys::Character(u'p')));
                }
                UI::EndContainer();
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_lnk_dis"), S("Disabled"), g->LinkDisabled);
            }
            EndPlayground();
        }

        void BuildCheckboxPage()
        {
            StoryHeader(S("Binary and indeterminate checkboxes with optional framed presentation."));

            BeginPlayground(S("chk_stage"));
            {
                const auto opts = UI::Checkbox::Options{}.Disabled(g->ChkDisabled).Framed(g->ChkCard);
                const UI::Checkbox::CheckState st = g->ChkMixed ? UI::Checkbox::CheckState::Indeterminate
                                                      : (g->ChkChecked ? UI::Checkbox::CheckState::Checked : UI::Checkbox::CheckState::Unchecked);
                if (UI::Checkbox::Build(S("stage_chk"), st, Label(S("Enable automatic release snapshots")), opts).Toggled)
                {
                    g->ChkMixed = false;
                    g->ChkChecked = !g->ChkChecked;
                }
                const SChar* stateStr = g->ChkMixed ? S("State: Indeterminate") : (g->ChkChecked ? S("State: Checked") : S("State: Unchecked"));
                UI::Text(S("chk_state"), Label(stateStr), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_chk_mix"), S("Indeterminate"), g->ChkMixed);
                ToggleProperty(S("ctrl_chk_card"), S("Framed style"), g->ChkCard);
                ToggleProperty(S("ctrl_chk_dis"), S("Disabled"), g->ChkDisabled);
            }
            EndPlayground();
        }

        void BuildSwitchPage()
        {
            StoryHeader(S("Immediate binary toggle for settings that take effect right away."));

            BeginPlayground(S("sw_stage"));
            {
                const auto opts = UI::Toggle::Options{}.Size(SelectedSize(g->SwSizePicker)).Disabled(g->SwDisabled);
                if (UI::Toggle::Build(S("stage_sw"), g->SwOn, Label(S("Instant hot reload on save")), opts).Toggled)
                    g->SwOn = !g->SwOn;
                UI::Text(S("sw_state"), Label(g->SwOn ? S("Enabled") : S("Disabled")), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                SizeProperty(S("ctrl_sw_sz"), g->SwSizePicker);
                ToggleProperty(S("ctrl_sw_dis"), S("Disabled"), g->SwDisabled);
            }
            EndPlayground();
        }

        void BuildRadioPage()
        {
            StoryHeader(S("Mutually exclusive options arranged vertically or inline."));

            BeginPlayground(S("rad_stage"));
            {
                const UI::RadioGroup::Item options[] = {
                    { Label(S("Stable channel")) },
                    { Label(S("Beta channel")) },
                    { Label(S("Nightly channel")) },
                };
                UI::RadioGroup::Options opts = UI::RadioGroup::Options{}.Disabled(g->RadioDisabled);
                if (UI::ComboBox::SelectedIndex(g->RadioLayoutPicker) == 1) opts.Row();
                const UI::RadioGroup::Result rr = UI::RadioGroup::Build(S("stage_radio"), options, 3, g->RadioVal, opts);
                if (rr.Changed) g->RadioVal = rr.Selected;
            }
            BeginProperties();
            {
                const SChar* dirs[] = { S("Vertical"), S("Horizontal") };
                ChoiceProperty(S("ctrl_rad_dir"), S("Layout"), dirs, g->RadioLayoutPicker);
                ToggleProperty(S("ctrl_rad_dis"), S("Disabled"), g->RadioDisabled);
            }
            EndPlayground();
        }

        void Shutdown()
        {
            UI::ComboBox::ReleaseState(g->BtnVariantPicker);
            UI::ComboBox::ReleaseState(g->BtnSizePicker);
            UI::ComboBox::ReleaseState(g->SegSizePicker);
            UI::ComboBox::ReleaseState(g->SwSizePicker);
            UI::ComboBox::ReleaseState(g->RadioLayoutPicker);
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::Button: BuildButtonPage(); break;
                case PageId::SegmentedButton: BuildSegmentedPage(); break;
                case PageId::LinkHotKey: BuildLinkHotKeyPage(); break;
                case PageId::Checkbox: BuildCheckboxPage(); break;
                case PageId::Switch: BuildSwitchPage(); break;
                case PageId::RadioGroup: BuildRadioPage(); break;
                default: S_FAIL(S("Unknown Controls example"));
            }
        }
    }

    const DomainModule ControlsModule = {
        .Initialize = Controls::Initialize,
        .BuildPage = Controls::BuildPage,
        .Shutdown = Controls::Shutdown,
    };
}
