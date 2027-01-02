#include "loopui/loopui.h"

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

    void Configure(Host::Config& config)
    {
        config.AppName = S("__APP_NAME__");
        config.Automation = Host::AutomationMode::Launch;
    }

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        g = SArena_Push<State>(permanentArena);
    }

    void Begin() {}

    void Build()
    {
        UI::AppBar::Begin(S("app_bar"));
        {
            UI::Text(S("title"), Label(S("__APP_NAME__")));
            UI::AppBar::PlatformControls();
        }
        UI::AppBar::End();

        UI::BeginContainer(S("page"), UI::ElementOptions{}
                                          .Width(UI::SizeFill())
                                          .Height(UI::SizeFill())
                                          .Column()
                                          .JustifyContent(UI::JustifyContent::Center)
                                          .AlignItems(UI::AlignItems::Center)
                                          .Gap(UI::Sp(UI::Theme::Spacing::XL))
                                          .Padding(UI::Padding((u16)UI::ToLogical(UI::AppBar::Height()), 0, 0, 0)));
        {
            SChar count[24];
            SStr_Format(count, S("%lld"), (long long)g->Count);
            UI::Text(S("count"), Label(count), UI::TextOptions{}.FontSize(UI::Em(3.0f)));

            UI::BeginContainer(S("actions"), UI::ElementOptions{}.Row().Gap(UI::Sp(UI::Theme::Spacing::M)));
            {
                if (UI::Button::Build(S("increment"), Label(S("Increment")), UI::Button::Options{}.Primary()).Activated()) ++g->Count;
                if (UI::Button::Build(S("reset"), Label(S("Reset")), UI::Button::Options{}.Disabled(g->Count == 0)).Activated()) g->Count = 0;
            }
            UI::EndContainer();
        }
        UI::EndContainer();
    }

    void End() {}

    void Shutdown() {}
}
