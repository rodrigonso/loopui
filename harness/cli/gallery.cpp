#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/host/host.h"
#include "loopui/loopui.h"
#if defined(__APPLE__)
#include "loopui_gallery_icon.h"
#endif

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

        void Build()
        {
            UI::BeginAppBar(S("app_bar"));
            {
                UI::Text(S("title"), Label(S("LoopUI Gallery")));
                UI::AppBarPlatformControls();
            }
            UI::EndAppBar();

            UI::BeginContainer(S("page"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .Height(UI::SizeFill())
                                              .Column()
                                              .JustifyContent(UI::JustifyContent::Center)
                                              .AlignItems(UI::AlignItems::Center)
                                              .Padding(UI::Padding(UI::AppBarHeight(), 0, 0, 0)));
            {
                UI::Text(S("heading"), Label(S("LoopUI Gallery")));
            }
            UI::EndContainer();
        }

        int RunGallery(const Platform::Arguments& arguments)
        {
            Reset();
            if (!Parse(arguments, Bit(OForeground), 0, 0)) return Usage();
            if (!Has(OForeground)) return RelaunchDetached(arguments, false);

            Host::Config config = {};
            config.AppName = S("LoopUI Gallery");
            config.LogName = S("loopui-gallery");
#if defined(_WIN32)
            config.AppIconResource = S("LOOPUI_GALLERY_ICON");
#elif defined(__APPLE__)
            config.AppIconPng = g_loopui_gallery_icon_png;
            config.AppIconPngSize = (u32)sizeof(g_loopui_gallery_icon_png);
#endif
            config.Build = Build;
            return Host::RunWindow(config);
        }
    }
}

namespace Harness::Cli
{
    int Gallery(const Platform::Arguments& arguments) { return GalleryApp::RunGallery(arguments); }
}
