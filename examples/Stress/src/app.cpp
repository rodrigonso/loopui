#include "loopui/pch.h"
#include "loopui/runtime/app.h"
#include "loopui/ui/components/app_bar.h"
#include "loopui/ui/components/badge.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text.h"

namespace App
{
    namespace
    {
        constexpr u32 c_cardCounts[] = { 10, 50, 200, 500 };
        constexpr u32 c_depths[] = { 0, 2, 4, 6 };

        struct State
        {
            u32 Cards = 10;
            u32 Depth = 2;
        };

        State* g = nullptr;

        SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

        SString Format(const SChar* format, u32 value)
        {
            SChar text[64];
            SStr_Format(text, format, value);
            return Label(text);
        }

        void Choice(const SChar* prefix, u32 value, u32* current)
        {
            UI::ButtonOptions options = UI::ButtonOptions{}.Small();
            if (value == *current) options.Primary();
            if (UI::Button(UI::KeyedID(prefix, value), Format(S("%u"), value), options).Activated()) *current = value;
        }

        void Toolbar()
        {
            UI::BeginContainer(S("toolbar"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::Text(S("cards_label"), Label(S("Cards")));
                for (u32 count : c_cardCounts) Choice(S("cards"), count, &g->Cards);
                UI::Text(S("depth_label"), Label(S("Depth")), UI::TextOptions{}.Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::L))));
                for (u32 depth : c_depths) Choice(S("depth"), depth, &g->Depth);
                UI::Text(S("elements"), Format(S("%u elements"), UI::GetElementPoolCount()),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)).Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::L))));
            }
            UI::EndContainer();
        }

        void Field(u32 index, u32 depth)
        {
            UI::BeginContainer(UI::KeyedID(S("field"), index), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::XS)));
            UI::Icon(S("icon"), UI::IconId::Folder);
            UI::Text(S("name"), Format(S("Field %u"), index), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
            UI::Text(S("value"), Format(S("%u items"), index * 7 + depth));
            UI::EndContainer();
        }

        void Group(u32 index, u32 depth)
        {
            if (depth == 0)
            {
                Field(index, depth);
                return;
            }

            UI::ElementOptions options = UI::ElementOptions{}.Gap(UI::Sp(UI::Theme::Spacing::S)).Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS)));
            if (depth % 2) options.Row().AlignItems(UI::AlignItems::Start);
            else options.Column().BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border)).Border(UI::Border(1)).BorderRadius(UI::BorderRadius(4));
            UI::BeginContainer(UI::KeyedID(S("group"), index), options);
            {
                Field(0, depth);
                Group(1, depth - 1);
                Group(2, depth - 1);
            }
            UI::EndContainer();
        }

        void Card(u32 index)
        {
            UI::BeginContainer(UI::KeyedID(S("card"), index), UI::ElementOptions{}
                                                                  .Width(UI::SizeFill())
                                                                  .Column()
                                                                  .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                                  .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M)))
                                                                  .Border(UI::Border(1))
                                                                  .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Border))
                                                                  .BorderRadius(UI::BorderRadius(8))
                                                                  .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface)));
            {
                UI::BeginContainer(S("header"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    UI::Icon(S("icon"), UI::IconId::Mail);
                    UI::Text(S("title"), Format(S("Card %u"), index), UI::TextOptions{}.Bold());
                    UI::Badge(S("state"), Label(index % 3 ? S("Open") : S("Closed")), index % 3 ? UI::BadgeOptions{}.Accent() : UI::BadgeOptions{});
                    UI::BeginContainer(S("spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
                    UI::EndContainer();
                    UI::Button(S("open"), Label(S("Open")), UI::ButtonOptions{}.Small());
                    UI::Button(S("share"), Label(S("Share")), UI::ButtonOptions{}.Small().Ghost());
                }
                UI::EndContainer();

                UI::Text(S("body"), Label(S("A paragraph that wraps across the card, long enough to take two or three lines at most widths, "
                                            "so that measuring it depends on the width the card is given.")));

                Group(0, g->Depth);

                UI::BeginContainer(S("tags"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    const SChar* tags[] = { S("design"), S("layout"), S("measure"), S("arrange"), S("render") };
                    for (u32 t = 0; t < 5; t++) UI::Badge(UI::KeyedID(S("tag"), t), Label(tags[t]));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    }

    void Configure(Runtime::Config& config) { config.AppName = S("Stress"); }

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        g = SArena_PushAndZeroStruct(permanentArena, State);
        *g = {};
    }

    void Begin() {}

    void Build()
    {
        UI::BeginAppBar(S("app_bar"));
        {
            UI::Text(S("title"), Label(S("Layout stress")));
            UI::AppBarPlatformControls();
        }
        UI::EndAppBar();

        const u16 gutter = UI::Sp(UI::Theme::Spacing::XL);
        UI::BeginContainer(S("page"), UI::ElementOptions{}
                                          .Width(UI::SizeFill())
                                          .Height(UI::SizeFill())
                                          .Column()
                                          .Gap(gutter)
                                          .Padding(UI::Padding((u16)(UI::AppBarHeight() + gutter), gutter, gutter, gutter))
                                          .Overflow(UI::Overflow::Auto));
        {
            Toolbar();
            UI::BeginContainer(S("cards"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            for (u32 i = 0; i < g->Cards; i++) Card(i);
            UI::EndContainer();
        }
        UI::EndContainer();
    }

    void End() {}

    void Shutdown() {}
}
