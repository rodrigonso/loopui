#include "loopui/pch.h"
#include "loopui/host/app.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace App
{
    namespace
    {
        struct State
        {
            i64 Count = 0;
        };

        State* g = nullptr;

        SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }
    }

    void Configure(Host::Config& config) { config.AppName = S("__APP_NAME__"); }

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
            UI::Text(S("title"), Label(S("__APP_NAME__")));
            UI::AppBarPlatformControls();
        }
        UI::EndAppBar();

        UI::BeginContainer(S("page"), UI::ElementOptions{}
                                          .Width(UI::SizeFill())
                                          .Height(UI::SizeFill())
                                          .Column()
                                          .JustifyContent(UI::JustifyContent::Center)
                                          .AlignItems(UI::AlignItems::Center)
                                          .Gap(UI::Sp(UI::Theme::Spacing::XL))
                                          .Padding(UI::Padding(UI::AppBarHeight(), 0, 0, 0)));
        {
            SChar count[24];
            SStr_Format(count, S("%lld"), (long long)g->Count);
            UI::Text(S("count"), Label(count), UI::TextOptions{}.FontSize(UI::Em(3.0f)));

            UI::BeginContainer(S("actions"), UI::ElementOptions{}.Row().Gap(UI::Sp(UI::Theme::Spacing::M)));
            {
                if (UI::Button(S("increment"), Label(S("Increment")), UI::ButtonOptions{}.Primary()).Activated()) ++g->Count;
                if (UI::Button(S("reset"), Label(S("Reset")), UI::ButtonOptions{}.Disabled(g->Count == 0)).Activated()) g->Count = 0;
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }

    void End() {}

    void Shutdown() {}
}
