#include "loopui/loopui.h"
#include "gallery.h"

namespace Gallery
{
    namespace
    {
        constexpr u32 c_maxDocuments = 40;
        constexpr u32 c_railCount = 6;

        struct State
        {
            UI::Tabs::State* Documents = nullptr;
            UI::Tabs::State* Rail = nullptr;
            u32 Ids[c_maxDocuments] = {};
            u32 Count = 0;
            u32 NextId = 1;
            i32 Active = 0;
            i32 RailActive = 0;
            bool Collapsed = false;
            SChar LastEvent[96] = {};
        };

        State* p = nullptr;

        Color MutedText() { return UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted); }

        void Initialize(SArena* permanentArena)
        {
            p = SArena_PushAndZeroStruct(permanentArena, State);
            *p = {};
            p->Documents = UI::Tabs::MakeState();
            p->Rail = UI::Tabs::MakeState();
            for (u32 i = 0; i < 4; i++) p->Ids[p->Count++] = p->NextId++;
        }

        void Move(i32 from, i32 to)
        {
            const u32 moved = p->Ids[from];
            for (i32 i = from; i < to; i++) p->Ids[i] = p->Ids[i + 1];
            for (i32 i = from; i > to; i--) p->Ids[i] = p->Ids[i - 1];
            p->Ids[to] = moved;
        }

        void ApplyDocumentEvents(const UI::Tabs::BarResult& bar)
        {
            const u32 activeId = p->Count ? p->Ids[p->Active] : 0;
            if (bar.ClickedIndex >= 0)
            {
                p->Active = bar.ClickedIndex;
                SStr_Format(p->LastEvent, S("Selected document %u"), p->Ids[p->Active]);
            }
            if (bar.TabsReordered)
            {
                Move(bar.ReorderFromIndex, bar.ReorderToIndex);
                for (u32 i = 0; i < p->Count; i++)
                    if (p->Ids[i] == activeId) p->Active = (i32)i;
                SStr_Format(p->LastEvent, S("Moved document %u to position %d"), p->Ids[bar.ReorderToIndex], bar.ReorderToIndex + 1);
            }
            if (bar.ClosedIndex >= 0)
            {
                const u32 closed = p->Ids[bar.ClosedIndex];
                for (u32 i = (u32)bar.ClosedIndex; i + 1 < p->Count; i++) p->Ids[i] = p->Ids[i + 1];
                p->Count--;
                if (bar.ClosedIndex < p->Active || p->Active >= (i32)p->Count) p->Active--;
                if (p->Active < 0) p->Active = 0;
                SStr_Format(p->LastEvent, S("Closed document %u"), closed);
            }
            if (bar.NewTabClicked && p->Count < c_maxDocuments)
            {
                p->Ids[p->Count++] = p->NextId++;
                p->Active = (i32)p->Count - 1;
                SStr_Format(p->LastEvent, S("Opened document %u"), p->Ids[p->Active]);
            }
        }

        void DocumentTabs()
        {
            BeginSection(S("documents_section"), S("Document tabs"));
            SArena* frame = UI::GetArena();
            UI::Tabs::Item items[c_maxDocuments] = {};
            for (u32 i = 0; i < p->Count; i++)
            {
                SChar label[32];
                SStr_Format(label, S("Document %u"), p->Ids[i]);
                items[i].Label = SString_FromCStr(frame, label);
                items[i].StableID = p->Ids[i];
            }

            UI::Tabs::Begin(S("documents"), p->Documents,
                UI::Tabs::Options{}.Height(UI::SizePixels(UI::Sp(180))).ShowCloseButtons().ShowNewTabButton().AllowReorder().CloseOnMiddleClick());
            UI::Tabs::BeginBar(p->Documents, items, p->Count, p->Active);
            const UI::Tabs::BarResult bar = UI::Tabs::EndBar(p->Documents);
            UI::Tabs::BeginContent(p->Documents, S("documents_content"), UI::ElementOptions{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M))));
            {
                SChar body[48];
                if (p->Count) SStr_Format(body, S("Contents of document %u"), p->Ids[p->Active]);
                else SStr_Copy(body, S("No documents open"));
                UI::Text(S("document_body"), SString_FromCStr(frame, body));
            }
            UI::Tabs::EndContent(p->Documents);
            UI::Tabs::End(p->Documents);
            ApplyDocumentEvents(bar);

            UI::Text(S("tabs_event"), SString_FromCStr(frame, p->LastEvent[0] ? p->LastEvent : S("Drag tabs to reorder; scroll when they overflow.")),
                UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Caption)).FontColor(MutedText()));
            EndSection();
        }

        void NavigationRail()
        {
            BeginSection(S("rail_section"), S("Navigation rail"));
            if (UI::Button(S("collapse_rail"), Label(p->Collapsed ? S("Expand rail") : S("Collapse rail"))).Activated()) p->Collapsed = !p->Collapsed;

            SArena* frame = UI::GetArena();
            const SChar* names[c_railCount] = { S("Home"), S("Search"), S("Library"), S("Downloads"), S("Settings"), S("Help") };
            const Icons::Icon icons[c_railCount] = { UI::IconId::Home, UI::IconId::Search, UI::IconId::Folder, UI::IconId::Download, UI::IconId::Settings, UI::IconId::Info };
            UI::Tabs::Item items[c_railCount] = {};
            for (u32 i = 0; i < c_railCount; i++)
            {
                items[i].Label = SString_FromCStr(frame, names[i]);
                items[i].StableID = 100 + i;
                items[i].Icon = icons[i];
                items[i].Closable = false;
            }

            UI::Tabs::Begin(S("rail"), p->Rail,
                UI::Tabs::Options{}.Height(UI::SizePixels(UI::Sp(180))).Orientation(UI::Tabs::Orientation::Vertical).Collapsed(p->Collapsed));
            UI::Tabs::BeginBar(p->Rail, items, c_railCount, p->RailActive);
            const UI::Tabs::BarResult bar = UI::Tabs::EndBar(p->Rail);
            UI::Tabs::BeginContent(p->Rail, S("rail_content"), UI::ElementOptions{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M))));
            UI::Text(S("rail_body"), items[p->RailActive].Label);
            UI::Tabs::EndContent(p->Rail);
            UI::Tabs::End(p->Rail);
            if (bar.ClickedIndex >= 0) p->RailActive = bar.ClickedIndex;
            EndSection();
        }

        void Build()
        {
            DocumentTabs();
            NavigationRail();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::Tabs::ReleaseState(p->Documents);
            UI::Tabs::ReleaseState(p->Rail);
        }
    }

    const Page TabsPage = { S("Tabs"), Initialize, Build, BuildLayers, Shutdown };
}
