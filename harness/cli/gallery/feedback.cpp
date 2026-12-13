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
            i32 ProgressTone = 0;

            i32 AlertTone = 0;
            bool AlertDismissed = false;
            bool BannerMode = false;

            bool ChipSel[4] = { true, false, true, false };
            bool ChipClosed[4] = { false, false, false, false };

            i32 AvatarSize = 1;
            bool AvatarStatus = true;

            u32 EmptyClicks = 0;
        };

        State* g = nullptr;

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
        }

        void BuildProgressPage()
        {
            StoryHeader(S("FEEDBACK"), S("Progress & Spinner"),
                S("Determinate bars, circular progress rings, and indeterminate loading spinners."));

            BeginStage(S("prog_stage"));
            {
                UI::ProgressOptions opts = UI::ProgressOptions{}.Width(UI::SizePixels(UI::Sp(380))).Indeterminate(g->ProgressIndet);
                if (g->ProgressTone == 1) opts = opts.Success();
                else if (g->ProgressTone == 2) opts = opts.Warning();
                else if (g->ProgressTone == 3) opts = opts.Danger();

                UI::ProgressBar(S("stage_pbar"), g->ProgressVal, opts);

                UI::BeginContainer(S("ring_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::XL)).Padding(UI::Padding(UI::Sp(12), 0, 0, 0)));
                {
                    UI::ProgressRing(S("stage_pring"), g->ProgressVal, opts);
                    UI::Spinner(S("stage_spin"));
                    UI::Text(S("prog_pct"), FormatU32(S("%u%% complete"), (u32)(g->ProgressVal * 100.0f + 0.5f)), SecondaryText());
                }
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row1"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    UI::BeginContainer(S("sl_w"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(200))));
                    const UI::SliderResult sr = UI::Slider(S("ctrl_prog_sl"), g->ProgressVal, UI::SliderOptions{}.Range(0.0f, 1.0f).Width(UI::SizeFill()));
                    if (sr.Changed) g->ProgressVal = sr.Value;
                    UI::EndContainer();

                    const SChar* tones[] = { S("Accent"), S("Success"), S("Warning"), S("Danger") };
                    const i32 pt = Segmented(S("ctrl_prog_tone"), tones, g->ProgressTone);
                    if (pt >= 0) g->ProgressTone = pt;

                    if (UI::Toggle(S("ctrl_prog_ind"), g->ProgressIndet, Label(S("Indeterminate"))).Toggled) g->ProgressIndet = !g->ProgressIndet;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildAlertBannerPage()
        {
            StoryHeader(S("FEEDBACK"), S("Alert & Banner"),
                S("Contextual feedback callouts with semantic tones, actions, and dismissible state."));

            BeginStage(S("al_stage"), 220, false);
            {
                if (g->AlertDismissed)
                {
                    UI::BeginContainer(S("al_empty"), UI::ElementOptions{}.Width(UI::SizeFill()).AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                    UI::Text(S("al_gone"), Label(S("Alert dismissed.")), SecondaryText());
                    if (UI::Button(S("al_restore"), Label(S("Restore")), UI::ButtonOptions{}.Outline().Small()).Activated()) g->AlertDismissed = false;
                    UI::EndContainer();
                }
                else
                {
                    UI::AlertOptions opts = UI::AlertOptions{}.Width(UI::SizeFill()).Dismissible();
                    const SChar* title = S("New version available");
                    const SChar* body = S("Run loopui sdk upgrade to update your workspace toolchain.");
                    if (g->AlertTone == 1) { opts = opts.Success(); title = S("Build succeeded"); body = S("Compiled with 0 warnings in 1.8 seconds."); }
                    else if (g->AlertTone == 2) { opts = opts.Warning(); title = S("Deprecated token"); body = S("Replace BorderStrong with Border before v1.0."); }
                    else if (g->AlertTone == 3) { opts = opts.Danger(); title = S("Link failed"); body = S("Close any running loopui.exe process before relinking."); }

                    if (g->BannerMode)
                    {
                        if (UI::Banner(S("stage_banner"), Label(title), Label(body), opts).Dismissed) g->AlertDismissed = true;
                    }
                    else
                    {
                        if (UI::Alert(S("stage_alert"), Label(title), Label(body), opts).Dismissed) g->AlertDismissed = true;
                    }
                }
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* tones[] = { S("Info"), S("Success"), S("Warning"), S("Danger") };
                    const i32 pt = Segmented(S("ctrl_al_tone"), tones, g->AlertTone);
                    if (pt >= 0) { g->AlertTone = pt; g->AlertDismissed = false; }
                    if (UI::Toggle(S("ctrl_al_ban"), g->BannerMode, Label(S("Banner style"))).Toggled) g->BannerMode = !g->BannerMode;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildBadgeChipPage()
        {
            StoryHeader(S("FEEDBACK"), S("Badge & Chip"),
                S("Compact status indicators, numeric counts, and selectable or removable filter chips."));

            BeginStage(S("bc_stage"));
            {
                UI::BeginContainer(S("b_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    UI::Badge(S("b_def"), Label(S("Neutral")));
                    UI::Badge(S("b_acc"), Label(S("Beta")), UI::BadgeOptions{}.Accent());
                    UI::Badge(S("b_ok"), Label(S("Passing")), UI::BadgeOptions{}.Success());
                    UI::Badge(S("b_wrn"), Label(S("Pending")), UI::BadgeOptions{}.Warning());
                    UI::Badge(S("b_err"), Label(S("Blocked")), UI::BadgeOptions{}.Danger());
                    UI::BadgeCount(S("b_cnt"), 128, 99, UI::BadgeOptions{}.Accent());
                }
                UI::EndContainer();

                UI::BeginContainer(S("ch_row"), WrapRowOptions().JustifyContent(UI::JustifyContent::Center).Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(8), 0, 0, 0)));
                {
                    const SChar* chips[] = { S("Windows"), S("macOS"), S("Vulkan"), S("Direct3D 12") };
                    for (u32 i = 0; i < 4; i++)
                    {
                        if (g->ChipClosed[i]) continue;
                        const UI::ChipResult r = UI::Chip(UI::KeyedID(S("stage_chip"), i), Label(chips[i]),
                            UI::ChipOptions{}.Selectable(g->ChipSel[i]).Removable());
                        if (r.Activated()) g->ChipSel[i] = !g->ChipSel[i];
                        if (r.Removed) g->ChipClosed[i] = true;
                    }
                }
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                if (UI::Button(S("ctrl_chip_reset"), Label(S("Restore Chips")), UI::ButtonOptions{}.Outline().Small()).Activated())
                {
                    for (u32 i = 0; i < 4; i++) { g->ChipClosed[i] = false; g->ChipSel[i] = (i % 2 == 0); }
                }
            }
            EndControls();
        }

        void BuildAvatarPage()
        {
            StoryHeader(S("FEEDBACK"), S("Avatar"),
                S("User identity medallions with initials, sizing, and online presence indicators."));

            BeginStage(S("av_stage"));
            {
                UI::AvatarOptions base = {};
                if (g->AvatarSize == 0) base = base.Small();
                else if (g->AvatarSize == 2) base = base.Large();

                UI::BeginContainer(S("av_row"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::L)));
                {
                    if (g->AvatarStatus)
                    {
                        UI::Avatar(S("av_1"), Label(S("Maya Chen")), base.Presence(UI::AvatarPresence::Online));
                        UI::Avatar(S("av_2"), Label(S("Devon Brooks")), base.Presence(UI::AvatarPresence::Away));
                        UI::Avatar(S("av_3"), Label(S("Priya Nair")), base.Presence(UI::AvatarPresence::Busy));
                        UI::Avatar(S("av_4"), Label(S("Alex Rivera")), base.Presence(UI::AvatarPresence::Offline));
                    }
                    else
                    {
                        UI::Avatar(S("av_1"), Label(S("Maya Chen")), base);
                        UI::Avatar(S("av_2"), Label(S("Devon Brooks")), base);
                        UI::Avatar(S("av_3"), Label(S("Priya Nair")), base);
                        UI::Avatar(S("av_4"), Label(S("Alex Rivera")), base);
                    }
                }
                UI::EndContainer();
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                    const i32 ps = Segmented(S("ctrl_av_sz"), sizes, g->AvatarSize);
                    if (ps >= 0) g->AvatarSize = ps;
                    if (UI::Toggle(S("ctrl_av_st"), g->AvatarStatus, Label(S("Presence dot"))).Toggled) g->AvatarStatus = !g->AvatarStatus;
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildEmptyStatePage()
        {
            StoryHeader(S("FEEDBACK"), S("Empty State"),
                S("Helpful zero-data placeholder guiding the user to their next primary action."));

            BeginStage(S("emp_stage"), 280);
            {
                const UI::EmptyStateResult er = UI::EmptyState(S("stage_empty"),
                    Label(S("No releases published yet")),
                    Label(S("Create your first tagged build to distribute SDK binaries and view adoption telemetry.")),
                    UI::EmptyStateOptions{}.Icon(UI::IconId::Folder).ActionLabel(Label(S("Create Release"))));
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

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::ProgressSpinner: BuildProgressPage(); break;
                case PageId::AlertBanner: BuildAlertBannerPage(); break;
                case PageId::BadgeChip: BuildBadgeChipPage(); break;
                case PageId::Avatar: BuildAvatarPage(); break;
                case PageId::EmptyState: BuildEmptyStatePage(); break;
                default: BuildProgressPage(); break;
            }
        }
    }

    const DomainModule FeedbackModule = {
        .Initialize = Feedback::Initialize,
        .BuildPage = Feedback::BuildPage,
    };
}
