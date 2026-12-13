#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct State
        {
            f32 Progress = 0.5f;
            bool WarningVisible = true;
            bool DangerVisible = true;
            bool BannerVisible = true;
            u32 RetryCount = 0;
            u32 EmptyClicks = 0;
            bool ChipRemovable = true;
            bool ChipSelected = true;
            bool ChipUnselected = false;
            ::Image::Handle Photo = {};
        };

        State* g = nullptr;

        void ProgressSection()
        {
            BeginSection(S("progress"), S("Progress bars and rings"));
            UI::BeginContainer(S("bars"), WrapRowOptions());
            {
                const UI::Size w = UI::SizePixels(UI::Sp(130));
                UI::ProgressBar(S("progress_0"), 0.0f, UI::ProgressOptions{}.Width(w));
                UI::ProgressBar(S("progress_35"), 0.35f, UI::ProgressOptions{}.Width(w));
                UI::ProgressBar(S("progress_100"), 1.0f, UI::ProgressOptions{}.Width(w));
                UI::ProgressBar(S("progress_indeterminate"), 0.0f, UI::ProgressOptions{}.Indeterminate().Width(w));
                UI::ProgressBar(S("progress_success"), 0.7f, UI::ProgressOptions{}.Success().Width(w));
                UI::ProgressBar(S("progress_warning"), 0.5f, UI::ProgressOptions{}.Warning().Width(w));
                UI::ProgressBar(S("progress_danger"), 0.25f, UI::ProgressOptions{}.Danger().Width(w));
            }
            UI::EndContainer();

            UI::BeginContainer(S("rings"), WrapRowOptions());
            {
                UI::ProgressRing(S("ring_0"), 0.0f);
                UI::ProgressRing(S("ring_35"), 0.35f);
                UI::ProgressRing(S("ring_100"), 1.0f);
                UI::ProgressRing(S("ring_indeterminate"), 0.0f, UI::ProgressOptions{}.Indeterminate());
                UI::ProgressRing(S("ring_success"), 0.7f, UI::ProgressOptions{}.Success());
                UI::ProgressRing(S("ring_warning"), 0.5f, UI::ProgressOptions{}.Warning());
                UI::ProgressRing(S("ring_danger"), 0.25f, UI::ProgressOptions{}.Danger());
            }
            UI::EndContainer();

            UI::BeginContainer(S("live_row"), RowOptions());
            {
                if (UI::Button(S("progress_step"), Label(S("Advance +25%"))).Activated())
                {
                    g->Progress += 0.25f;
                    if (g->Progress > 1.01f) g->Progress = 0.0f;
                    else if (g->Progress > 1.0f) g->Progress = 1.0f;
                }
                UI::ProgressRing(S("ring_live"), g->Progress);
                UI::ProgressBar(S("progress_live"), g->Progress, UI::ProgressOptions{}.Width(UI::SizePixels(UI::Sp(200))));
            }
            UI::EndContainer();
            EndSection();
        }

        void AlertsSection()
        {
            BeginSection(S("alerts"), S("Alerts and banner"));
            UI::Alert(S("alert_info"), Label(S("Info")), Label(S("Workspace indexed.")));
            UI::Alert(S("alert_success"), Label(S("Success")), Label(S("All checks passed.")), UI::AlertOptions{}.Success());
            if (g->WarningVisible)
            {
                if (UI::Alert(S("alert_warning"), Label(S("Warning")), Label(S("Disk space is running low.")),
                        UI::AlertOptions{}.Warning().Dismissible()).Dismissed)
                    g->WarningVisible = false;
            }
            if (g->DangerVisible)
            {
                const UI::AlertResult ar = UI::Alert(S("alert_danger"), Label(S("Error")), Label(S("Upload failed.")),
                    UI::AlertOptions{}.Danger().ActionLabel(Label(S("Retry"))).Dismissible());
                if (ar.ActionActivated) g->RetryCount++;
                if (ar.Dismissed) g->DangerVisible = false;
            }
            if (g->BannerVisible)
            {
                if (UI::Banner(S("banner"), Label(S("Maintenance")), Label(S("Scheduled maintenance tonight at 22:00 UTC.")),
                        UI::AlertOptions{}.Warning().Dismissible()).Dismissed)
                    g->BannerVisible = false;
            }
            UI::BeginContainer(S("alert_actions"), RowOptions());
            UI::Text(S("alert_retries"), FormatCount(S("Retries: %u"), g->RetryCount));
            if (UI::Button(S("alerts_restore"), Label(S("Restore alerts")), UI::ButtonOptions{}.Outline()).Activated())
            {
                g->WarningVisible = true;
                g->DangerVisible = true;
                g->BannerVisible = true;
            }
            UI::EndContainer();
            EndSection();
        }

        void AvatarsSection()
        {
            BeginSection(S("avatars"), S("Avatars"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::Avatar(S("avatar_small"), Label(S("Ada Lovelace")), UI::AvatarOptions{}.Small());
                UI::Avatar(S("avatar_medium"), Label(S("Grace Hopper")));
                UI::Avatar(S("avatar_large"), Label(S("Alan Turing")), UI::AvatarOptions{}.Large());
                UI::Avatar(S("avatar_custom"), Label(S("Linus Torvalds")), UI::AvatarOptions{}.Diameter(UI::Sp(48)));
                UI::Avatar(S("avatar_square"), Label(S("Margaret Hamilton")), UI::AvatarOptions{}.Square());
                UI::Avatar(S("avatar_photo"), Label(S("Photo User")), UI::AvatarOptions{}.Image(g->Photo));
                UI::Avatar(S("avatar_single"), Label(S("LoopUI")));
                UI::Avatar(S("avatar_anonymous"), SString{});
                UI::Avatar(S("avatar_online"), Label(S("Online User")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Online));
                UI::Avatar(S("avatar_away"), Label(S("Away User")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Away));
                UI::Avatar(S("avatar_busy"), Label(S("Busy User")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Busy));
                UI::Avatar(S("avatar_offline"), Label(S("Offline User")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Offline));
                UI::Avatar(S("avatar_presence_large"), Label(S("Large Presence")), UI::AvatarOptions{}.Large().Presence(UI::AvatarPresence::Online));
                UI::Avatar(S("avatar_presence_photo"), Label(S("Photo Presence")), UI::AvatarOptions{}.Image(g->Photo).Presence(UI::AvatarPresence::Busy));
            }
            UI::EndContainer();
            EndSection();
        }

        void ChipsSection()
        {
            BeginSection(S("chips"), S("Chips"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::Chip(S("chip_plain"), Label(S("Plain")));
                UI::Chip(S("chip_icon"), Label(S("Search")), UI::ChipOptions{}.Icon(UI::IconId::Search));
                if (g->ChipRemovable)
                {
                    if (UI::Chip(S("chip_removable"), Label(S("Removable")), UI::ChipOptions{}.Removable()).Removed) g->ChipRemovable = false;
                }
                if (UI::Chip(S("chip_selected"), Label(S("Selected")), UI::ChipOptions{}.Selectable(g->ChipSelected)).Activated())
                    g->ChipSelected = !g->ChipSelected;
                if (UI::Chip(S("chip_unselected"), Label(S("Unselected")), UI::ChipOptions{}.Selectable(g->ChipUnselected)).Activated())
                    g->ChipUnselected = !g->ChipUnselected;
                UI::Chip(S("chip_disabled"), Label(S("Disabled")), UI::ChipOptions{}.Selectable(false).Disabled());
                UI::Chip(S("chip_disabled_selected"), Label(S("Locked")), UI::ChipOptions{}.Selectable(true).Disabled());
                if (!g->ChipRemovable)
                {
                    if (UI::Button(S("chip_restore"), Label(S("Restore chip")), UI::ButtonOptions{}.Small()).Activated()) g->ChipRemovable = true;
                }
            }
            UI::EndContainer();
            EndSection();
        }

        void EmptyStateSection()
        {
            BeginSection(S("empty_states"), S("Empty state"));
            const UI::EmptyStateResult er = UI::EmptyState(S("empty_state"), Label(S("No projects yet")),
                Label(S("Create your first workspace to get started.")),
                UI::EmptyStateOptions{}.Icon(UI::IconId::Folder).ActionLabel(Label(S("New project"))));
            if (er.ActionActivated) g->EmptyClicks++;
            UI::Text(S("empty_action_clicks"), FormatCount(S("Created: %u"), g->EmptyClicks), SecondaryText());
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);

            u8 pixels[32 * 32 * 4];
            for (u32 y = 0; y < 32; y++)
            {
                for (u32 x = 0; x < 32; x++)
                {
                    const u32 idx = (y * 32 + x) * 4;
                    pixels[idx + 0] = (u8)(60 + x * 5);
                    pixels[idx + 1] = (u8)(120 + y * 3);
                    pixels[idx + 2] = 220;
                    pixels[idx + 3] = 255;
                }
            }
            const ::Image::LoadResult res = ::Image::LoadFromPixels(32, 32, 32 * 4, pixels, ::Image::PixelFormat::RGBA8Straight);
            if (res.Succeeded()) g->Photo = res.Image;
        }

        void Build()
        {
            ProgressSection();
            AlertsSection();
            AvatarsSection();
            ChipsSection();
            EmptyStateSection();
        }

        void BuildLayers() {}

        void Shutdown() { ::Image::Release(&g->Photo); }
    }

    const Page FeedbackPage = { S("Feedback"), Initialize, Build, BuildLayers, Shutdown };
}
