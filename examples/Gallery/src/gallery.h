#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"

// What the Gallery's pages share: a section with a title, and a row of components in it.
namespace Gallery
{
    inline SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    inline UI::ElementOptions RowOptions()
    {
        return UI::ElementOptions{}.Width(UI::SizeFill()).Horizontal().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::M));
    }

    inline void BeginSection(const SChar* id, const SChar* title)
    {
        UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Vertical().Gap(UI::Sp(UI::Theme::Spacing::M)));
        UI::Text(S("title"), Label(title), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
    }

    inline void EndSection() { UI::EndContainer(); }

    // Each page initializes once, builds inside the scrolling page while it is shown, and builds
    // its layers every frame after the page, shown or not, for what floats over the window.
    struct Page
    {
        const SChar* Name;
        void (*Initialize)(SArena* permanentArena);
        void (*Build)();
        void (*BuildLayers)();
    };

    extern const Page InputsPage;
    extern const Page OverlaysPage;
    extern const Page LayoutPage;
    extern const Page FeedbackPage;
    extern const Page PickersPage;
}
