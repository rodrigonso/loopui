#pragma once
#include "loopui/loopui.h"

namespace Controls
{
    inline SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    inline UI::ElementOptions RowOptions()
    {
        return UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center).Gap(UI::Sp(UI::Theme::Spacing::M));
    }

    inline UI::ElementOptions WrapRowOptions()
    {
        return RowOptions().FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::S));
    }

    inline UI::TextOptions SecondaryText()
    {
        return UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary));
    }

    inline SString FormatCount(const SChar* fmt, u32 n)
    {
        SChar buf[64];
        SStr_Format(buf, fmt, n);
        return SString_FromCStr(UI::GetArena(), buf);
    }

    inline void SetInputText(UI::TextInput::State* state, const SChar* text) { UI::TextInput::SetText(state, text, SStr_Length(text)); }
    inline void SetEditorText(UI::TextEditor::State* state, const SChar* text) { UI::TextEditor::SetText(state, text, SStr_Length(text)); }

    inline void BeginSection(const SChar* id, const SChar* title)
    {
        UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
        UI::Text(S("title"), Label(title), SecondaryText());
    }

    inline void EndSection() { UI::EndContainer(); }

    template <u32 N>
    inline i32 Segmented(const SChar* id, const SChar* const (&labels)[N], i32 active)
    {
        UI::SegmentedButton::Item items[N] = {};
        for (u32 i = 0; i < N; i++) items[i] = { Label(labels[i]) };
        const i32 clicked = UI::SegmentedButton::Build(id, items, N, active).ClickedIndex;
        return clicked != active ? clicked : -1;
    }

    inline bool BuildCombo(const SChar* id, const SChar* popupId, UI::ComboBox::State* combo,
        const SChar* const* labels, u32 count, i64* selected, UI::ComboBox::TriggerOptions options = {})
    {
        UI::ComboBox::SetSelectedIndex(combo, *selected);
        const auto labelAt = [](i64 index, void* context) { return SString_FromCStr(UI::GetArena(), ((const SChar* const*)context)[index]); };
        UI::ComboBox::BuildTrigger(id, combo, { .ItemCount = (i64)count, .LabelAt = labelAt, .LabelContext = (void*)labels },
            options.SelectedLabel(Label(*selected >= 0 ? labels[*selected] : S(""))).Width(UI::SizePixels(UI::Sp(160))));
        UI::ComboBox::Begin(popupId, combo);
        if (UI::ComboBox::AcceptsContent(combo))
        {
            const i64 last = UI::ComboBox::LastVisibleRow(combo);
            for (i64 i = UI::ComboBox::FirstVisibleRow(combo); i < last && i < (i64)count; i++)
                UI::ComboBox::BuildItem(combo, i, Label(labels[i]));
        }
        const UI::ComboBox::Result result = UI::ComboBox::End(combo);
        if (!result.SelectionChanged || result.SelectedIndex < 0) return false;
        *selected = result.SelectedIndex;
        return true;
    }

    struct Page
    {
        const SChar* Name;
        void (*Initialize)(SArena* permanentArena);
        void (*Build)();
        void (*BuildLayers)();
        void (*Shutdown)();
    };

    extern const Page CorePage;
    extern const Page InputsPage;
    extern const Page OverlaysPage;
    extern const Page PickersPage;
    extern const Page LayoutPage;
    extern const Page FeedbackPage;
    extern const Page TabsPage;
    extern const Page CollectionsPage;
    extern const Page StressPage;
}
