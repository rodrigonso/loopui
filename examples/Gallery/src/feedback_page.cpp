#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/alert.h"
#include "loopui/ui/components/avatar.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/chip.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/empty_state.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/progress.h"
#include "loopui/ui/components/text/tag_input.h"
#include "loopui/ui/theme.h"

// Progress, alerts, avatars, empty states, chips and tag input: what tells a person how
// things stand, and the small pieces that label and collect.
namespace Gallery
{
    namespace
    {
        struct State
        {
            UI::TagInput::State* Tags;
            UI::TagInput::State* LockedTags;
            ::Image::Handle Photo;
            f32 Progress;
            u32 Retries;
            bool PhotoMade;
            bool WarningDismissed;
            bool DangerDismissed;
            bool BannerDismissed;
            bool DraftRemoved;
            bool OpenSelected;
            bool MineSelected;
        };

        State* g = nullptr;

        void AddTag(UI::TagInput::State* tags, const SChar* text) { UI::TagInput::Add(tags, text, SStr_Length(text)); }

        // A row as tall as its tallest item, so rows keep their height when the page scrolls.
        UI::ElementOptions Row() { return RowOptions().Height(UI::SizeFit()); }

        UI::ElementOptions ColumnOptions(u16 gap)
        {
            return UI::ElementOptions{}.Width(UI::SizeFill()).Vertical().Gap(UI::Sp(gap));
        }

        // No picture ships with the Gallery, so the photo avatar shows a gradient painted between
        // two accent swatches the first time it builds.
        ::Image::Handle Photo()
        {
            if (g->PhotoMade) return g->Photo;
            g->PhotoMade = true;
            constexpr u32 side = 64;
            const Color from = UI::Theme::GetAccentSwatch(UI::Theme::Accent::Violet).Fill;
            const Color to = UI::Theme::GetAccentSwatch(UI::Theme::Accent::Amber).Fill;
            u8* pixels = (u8*)SArena_Alloc(UI::GetArena(), side * side * 4, 4);
            for (u32 y = 0; y < side; y++)
            {
                for (u32 x = 0; x < side; x++)
                {
                    const Color c = Color::Lerp(from, to, (f32)(x + y) / (f32)(2 * side - 2));
                    u8* p = pixels + (y * side + x) * 4;
                    p[0] = c.R;
                    p[1] = c.G;
                    p[2] = c.B;
                    p[3] = 255;
                }
            }
            const ::Image::LoadResult loaded = ::Image::LoadFromPixels(side, side, side * 4, pixels, ::Image::PixelFormat::RGBA8Straight);
            if (loaded.Succeeded()) g->Photo = loaded.Image;
            return g->Photo;
        }

        void Progress()
        {
            BeginSection(S("progress"), S("Progress"));
            UI::BeginContainer(S("bars"), Row());
            {
                UI::ProgressBar(S("progress_0"), 0.0f);
                UI::ProgressBar(S("progress_35"), 0.35f);
                UI::ProgressBar(S("progress_100"), 1.0f);
                UI::ProgressBar(S("progress_indeterminate"), 0.0f, UI::ProgressOptions{}.Indeterminate());
            }
            UI::EndContainer();
            UI::BeginContainer(S("tones"), Row());
            {
                UI::ProgressBar(S("progress_success"), 0.6f, UI::ProgressOptions{}.Success());
                UI::ProgressBar(S("progress_warning"), 0.6f, UI::ProgressOptions{}.Warning());
                UI::ProgressBar(S("progress_danger"), 0.6f, UI::ProgressOptions{}.Danger());
            }
            UI::EndContainer();
            UI::BeginContainer(S("rings"), Row());
            {
                UI::ProgressRing(S("ring_0"), 0.0f);
                UI::ProgressRing(S("ring_35"), 0.35f);
                UI::ProgressRing(S("ring_100"), 1.0f);
                UI::ProgressRing(S("ring_indeterminate"), 0.0f, UI::ProgressOptions{}.Indeterminate());
                UI::ProgressRing(S("ring_success"), 0.6f, UI::ProgressOptions{}.Success());
                UI::ProgressRing(S("ring_warning"), 0.6f, UI::ProgressOptions{}.Warning());
                UI::ProgressRing(S("ring_danger"), 0.6f, UI::ProgressOptions{}.Danger());
            }
            UI::EndContainer();
            // A value that moves, to see a determinate change animate.
            UI::BeginContainer(S("live"), Row());
            {
                if (UI::Button(S("progress_step"), Label(S("Advance"))).Activated()) g->Progress = g->Progress >= 1.0f ? 0.0f : g->Progress + 0.25f;
                UI::ProgressRing(S("ring_live"), g->Progress);
                UI::ProgressBar(S("progress_live"), g->Progress);
            }
            UI::EndContainer();
            EndSection();
        }

        void Alerts()
        {
            BeginSection(S("alerts"), S("Alerts"));
            UI::BeginContainer(S("stack"), ColumnOptions(UI::Theme::Spacing::S));
            {
                UI::Alert(S("alert_info"), Label(S("Update available")), Label(S("Version 2.4 installs the next time the app restarts.")),
                    UI::AlertOptions{}.Info());
                UI::Alert(S("alert_success"), Label(S("Changes saved")), Label(S("Everything is synced to your account.")),
                    UI::AlertOptions{}.Success());
                if (!g->WarningDismissed)
                {
                    const UI::AlertResult warning = UI::Alert(S("alert_warning"), Label(S("Storage almost full")),
                        Label(S("You have used 90% of your space. Remove old files or move to a larger plan to keep syncing.")),
                        UI::AlertOptions{}.Warning().Dismissible());
                    if (warning.Dismissed) g->WarningDismissed = true;
                }
                if (!g->DangerDismissed)
                {
                    SChar message[96];
                    if (g->Retries == 0) SStr_Format(message, S("The server could not be reached."));
                    else if (g->Retries == 1) SStr_Format(message, S("The server could not be reached. Tried again once."));
                    else SStr_Format(message, S("The server could not be reached. Tried again %u times."), g->Retries);
                    const UI::AlertResult danger = UI::Alert(S("alert_danger"), Label(S("Sync failed")), Label(message),
                        UI::AlertOptions{}.Danger().ActionLabel(Label(S("Retry"))).Dismissible());
                    if (danger.ActionActivated) g->Retries++;
                    if (danger.Dismissed) g->DangerDismissed = true;
                }
            }
            UI::EndContainer();
            if (!g->BannerDismissed)
            {
                const UI::AlertResult banner = UI::Banner(S("banner"), Label(S("Scheduled maintenance")),
                    Label(S("The service is read only on Sunday from 02:00 to 04:00 UTC.")), UI::AlertOptions{}.Info().Dismissible());
                if (banner.Dismissed) g->BannerDismissed = true;
            }
            if (g->WarningDismissed || g->DangerDismissed || g->BannerDismissed)
            {
                if (UI::Button(S("alerts_restore"), Label(S("Show dismissed alerts")), UI::ButtonOptions{}.Ghost()).Activated())
                {
                    g->WarningDismissed = false;
                    g->DangerDismissed = false;
                    g->BannerDismissed = false;
                }
            }
            EndSection();
        }

        void Avatars()
        {
            BeginSection(S("avatars"), S("Avatars"));
            UI::BeginContainer(S("sizes"), Row());
            {
                UI::Avatar(S("avatar_small"), Label(S("Ada Lovelace")), UI::AvatarOptions{}.Small());
                UI::Avatar(S("avatar_medium"), Label(S("Grace Hopper")));
                UI::Avatar(S("avatar_large"), Label(S("Alan Mathison Turing")), UI::AvatarOptions{}.Large());
                UI::Avatar(S("avatar_custom"), Label(S("Edsger Dijkstra")), UI::AvatarOptions{}.Diameter(UI::Sp(56)));
                UI::Avatar(S("avatar_square"), Label(S("Platform team")), UI::AvatarOptions{}.Square());
                UI::Avatar(S("avatar_photo"), Label(S("Margaret Hamilton")), UI::AvatarOptions{}.Image(Photo()));
                UI::Avatar(S("avatar_single"), Label(S("linus")));
                UI::Avatar(S("avatar_anonymous"), Label(S("")));
            }
            UI::EndContainer();
            UI::BeginContainer(S("presence"), Row());
            {
                UI::Avatar(S("avatar_online"), Label(S("Barbara Liskov")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Online));
                UI::Avatar(S("avatar_away"), Label(S("Ken Thompson")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Away));
                UI::Avatar(S("avatar_busy"), Label(S("Frances Allen")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Busy));
                UI::Avatar(S("avatar_offline"), Label(S("Donald Knuth")), UI::AvatarOptions{}.Presence(UI::AvatarPresence::Offline));
                UI::Avatar(S("avatar_presence_large"), Label(S("Radia Perlman")),
                    UI::AvatarOptions{}.Large().Presence(UI::AvatarPresence::Online));
                UI::Avatar(S("avatar_presence_photo"), Label(S("Margaret Hamilton")),
                    UI::AvatarOptions{}.Large().Image(Photo()).Presence(UI::AvatarPresence::Busy));
            }
            UI::EndContainer();
            EndSection();
        }

        void EmptyStates()
        {
            BeginSection(S("empty_states"), S("Empty state"));
            UI::BeginContainer(S("empty_frame"), UI::Chrome::Surface(UI::Chrome::SurfaceRole::Panel).Width(UI::SizeFill()).Vertical());
            {
                UI::EmptyState(S("empty_state"), Label(S("No projects yet")),
                    Label(S("Projects keep related notes and files together. Create one to get started.")),
                    UI::EmptyStateOptions{}.Icon(UI::IconId::Folder).ActionLabel(Label(S("New project"))));
            }
            UI::EndContainer();
            EndSection();
        }

        void Chips()
        {
            BeginSection(S("chips"), S("Chips"));
            UI::BeginContainer(S("row"), Row().Wrap().CrossGap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::Chip(S("chip_plain"), Label(S("Design")));
                UI::Chip(S("chip_icon"), Label(S("Team")), UI::ChipOptions{}.Icon(UI::IconId::People));
                if (!g->DraftRemoved)
                {
                    if (UI::Chip(S("chip_removable"), Label(S("Draft")), UI::ChipOptions{}.Icon(UI::IconId::Tag).Removable()).Removed)
                        g->DraftRemoved = true;
                }
                const UI::ChipResult open = UI::Chip(S("chip_selected"), Label(S("Open")), UI::ChipOptions{}.Selectable(g->OpenSelected));
                if (open.Toggled) g->OpenSelected = open.Selected;
                const UI::ChipResult mine = UI::Chip(S("chip_unselected"), Label(S("Assigned to me")), UI::ChipOptions{}.Selectable(g->MineSelected));
                if (mine.Toggled) g->MineSelected = mine.Selected;
                UI::Chip(S("chip_disabled"), Label(S("Archived")), UI::ChipOptions{}.Disabled());
                UI::Chip(S("chip_disabled_selected"), Label(S("Locked")), UI::ChipOptions{}.Selectable(true).Disabled());
                if (g->DraftRemoved && UI::Button(S("chip_restore"), Label(S("Restore chip")), UI::ButtonOptions{}.Ghost()).Activated())
                    g->DraftRemoved = false;
            }
            UI::EndContainer();
            EndSection();
        }

        void Tags()
        {
            BeginSection(S("tag_inputs"), S("Tag input"));
            const UI::Size width = UI::SizePixels(UI::Sp(420));
            UI::TagInput::Build(S("tags"), g->Tags, UI::TagInput::Options{}.Placeholder(S("Add a tag")).Width(width));
            UI::TagInput::Build(S("tags_disabled"), g->LockedTags, UI::TagInput::Options{}.Disabled().Width(width));
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_PushAndZeroStruct(permanentArena, State);
            g->Progress = 0.5f;
            g->OpenSelected = true;
            g->Tags = UI::TagInput::MakeState(permanentArena, 16, 32);
            const SChar* tags[] = { S("design"), S("research"), S("accessibility"), S("motion") };
            for (const SChar* tag : tags) AddTag(g->Tags, tag);
            g->LockedTags = UI::TagInput::MakeState(permanentArena, 4, 32);
            AddTag(g->LockedTags, S("release"));
            AddTag(g->LockedTags, S("2.4"));
        }

        void Build()
        {
            Progress();
            Alerts();
            Avatars();
            EmptyStates();
            Chips();
            Tags();
        }

        void BuildLayers() {}
    }

    const Page FeedbackPage = { S("Feedback"), Initialize, Build, BuildLayers };
}
