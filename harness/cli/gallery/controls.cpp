#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Controls
    {
        struct State
        {
            GalleryHost* Host = nullptr;

            i32 BtnVariant = 0;
            i32 BtnSize = 1;
            bool BtnDisabled = false;
            bool BtnLoading = false;
            bool BtnIcon = true;
            u32 BtnClicks = 0;

            i32 SegAlign = 1;
            i32 SegSize = 1;
            bool SegDisabled = false;

            bool LinkDisabled = false;

            bool ChkChecked = true;
            bool ChkMixed = false;
            bool ChkCard = false;
            bool ChkDisabled = false;

            bool SwOn = true;
            i32 SwSize = 1;
            bool SwDisabled = false;

            i32 RadioVal = 1;
            i32 RadioLayout = 0;
            bool RadioDisabled = false;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
        }

        void BuildButtonPage()
        {
            StoryHeader(S("ACTIONS"), S("Button"),
                S("Trigger actions with semantic variants, sizes, leading icons, loading spinners, and disabled states."));

            BeginStage(S("btn_stage"));
            {
                UI::Button::Options opts = UI::Button::Options{}.Size((UI::ComponentSize)g->BtnSize).Disabled(g->BtnDisabled).Loading(g->BtnLoading);
                switch (g->BtnVariant)
                {
                    case 0: opts = opts.Primary(); break;
                    case 1: opts = opts.Secondary(); break;
                    case 2: opts = opts.Outline(); break;
                    case 3: opts = opts.Ghost(); break;
                    case 4: opts = opts.Danger(); break;
                }
                if (g->BtnIcon) opts = opts.Leading(UI::Button::Affix{}.Icon(UI::IconId::Send));

                if (UI::Button::Build(S("stage_btn"), Label(S("Deploy Release")), opts).Activated())
                {
                    g->BtnClicks++;
                    UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Release deployed")), .Kind = UI::Toast::Kind::Success });
                }

                UI::BeginContainer(S("btn_icons_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(8), 0, 0, 0)));
                {
                    UI::Button::Options iconOpts = UI::Button::Options{}.Size((UI::ComponentSize)g->BtnSize).Disabled(g->BtnDisabled);
                    UI::Button::BuildIcon(S("ic_add"), UI::IconId::Add, iconOpts.Primary());
                    UI::Button::BuildIcon(S("ic_edit"), UI::IconId::Edit, iconOpts.Secondary());
                    UI::Button::BuildIcon(S("ic_copy"), UI::IconId::Copy, iconOpts.Outline());
                    UI::Button::BuildIcon(S("ic_del"), UI::IconId::Delete, iconOpts.Danger());
                }
                UI::EndContainer();

                if (g->BtnClicks > 0)
                    UI::Text(S("btn_clicks"), FormatU32(S("Clicked %u time(s)"), g->BtnClicks), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row1"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::L)));
                {
                    const SChar* variants[] = { S("Primary"), S("Secondary"), S("Outline"), S("Ghost"), S("Danger") };
                    const i32 pv = Segmented(S("ctrl_btn_var"), variants, g->BtnVariant);
                    if (pv >= 0) g->BtnVariant = pv;

                    const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                    const i32 ps = Segmented(S("ctrl_btn_sz"), sizes, g->BtnSize);
                    if (ps >= 0) g->BtnSize = ps;
                }
                UI::EndContainer();

                UI::BeginContainer(S("c_row2"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    if (UI::Toggle::Build(S("ctrl_btn_ic"), g->BtnIcon, Label(S("Leading icon"))).Toggled) g->BtnIcon = !g->BtnIcon;
                    if (UI::Toggle::Build(S("ctrl_btn_ld"), g->BtnLoading, Label(S("Loading"))).Toggled) g->BtnLoading = !g->BtnLoading;
                    if (UI::Toggle::Build(S("ctrl_btn_dis"), g->BtnDisabled, Label(S("Disabled"))).Toggled) g->BtnDisabled = !g->BtnDisabled;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildSegmentedPage()
        {
            StoryHeader(S("ACTIONS"), S("Segmented Button"),
                S("Compact single-choice mode switcher with keyboard navigation and smooth selection state."));

            BeginStage(S("seg_stage"));
            {
                const SChar* labels[] = { S("Day"), S("Week"), S("Month"), S("Quarter") };
                UI::SegmentedButton::Options opts = UI::SegmentedButton::Options{}.Size((UI::ComponentSize)g->SegSize).Disabled(g->SegDisabled);
                const i32 picked = Segmented(S("stage_seg"), labels, g->SegAlign, opts);
                if (picked >= 0) g->SegAlign = picked;

                UI::Text(S("seg_val"), Label(labels[g->SegAlign]), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                    const i32 ps = Segmented(S("ctrl_seg_sz"), sizes, g->SegSize);
                    if (ps >= 0) g->SegSize = ps;
                    if (UI::Toggle::Build(S("ctrl_seg_dis"), g->SegDisabled, Label(S("Disabled"))).Toggled) g->SegDisabled = !g->SegDisabled;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildLinkHotKeyPage()
        {
            StoryHeader(S("ACTIONS"), S("Link & HotKey"),
                S("Inline navigational hyperlinks paired with platform-aware keyboard shortcut keycaps."));

            BeginStage(S("lnk_stage"));
            {
                UI::BeginContainer(S("lnk_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::L)));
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
            EndStage();

            BeginControls();
            {
                if (UI::Toggle::Build(S("ctrl_lnk_dis"), g->LinkDisabled, Label(S("Disabled"))).Toggled) g->LinkDisabled = !g->LinkDisabled;
            }
            EndControls();
        }

        void BuildCheckboxPage()
        {
            StoryHeader(S("SELECTION"), S("Checkbox"),
                S("Binary and indeterminate checkboxes with optional framed presentation."));

            BeginStage(S("chk_stage"));
            {
                UI::Checkbox::Options opts = UI::Checkbox::Options{}.Disabled(g->ChkDisabled);
                if (g->ChkCard) opts = opts.Framed();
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
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    if (UI::Toggle::Build(S("ctrl_chk_mix"), g->ChkMixed, Label(S("Indeterminate"))).Toggled) g->ChkMixed = !g->ChkMixed;
                    if (UI::Toggle::Build(S("ctrl_chk_card"), g->ChkCard, Label(S("Framed style"))).Toggled) g->ChkCard = !g->ChkCard;
                    if (UI::Toggle::Build(S("ctrl_chk_dis"), g->ChkDisabled, Label(S("Disabled"))).Toggled) g->ChkDisabled = !g->ChkDisabled;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildSwitchPage()
        {
            StoryHeader(S("SELECTION"), S("Switch"),
                S("Immediate binary toggle for settings that take effect right away."));

            BeginStage(S("sw_stage"));
            {
                UI::Toggle::Options opts = UI::Toggle::Options{}.Size((UI::ComponentSize)g->SwSize).Disabled(g->SwDisabled);
                if (UI::Toggle::Build(S("stage_sw"), g->SwOn, Label(S("Instant hot reload on save")), opts).Toggled)
                    g->SwOn = !g->SwOn;
                UI::Text(S("sw_state"), Label(g->SwOn ? S("Enabled") : S("Disabled")), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                    const i32 ps = Segmented(S("ctrl_sw_sz"), sizes, g->SwSize);
                    if (ps >= 0) g->SwSize = ps;
                    if (UI::Toggle::Build(S("ctrl_sw_dis"), g->SwDisabled, Label(S("Disabled"))).Toggled) g->SwDisabled = !g->SwDisabled;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildRadioPage()
        {
            StoryHeader(S("SELECTION"), S("Radio Group"),
                S("Mutually exclusive options arranged vertically or inline."));

            BeginStage(S("rad_stage"));
            {
                const UI::RadioGroup::Item options[] = {
                    { Label(S("Stable channel")) },
                    { Label(S("Beta channel")) },
                    { Label(S("Nightly channel")) },
                };
                UI::RadioGroup::Options opts = UI::RadioGroup::Options{}.Disabled(g->RadioDisabled);
                if (g->RadioLayout == 1) opts = opts.Row();
                const UI::RadioGroup::Result rr = UI::RadioGroup::Build(S("stage_radio"), options, 3, g->RadioVal, opts);
                if (rr.Changed) g->RadioVal = rr.Selected;
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* dirs[] = { S("Vertical"), S("Horizontal") };
                    const i32 pd = Segmented(S("ctrl_rad_dir"), dirs, g->RadioLayout);
                    if (pd >= 0) g->RadioLayout = pd;
                    if (UI::Toggle::Build(S("ctrl_rad_dis"), g->RadioDisabled, Label(S("Disabled"))).Toggled) g->RadioDisabled = !g->RadioDisabled;
                }
                UI::EndContainer();
            }
            EndControls();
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
                default: BuildButtonPage(); break;
            }
        }
    }

    const DomainModule ControlsModule = {
        .Initialize = Controls::Initialize,
        .BuildPage = Controls::BuildPage,
    };
}
