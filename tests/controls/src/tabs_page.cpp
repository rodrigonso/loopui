#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct DocTab
        {
            u32 Id = 0;
            SChar Title[32] = {};
        };

        struct State
        {
            UI::Tabs::State* Docs = nullptr;
            UI::Tabs::State* Rail = nullptr;
            DocTab Tabs[32] = {};
            u32 TabCount = 0;
            u32 NextId = 1;
            i32 ActiveDoc = 0;
            i32 ActiveRail = 0;
            bool FolderEffect = true;
            bool InactiveTabDividers = true;
            bool DragShadow = true;
            UI::Tabs::PageTransition Transition = UI::Tabs::PageTransition::None;
            bool RailCollapsed = false;
            SChar Event[64] = {};
        };

        State* g = nullptr;

        void SetEvent(const SChar* text) { SStr_Copy(g->Event, text); }

        void AddTab(const SChar* title)
        {
            if (g->TabCount >= 32) return;
            DocTab& t = g->Tabs[g->TabCount++];
            t.Id = g->NextId++;
            SStr_Copy(t.Title, title);
        }

        void CloseAt(i32 index)
        {
            if (index < 0 || (u32)index >= g->TabCount) return;
            const u32 closedId = g->Tabs[index].Id;
            for (u32 i = (u32)index + 1; i < g->TabCount; i++) g->Tabs[i - 1] = g->Tabs[i];
            g->TabCount--;
            if (g->TabCount == 0) g->ActiveDoc = -1;
            else if (g->ActiveDoc >= (i32)g->TabCount) g->ActiveDoc = (i32)g->TabCount - 1;
            else if (g->ActiveDoc > index) g->ActiveDoc--;
            SChar msg[64];
            SStr_Format(msg, S("Closed %u"), closedId);
            SetEvent(msg);
        }

        void MoveTab(i32 from, i32 to)
        {
            if (from < 0 || to < 0 || (u32)from >= g->TabCount || (u32)to >= g->TabCount || from == to) return;
            const DocTab moved = g->Tabs[from];
            if (from < to)
                for (i32 i = from; i < to; i++) g->Tabs[i] = g->Tabs[i + 1];
            else
                for (i32 i = from; i > to; i--) g->Tabs[i] = g->Tabs[i - 1];
            g->Tabs[to] = moved;
            if (g->ActiveDoc == from) g->ActiveDoc = to;
            else if (from < g->ActiveDoc && g->ActiveDoc <= to) g->ActiveDoc--;
            else if (to <= g->ActiveDoc && g->ActiveDoc < from) g->ActiveDoc++;
            SChar msg[64];
            SStr_Format(msg, S("Moved %d -> %d"), from, to);
            SetEvent(msg);
        }

        void DocumentsSection()
        {
            BeginSection(S("doc_tabs"), S("Document strip"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                if (UI::Toggle::Build(S("folder_effect"), g->FolderEffect, Label(S("Folder effect"))).Toggled)
                    g->FolderEffect = !g->FolderEffect;
                if (UI::Toggle::Build(S("inactive_dividers"), g->InactiveTabDividers, Label(S("Inactive tab dividers"))).Toggled)
                    g->InactiveTabDividers = !g->InactiveTabDividers;
                if (UI::Toggle::Build(S("drag_shadow"), g->DragShadow, Label(S("Drag shadow"))).Toggled)
                    g->DragShadow = !g->DragShadow;
                const SChar* transitions[] = { S("None"), S("Fade"), S("Slide + fade") };
                const i32 picked = Segmented(S("page_transition"), transitions, (i32)g->Transition);
                if (picked >= 0) g->Transition = (UI::Tabs::PageTransition)picked;
            }
            UI::EndContainer();
            UI::Tabs::Item items[32] = {};
            for (u32 i = 0; i < g->TabCount; i++)
                items[i] = { .Label = Label(g->Tabs[i].Title), .StableID = g->Tabs[i].Id, .Closable = true };

            UI::Tabs::Options options = {};
            options.Content.Transition = g->Transition;
            UI::Tabs::Begin(S("documents"), g->Docs, options
                .ShowCoverStrip(g->FolderEffect)
                .ShowInactiveTabDividers(g->InactiveTabDividers)
                .ShowDragShadow(g->DragShadow)
                .ShowCloseButtons()
                .AllowReorder()
                .ShowNewTabButton()
                .CloseOnMiddleClick()
                .Width(UI::SizeFill()));
            UI::Tabs::BeginBar(g->Docs, items, g->TabCount, g->ActiveDoc);
            for (u32 i = 0; i < g->TabCount; ++i)
            {
                if (items[i].StableID > 2)
                {
                    UI::Tabs::BuildItem(g->Docs, i);
                    continue;
                }
                UI::Tabs::BeginItem(g->Docs, i);
                const auto& context = UI::Tabs::GetItemContext(g->Docs);
                const Color tint = items[i].StableID == 1 ? Color(0x00, 0x90, 0xff) : Color(0x30, 0xa4, 0x6c);
                UI::Icon(S("file_icon"), UI::IconId::Document, UI::IconOptions{}.FontColor(tint).FontSize(context.IconSize).FlexShrink(0));
                UI::Text(S("file_title"), items[i].Label, UI::TextOptions{}.FontColor(context.TextColor).TextOverflow(Renderer::TextOverflow::Ellipsis));
                UI::Tabs::EndItem(g->Docs);
            }
            const UI::Tabs::BarResult bar = UI::Tabs::EndBar(g->Docs);

            if (bar.ClickedIndex >= 0 && (u32)bar.ClickedIndex < g->TabCount)
            {
                g->ActiveDoc = bar.ClickedIndex;
                SChar msg[64];
                SStr_Format(msg, S("Selected %u"), g->Tabs[bar.ClickedIndex].Id);
                SetEvent(msg);
            }
            if (bar.ClosedIndex >= 0) CloseAt(bar.ClosedIndex);
            if (bar.NewTabClicked && g->TabCount < 32)
            {
                SChar title[32];
                SStr_Format(title, S("Untitled %u"), g->NextId);
                AddTab(title);
                g->ActiveDoc = (i32)g->TabCount - 1;
                SetEvent(title);
            }
            if (bar.TabsReordered) MoveTab(bar.ReorderFromIndex, bar.ReorderToIndex);

            UI::Tabs::BeginContent(g->Docs, S("doc_content"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M))).Row().Gap(UI::Sp(UI::Theme::Spacing::M)));
            const SChar* activeTitle = (g->ActiveDoc >= 0 && (u32)g->ActiveDoc < g->TabCount) ? g->Tabs[g->ActiveDoc].Title : S("No open document");
            UI::Text(S("active_doc"), Label(activeTitle), UI::TextOptions{}.Bold());
            UI::Text(S("tabs_event"), Label(g->Event[0] ? g->Event : S("Ready")), SecondaryText());
            UI::Tabs::EndContent(g->Docs);
            UI::Tabs::End(g->Docs);
            EndSection();
        }

        void RailSection()
        {
            BeginSection(S("nav_rail"), S("Vertical navigation rail"));
            if (UI::Toggle::Build(S("collapse_rail"), g->RailCollapsed, Label(S("Collapse rail"))).Toggled) g->RailCollapsed = !g->RailCollapsed;

            const SChar* labels[] = { S("Overview"), S("Inbox"), S("Projects"), S("Files"), S("Metrics"), S("Alerts"), S("Team"), S("Billing"),
                S("Logs"), S("Settings") };
            const UI::IconId icons[] = { UI::IconId::Home, UI::IconId::Mail, UI::IconId::Folder, UI::IconId::Document, UI::IconId::Search,
                UI::IconId::Warning, UI::IconId::Checkmark, UI::IconId::Calendar, UI::IconId::Info, UI::IconId::Settings };
            UI::Tabs::Item items[10] = {};
            for (u32 i = 0; i < 10; i++)
                items[i] = { .Label = Label(labels[i]), .StableID = 100 + i, .Icon = icons[i], .Closable = false };

            UI::Tabs::Begin(S("rail"), g->Rail,
                UI::Tabs::Options{}
                    .Orientation(UI::Tabs::Orientation::Vertical)
                    .Collapsed(g->RailCollapsed)
                    .AutoExpandOnHover()
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(UI::Sp(180))));
            const UI::Tabs::BarResult bar = UI::Tabs::BuildBar(g->Rail, items, 10, g->ActiveRail);
            if (bar.ClickedIndex >= 0 && bar.ClickedIndex < 10) g->ActiveRail = bar.ClickedIndex;

            UI::Tabs::BeginContent(g->Rail, S("rail_content"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M))));
            UI::Text(S("active_rail"), Label(labels[(g->ActiveRail >= 0 && g->ActiveRail < 10) ? g->ActiveRail : 0]), UI::TextOptions{}.Bold());
            UI::Tabs::EndContent(g->Rail);
            UI::Tabs::End(g->Rail);
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->Docs = UI::Tabs::MakeState();
            g->Rail = UI::Tabs::MakeState();
            AddTab(S("notes.md"));
            AddTab(S("roadmap.md"));
            AddTab(S("design.md"));
            AddTab(S("release.md"));
        }

        void Build()
        {
            DocumentsSection();
            RailSection();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::Tabs::ReleaseState(g->Docs);
            UI::Tabs::ReleaseState(g->Rail);
        }
    }

    const Page TabsPage = { S("Tabs"), Initialize, Build, BuildLayers, Shutdown };
}
