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
        constexpr u32 c_pageCount = sizeof(c_pages) / sizeof(c_pages[0]);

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
                BuildCombo(S("accent"), S("accent_popup"), g->Accent, accents, (u32)UI::Theme::Accent::Count, &accent);
                UI::Settings::SetAccent((UI::Theme::Accent)accent);

                const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                const i32 pickedSize = Segmented(S("size"), sizes, (i32)UI::Settings::GetDefaultComponentSize());
                if (pickedSize >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)pickedSize);

                const SChar* surfaces[] = { S("Solid"), S("Frost"), S("Liquid Glass") };
                const i32 pickedSurface = Segmented(S("surface"), surfaces, (i32)UI::Settings::GetSurfaceAppearance());
                if (pickedSurface >= 0) UI::Settings::SetSurfaceAppearance((UI::SurfaceAppearance)pickedSurface);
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
                                          .Padding(UI::Padding((u16)(UI::AppBar::Height() + gutter), gutter, gutter, gutter))
                                          .Overflow(UI::Overflow::Auto));
        {
            TopBar();
            UI::Divider(S("divider"));
            c_pages[g->Page]->Build();
        }
        UI::EndContainer();

        for (u32 i = 0; i < c_pageCount; i++) c_pages[i]->BuildLayers();
        Controls::BuildDriverPointer(driver, g->Driver);
    }

    void End() {}

    void Shutdown()
    {
        for (u32 i = 0; i < c_pageCount; i++) c_pages[i]->Shutdown();
        UI::ComboBox::ReleaseState(g->Accent);
    }
}
