#include "loopui/loopui.h"
#include "controls.h"
#include "automation.h"

namespace App
{
    namespace
    {
        using Controls::BuildCombo;
        using Controls::Label;
        using Controls::RowOptions;
        using Controls::Segmented;
        using Controls::WrapRowOptions;

        struct State
        {
            UI::ComboBox::State* Accent = nullptr;
            UI::ComboBox::State* AgentSpeed = nullptr;
            Controls::PermissionDialog Permission;
            i64 SpeedIndex = 0;
            i32 Page = 0;
            Controls::DriverFeedback Driver;
        };

        State* g = nullptr;

        const Controls::Page* const c_pages[] = {
            &Controls::CorePage,
            &Controls::InputsPage,
            &Controls::OverlaysPage,
            &Controls::PickersPage,
            &Controls::LayoutPage,
            &Controls::FeedbackPage,
            &Controls::TabsPage,
            &Controls::CollectionsPage,
            &Controls::StressPage,
        };
        constexpr u32 c_pageCount = LoopUI::ArrayCount(c_pages);

        void TopBar()
        {
            UI::BeginContainer(S("appearance"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                const SChar* themes[] = { S("Dark"), S("Light") };
                const i32 pickedTheme = Segmented(S("theme"), themes, UI::Settings::IsEffectiveThemeDark() ? 0 : 1);
                if (pickedTheme >= 0) UI::Settings::SetTheme(pickedTheme == 0 ? UI::Theme::Dark : UI::Theme::Light);

                const SChar* accents[(u32)UI::Theme::Accent::Count] = {};
                for (u32 i = 0; i < (u32)UI::Theme::Accent::Count; i++) accents[i] = UI::Theme::AccentName((UI::Theme::Accent)i);
                i64 accent = (i64)UI::Settings::GetAccent();
                if (BuildCombo(S("accent"), S("accent_popup"), g->Accent, accents, LoopUI::ArrayCount(accents), &accent))
                    UI::Settings::SetAccent((UI::Theme::Accent)accent);

                const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                const i32 pickedSize = Segmented(S("size"), sizes, (i32)UI::Settings::GetDefaultComponentSize());
                if (pickedSize >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)pickedSize);

                const SChar* surfaces[] = { S("Solid"), S("Frost"), S("Glass") };
                const i32 pickedSurface = Segmented(S("surface"), surfaces, (i32)UI::Settings::GetSurfaceMaterial());
                if (pickedSurface >= 0) UI::Settings::SetSurfaceMaterial((UI::SurfaceMaterial)pickedSurface);

                UI::BeginContainer(S("window"), RowOptions().Width(UI::SizeFit()));
                {
                    UI::Text(S("label"), Label(S("Window")), Controls::SecondaryText());
                    constexpr const SChar* backdrops[] = { S("Solid"), S("Subtle"), S("Layered"), S("Frost") };
                    const i32 picked = Segmented(S("backdrop"), backdrops, (i32)UI::Settings::GetWindowMaterial());
                    if (picked >= 0) UI::Settings::SetWindowMaterial((UI::WindowMaterial)picked);
                }
                UI::EndContainer();

                constexpr const SChar* speeds[] = { S("Agent: Instant"), S("Agent: Fast"), S("Agent: Normal"), S("Agent: Slow") };
                constexpr u32 delaysMs[] = { 0, 150, 300, 600 };
                static_assert(LoopUI::ArrayCount(speeds) == LoopUI::ArrayCount(delaysMs));
                if (BuildCombo(S("agent_speed"), S("agent_speed_popup"), g->AgentSpeed, speeds, LoopUI::ArrayCount(speeds), &g->SpeedIndex))
                    Host::SetAutomationActionDelay(delaysMs[g->SpeedIndex]);
            }
            UI::EndContainer();

            UI::BeginContainer(S("pages"), RowOptions());
            {
                const SChar* pages[c_pageCount] = {};
                for (u32 i = 0; i < c_pageCount; i++) pages[i] = c_pages[i]->Name;
                const i32 picked = Segmented(S("page_nav"), pages, g->Page);
                if (picked >= 0) g->Page = picked;
            }
            UI::EndContainer();
            UI::EndContainer();
        }
    }

    void Configure(Host::Config& config)
    {
        config.AppName = S("Controls");
        config.Automation = Host::AutomationMode::Attach;
        config.OnAutomationAction = [](const Host::AutomationAction& action) { g->Driver.OnAction(action); };
    }

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        g = SArena_Push<State>(permanentArena);
        g->Accent = UI::ComboBox::MakeState();
        g->AgentSpeed = UI::ComboBox::MakeState();
        g->Permission.Dialog = UI::Modal::MakeState();
        Host::SetAutomationPermissionMode(Host::AutomationPermissionMode::AppPrompt);
        for (u32 i = 0; i < c_pageCount; i++) c_pages[i]->Initialize(permanentArena);
    }

    void Begin() {}

    void Build()
    {
        const auto driver = Host::GetAutomationState();
        UI::AppBar::Options bar;
        bar.Content.Gap(UI::Sp(UI::Theme::Spacing::M));
        UI::AppBar::Begin(S("app_bar"), bar);
        {
            UI::Text(S("title"), Label(S("Controls")));
            Controls::BuildSharingStatus(driver, g->Driver);
            UI::AppBar::PlatformControls();
        }
        UI::AppBar::End();

        const u16 gutter = UI::Sp(UI::Theme::Spacing::XL);
        UI::BeginContainer(S("page"), UI::ElementOptions{}
                                          .Width(UI::SizeFill())
                                          .Height(UI::SizeFill())
                                          .Column()
                                          .Gap(UI::Sp(UI::Theme::Spacing::L))
                                          .Padding(UI::Padding((u16)(UI::ToLogical(UI::AppBar::Height()) + gutter), gutter, gutter, gutter))
                                          .Overflow(UI::Overflow::Auto));
        {
            TopBar();
            UI::Divider(S("divider"));
            c_pages[g->Page]->Build();
        }
        UI::EndContainer();

        for (u32 i = 0; i < c_pageCount; i++) c_pages[i]->BuildLayers();
        g->Permission.Build(driver.PendingRequest);
        Controls::BuildDriverPointer(driver, g->Driver);
    }

    void End() {}

    void Shutdown()
    {
        for (u32 i = 0; i < c_pageCount; i++) c_pages[i]->Shutdown();
        UI::ComboBox::ReleaseState(g->Accent);
        UI::ComboBox::ReleaseState(g->AgentSpeed);
        UI::Modal::ReleaseState(g->Permission.Dialog);
    }
}
