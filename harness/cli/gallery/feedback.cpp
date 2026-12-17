#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Feedback
    {
        struct State
        {
            GalleryHost* Host = nullptr;

            f32 ProgressVal = 0.68f;
            bool ProgressIndet = false;
            UI::ComboBox::State* ProgressTonePicker = nullptr;

            UI::ComboBox::State* AlertTonePicker = nullptr;
            bool AlertDismissed = false;
            bool BannerMode = false;

            bool ChipSel[4] = { true, false, true, false };
            bool ChipClosed[4] = { false, false, false, false };

            UI::ComboBox::State* AvatarSizePicker = nullptr;
            bool AvatarStatus = true;

            u32 EmptyClicks = 0;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
            g->ProgressTonePicker = MakeChoice();
            g->AlertTonePicker = MakeChoice();
            g->AvatarSizePicker = MakeChoice((i32)UI::ComponentSize::Medium);
        }

        void BuildProgressPage()
        {
            StoryHeader(S("Determinate bars, circular progress rings, and indeterminate loading spinners."));

            BeginPlayground(S("prog_stage"));
            {
                const auto tone = (UI::ProgressKind)UI::ComboBox::SelectedIndex(g->ProgressTonePicker);
                const auto opts = UI::ProgressOptions{}.Indeterminate(g->ProgressIndet).Kind(tone);

                UI::BeginContainer(S("bar_wrap"), PreviewWidth(380));
                UI::ProgressBar(S("stage_pbar"), g->ProgressVal, UI::ProgressOptions(opts).Width(UI::SizeFill()));
                UI::EndContainer();

                UI::BeginContainer(S("ring_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::XL)).Padding(UI::Padding(UI::Sp(12), 0, 0, 0)));
                {
                    UI::ProgressRing(S("stage_pring"), g->ProgressVal, opts);
                    UI::Spinner(S("stage_spin"));
                    UI::Text(S("prog_pct"), FormatU32(S("%u%% complete"), (u32)(g->ProgressVal * 100.0f + 0.5f)), SecondaryText());
                }
                UI::EndContainer();
            }
            BeginProperties();
            {
                const SChar* tones[] = { S("Accent"), S("Success"), S("Warning"), S("Danger") };
                ChoiceProperty(S("ctrl_prog_tone"), S("Tone"), tones, g->ProgressTonePicker);
                const UI::Slider::Result sr = UI::Slider::Build(S("ctrl_prog_sl"), g->ProgressVal, UI::Slider::Options{}.Range(0.0f, 1.0f).Width(UI::SizeFill()));
                if (sr.Changed) g->ProgressVal = sr.Value;
                ToggleProperty(S("ctrl_prog_ind"), S("Indeterminate"), g->ProgressIndet);
            }
            EndPlayground();
        }

        void BuildAlertBannerPage()
        {
            StoryHeader(S("Contextual feedback callouts with semantic tones, actions, and dismissible state."));

            BeginPlayground(S("al_stage"));
            {
                if (g->AlertDismissed)
                {
                    UI::BeginContainer(S("al_empty"), UI::ElementOptions{}.Width(UI::SizeFill()).AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                    UI::Text(S("al_gone"), Label(S("Alert dismissed.")), SecondaryText());
                    if (UI::Button::Build(S("al_restore"), Label(S("Restore")), UI::Button::Options{}.Outline().Small()).Activated()) g->AlertDismissed = false;
                    UI::EndContainer();
                }
                else
                {
                    struct Message { const SChar* Title; const SChar* Body; };
                    constexpr Message messages[] = {
                        { S("New version available"), S("Run loopui sdk upgrade to update your workspace toolchain.") },
                        { S("Build succeeded"), S("Compiled with 0 warnings in 1.8 seconds.") },
                        { S("Deprecated token"), S("Replace BorderStrong with Border before v1.0.") },
                        { S("Link failed"), S("Close any running loopui.exe process before relinking.") },
                    };
                    const auto index = UI::ComboBox::SelectedIndex(g->AlertTonePicker);
                    const auto opts = UI::Alert::Options{}.Width(UI::SizeFill()).Dismissible().Kind((UI::Alert::Kind)index);
                    const auto title = Label(messages[index].Title);
                    const auto body = Label(messages[index].Body);
                    g->AlertDismissed = g->BannerMode
                        ? UI::Alert::BuildBanner(S("stage_banner"), title, body, opts).Dismissed
                        : UI::Alert::Build(S("stage_alert"), title, body, opts).Dismissed;
                }
            }
            BeginProperties();
            {
                const SChar* tones[] = { S("Info"), S("Success"), S("Warning"), S("Danger") };
                if (ChoiceProperty(S("ctrl_al_tone"), S("Tone"), tones, g->AlertTonePicker)) g->AlertDismissed = false;
                ToggleProperty(S("ctrl_al_ban"), S("Banner style"), g->BannerMode);
            }
            EndPlayground();
        }

        void BuildBadgeChipPage()
        {
            StoryHeader(S("Compact status indicators, numeric counts, and selectable or removable filter chips."));

            BeginPlayground(S("bc_stage"));
            {
                UI::BeginContainer(S("b_row"), WrapRowOptions().JustifyContent(UI::JustifyContent::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    UI::Badge::Build(S("b_def"), Label(S("Neutral")));
                    UI::Badge::Build(S("b_acc"), Label(S("Beta")), UI::Badge::Options{}.Accent());
                    UI::Badge::Build(S("b_ok"), Label(S("Passing")), UI::Badge::Options{}.Success());
                    UI::Badge::Build(S("b_wrn"), Label(S("Pending")), UI::Badge::Options{}.Warning());
                    UI::Badge::Build(S("b_err"), Label(S("Blocked")), UI::Badge::Options{}.Danger());
                    UI::Badge::BuildCount(S("b_cnt"), 128, 99, UI::Badge::Options{}.Accent());
                }
                UI::EndContainer();

                UI::BeginContainer(S("ch_row"), WrapRowOptions().JustifyContent(UI::JustifyContent::Center).Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(8), 0, 0, 0)));
                {
                    const SChar* chips[] = { S("Windows"), S("macOS"), S("Vulkan"), S("Direct3D 12") };
                    for (u32 i = 0; i < 4; i++)
                    {
                        if (g->ChipClosed[i]) continue;
                        const UI::Chip::Result r = UI::Chip::Build(UI::KeyedID(S("stage_chip"), i), Label(chips[i]),
                            UI::Chip::Options{}.Selectable(g->ChipSel[i]).Removable());
                        if (r.Activated()) g->ChipSel[i] = !g->ChipSel[i];
                        if (r.Removed) g->ChipClosed[i] = true;
                    }
                }
                UI::EndContainer();
            }
            BeginProperties();
            {
                if (UI::Button::Build(S("ctrl_chip_reset"), Label(S("Restore Chips")), UI::Button::Options{}.Outline().Small()).Activated())
                {
                    for (u32 i = 0; i < 4; i++) { g->ChipClosed[i] = false; g->ChipSel[i] = (i % 2 == 0); }
                }
            }
            EndPlayground();
        }

        void BuildAvatarPage()
        {
            StoryHeader(S("User identity medallions with initials, sizing, and online presence indicators."));

            BeginPlayground(S("av_stage"));
            {
                UI::Avatar::Options base = {};
                const auto size = SelectedSize(g->AvatarSizePicker);
                if (size != UI::ComponentSize::Medium) base.Size(size);

                UI::BeginContainer(S("av_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::L)));
                {
                    using Presence = UI::Avatar::Presence;
                    const auto avatar = [&](const SChar* id, const SChar* name, Presence status) {
                        UI::Avatar::Build(id, Label(name), base.Presence(g->AvatarStatus ? status : Presence::None));
                    };
                    avatar(S("av_1"), S("Maya Chen"), Presence::Online);
                    avatar(S("av_2"), S("Devon Brooks"), Presence::Away);
                    avatar(S("av_3"), S("Priya Nair"), Presence::Busy);
                    avatar(S("av_4"), S("Alex Rivera"), Presence::Offline);
                }
                UI::EndContainer();
            }
            BeginProperties();
            {
                SizeProperty(S("ctrl_av_sz"), g->AvatarSizePicker);
                ToggleProperty(S("ctrl_av_st"), S("Presence dot"), g->AvatarStatus);
            }
            EndPlayground();
        }

        void BuildEmptyStatePage()
        {
            StoryHeader(S("Helpful zero-data placeholder guiding the user to their next primary action."));

            BeginStage(S("emp_stage"), 280);
            {
                const UI::EmptyState::Result er = UI::EmptyState::Build(S("stage_empty"),
                    Label(S("No releases published yet")),
                    Label(S("Create your first tagged build to distribute SDK binaries and view adoption telemetry.")),
                    UI::EmptyState::Options{}.Icon(UI::IconId::Folder).ActionLabel(Label(S("Create Release"))));
                if (er.ActionActivated)
                {
                    g->EmptyClicks++;
                    UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Release wizard opened")), .Kind = UI::Toast::Kind::Info });
                }
                if (g->EmptyClicks > 0)
                    UI::Text(S("emp_cnt"), FormatU32(S("CTA clicked %u time(s)"), g->EmptyClicks), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            EndStage();
        }

        void Shutdown()
        {
            UI::ComboBox::ReleaseState(g->ProgressTonePicker);
            UI::ComboBox::ReleaseState(g->AlertTonePicker);
            UI::ComboBox::ReleaseState(g->AvatarSizePicker);
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::ProgressSpinner: BuildProgressPage(); break;
                case PageId::AlertBanner: BuildAlertBannerPage(); break;
                case PageId::BadgeChip: BuildBadgeChipPage(); break;
                case PageId::Avatar: BuildAvatarPage(); break;
                case PageId::EmptyState: BuildEmptyStatePage(); break;
                default: S_FAIL(S("Unknown Feedback example"));
            }
        }
    }

    const DomainModule FeedbackModule = {
        .Initialize = Feedback::Initialize,
        .BuildPage = Feedback::BuildPage,
        .Shutdown = Feedback::Shutdown,
    };
}
