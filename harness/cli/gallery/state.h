#pragma once
#include "loopui/loopui.h"
#include "loopui/host/host.h"
#include "loopui/renderer/image.h"

namespace Harness::Cli::GalleryApp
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

    inline UI::TextOptions MutedText()
    {
        return UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted));
    }

    inline SString FormatU32(const SChar* fmt, u32 value)
    {
        SChar buf[64];
        SStr_Format(buf, fmt, value);
        return SString_FromCStr(UI::GetArena(), buf);
    }

    inline void SetInputText(UI::TextInput::State* state, const SChar* text)
    {
        UI::TextInput::SetText(state, text, SStr_Length(text));
    }

    inline bool ContainsCI(const SChar* haystack, SString needle)
    {
        return SString_IsEmpty(needle) ||
            SStr_ContainsCountedIgnoreCaseAscii(haystack, SStr_Length(haystack), SString_Cstr(needle), SString_Length(needle));
    }

    void StoryHeader(const SChar* subtitle);

    inline UI::ElementOptions PanelOptions()
    {
        return UI::Chrome::Panel().Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M));
    }

    void BeginStage(const SChar* id, u16 minHeight = 240, bool centered = true);

    inline void EndStage() { UI::EndContainer(); }

    void BeginPlayground(const SChar* id, u16 minHeight = 240);
    void BeginProperties();
    void EndPlayground();

    inline UI::ElementOptions PreviewWidth(u16 width)
    {
        return UI::ElementOptions{}.Width(UI::SizeFill()).MaxWidth(UI::SizePixels(UI::Sp(width)));
    }

    inline void SectionLabel(const SChar* id, const SChar* text)
    {
        UI::Text(id, Label(text), MutedText().FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::Medium));
    }

    inline void BeginControls(UI::ElementOptions options = {})
    {
        UI::BeginContainer(S("story_controls"), options.Column().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(UI::Theme::Spacing::M)));
        UI::Text(S("ctrl_heading"), Label(S("Properties")), UI::TextOptions{}.FontWeight(Renderer::FontWeight::SemiBold));
    }

    inline void EndControls() { UI::EndContainer(); }

    template <u32 N>
    inline i32 Segmented(const SChar* id, const SChar* const (&labels)[N], i32 selected, UI::SegmentedButton::Options opts = {})
    {
        UI::SegmentedButton::Item items[N] = {};
        for (u32 i = 0; i < N; i++) items[i] = { Label(labels[i]) };
        const i32 clicked = UI::SegmentedButton::Build(id, items, N, selected, opts).ClickedIndex;
        return clicked != selected ? clicked : -1;
    }

    inline UI::ComboBox::State* MakeChoice(i32 selected = 0)
    {
        auto* combo = UI::ComboBox::MakeState();
        UI::ComboBox::SetSelectedIndex(combo, selected);
        return combo;
    }

    template <u32 N>
    i32 DropdownChoice(const SChar* id, const SChar* (&labels)[N], UI::ComboBox::State* combo,
        UI::ComboBox::TriggerOptions options = {}, const SChar* popupId = nullptr)
    {
        const i64 selected = UI::ComboBox::SelectedIndex(combo);
        S_FAIL_IF(selected < 0 || selected >= N, S("Invalid Gallery choice"));
        const auto labelAt = [](i64 index, void* context) { return Label(static_cast<const SChar* const*>(context)[index]); };
        UI::ComboBox::BuildTrigger(id, combo, { .ItemCount = N, .LabelAt = labelAt, .LabelContext = labels },
            options.Width(UI::SizeFill()).SelectedLabel(Label(labels[selected])));
        SChar popup[64];
        if (!popupId)
        {
            SStr_Format(popup, S("%s_popup"), id);
            popupId = popup;
        }
        UI::ComboBox::Begin(popupId, combo);
        if (UI::ComboBox::AcceptsContent(combo))
        {
            const i64 last = UI::ComboBox::LastVisibleRow(combo);
            for (i64 i = UI::ComboBox::FirstVisibleRow(combo); i < last && i < N; ++i)
                UI::ComboBox::BuildItem(combo, i, Label(labels[i]));
        }
        const auto result = UI::ComboBox::End(combo);
        return result.SelectionChanged ? (i32)result.SelectedIndex : -1;
    }

    template <u32 N>
    bool ChoiceProperty(const SChar* id, const SChar* label, const SChar* (&labels)[N], UI::ComboBox::State* combo)
    {
        SChar row[64];
        SStr_Format(row, S("%s_row"), id);
        UI::BeginContainer(row, RowOptions());
        UI::Text(S("label"), Label(label), UI::TextOptions{}.Width(UI::SizeFill()));
        UI::BeginContainer(S("value"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(144))).FlexShrink(1));
        const auto previous = UI::ComboBox::SelectedIndex(combo);
        const i32 picked = DropdownChoice(id, labels, combo);
        UI::EndContainer();
        UI::EndContainer();
        return picked >= 0 && picked != previous;
    }

    inline UI::ComponentSize SelectedSize(const UI::ComboBox::State* combo)
    {
        return (UI::ComponentSize)UI::ComboBox::SelectedIndex(combo);
    }

    inline void SizeProperty(const SChar* id, UI::ComboBox::State* combo)
    {
        const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
        ChoiceProperty(id, S("Size"), sizes, combo);
    }

    inline void ToggleProperty(const SChar* id, const SChar* label, bool& value)
    {
        const auto options = UI::Toggle::Options{}.Width(UI::SizeFill())
            .LabelSide(UI::Toggle::LabelSide::Left).Label(UI::TextOptions{}.Width(UI::SizeFill()));
        if (UI::Toggle::Build(id, value, Label(label), options).Toggled) value = !value;
    }

    enum class PageId : u32
    {
        Overview = 0,
        ThemeStudio,

        Text,
        Markdown,
        Icons,

        Button,
        SegmentedButton,
        LinkHotKey,

        Checkbox,
        Switch,
        RadioGroup,

        TextInput,
        FormField,
        NumberField,
        Slider,
        TextEditor,
        TagInput,
        FileDropZone,

        ComboBox,
        MultiSelect,
        TreeSelect,
        DateCalendar,
        TimePicker,
        ColorPicker,

        Tabs,
        SplitView,
        Accordion,
        Card,
        Navigation,
        ToolbarStatus,

        ProgressSpinner,
        AlertBanner,
        BadgeChip,
        Avatar,
        EmptyState,

        Modal,
        Sheet,
        PopoverTooltip,
        Menus,
        Toast,

        ListView,
        ChatView,
        TreeView,
        TableView,
        Desktop,

        CustomShaders,
        Automation,

        Count,
    };

    struct GalleryHost
    {
        UI::Toast::State* Toasts = nullptr;
        void (*Navigate)(PageId page) = nullptr;
    };

    struct DomainModule
    {
        void (*Initialize)(SArena* permanentArena, GalleryHost* host) = nullptr;
        void (*BuildPage)(PageId page) = nullptr;
        void (*BuildLayers)() = nullptr;
        void (*Shutdown)() = nullptr;
    };

    extern const DomainModule AutomationModule;
    extern const DomainModule DesktopModule;
    extern const DomainModule OverviewModule;
    extern const DomainModule FoundationsModule;
    extern const DomainModule DocumentsModule;
    extern const DomainModule ChatModule;
    extern const DomainModule ControlsModule;
    extern const DomainModule InputsModule;
    extern const DomainModule PickersModule;
    extern const DomainModule LayoutModule;
    extern const DomainModule FeedbackModule;
    extern const DomainModule OverlaysModule;
    extern const DomainModule ShadersModule;

    void BuildSettingsForm(bool narrow);
    const SChar* PageName(PageId id);
    void BuildWindowMaterialControls(UI::WindowMaterial material);
    void BuildSurfaceMaterialPicker(const SChar* id, UI::ComboBox::State* combo = nullptr);
    void OnAutomationAction(const Host::AutomationAction& action);
    Host::Config CreateConfig();
}
