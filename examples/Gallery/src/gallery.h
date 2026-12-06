#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace Gallery
{
    inline SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    inline UI::ElementOptions RowOptions()
    {
        return UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::M));
    }

    inline void BeginSection(const SChar* id, const SChar* title)
    {
        UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
        UI::Text(S("title"), Label(title), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
    }

    inline void EndSection() { UI::EndContainer(); }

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
    extern const Page TabsPage;
    extern const Page CollectionsPage;
}
