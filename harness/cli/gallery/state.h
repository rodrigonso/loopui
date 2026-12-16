#pragma once
#include "loopui/loopui.h"
#include "loopui/host/host.h"
#include "loopui/platform/image/image.h"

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
        const u32 nLen = SString_Length(needle);
        if (nLen == 0) return true;
        const SChar* n = SString_Cstr(needle);
        const u32 hLen = SStr_Length(haystack);
        if (nLen > hLen) return false;
        for (u32 i = 0; i <= hLen - nLen; i++)
        {
            bool match = true;
            for (u32 j = 0; j < nLen; j++)
            {
                SChar a = haystack[i + j];
                SChar b = n[j];
                if (a >= S('A') && a <= S('Z')) a = (SChar)(a + 32);
                if (b >= S('A') && b <= S('Z')) b = (SChar)(b + 32);
                if (a != b)
                {
                    match = false;
                    break;
                }
            }
            if (match) return true;
        }
        return false;
    }

    inline void StoryHeader(const SChar* category, const SChar* title, const SChar* subtitle)
    {
        UI::BeginContainer(S("story_header"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
        UI::Text(S("eyebrow"), Label(category),
            UI::TextOptions{}
                .FontSize(UI::Em(UI::Theme::Type::Caption))
                .FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent))
                .FontWeight(Renderer::FontWeight::Medium));
        UI::Text(S("title"), Label(title),
            UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Title)).FontWeight(Renderer::FontWeight::SemiBold));
        UI::Text(S("subtitle"), Label(subtitle), SecondaryText());
        UI::EndContainer();
    }

    inline void BeginStage(const SChar* id, u16 minHeight = 240, bool centered = true)
    {
        UI::ElementOptions opts = UI::ElementOptions{}
                                      .Width(UI::SizeFill())
                                      .MinHeight(UI::SizePixels(UI::Sp(minHeight)))
                                      .Column()
                                      .Gap(UI::Sp(UI::Theme::Spacing::M))
                                      .Padding(UI::Padding(UI::Sp(32)))
                                      .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                      .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                      .Border(UI::Border(1))
                                      .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle));
        if (centered) opts = opts.AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
        UI::BeginContainer(id, opts);
    }

    inline void EndStage() { UI::EndContainer(); }

    inline void SectionLabel(const SChar* id, const SChar* text)
    {
        UI::Text(id, Label(text), MutedText().FontSize(UI::Em(UI::Theme::Type::Caption)).FontWeight(Renderer::FontWeight::Medium));
    }

    inline void BeginControls(const SChar* id = S("story_controls"))
    {
        UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(UI::Theme::Spacing::M)));
        SectionLabel(S("ctrl_heading"), S("CONTROLS"));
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

    inline void SurfacePicker(const SChar* id)
    {
        const SChar* choices[] = { S("Solid"), S("Frost"), S("Liquid Glass") };
        const i32 picked = Segmented(id, choices, (i32)UI::Settings::GetSurfaceAppearance());
        if (picked >= 0) UI::Settings::SetSurfaceAppearance((UI::SurfaceAppearance)picked);
    }

    enum class PageId : u32
    {
        Overview = 0,
        ThemeStudio,

        Text,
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
        TreeView,
        TableView,
        Desktop,

        CustomShaders,

        Count,
    };

    struct GalleryHost
    {
        UI::Toast::State* Toasts = nullptr;
        ::Image::Handle Logo = {};
        void (*Navigate)(PageId page) = nullptr;
    };

    struct PageMeta
    {
        PageId Id;
        const SChar* Name;
        const SChar* Group;
    };

    struct DomainModule
    {
        void (*Initialize)(SArena* permanentArena, GalleryHost* host) = nullptr;
        void (*BuildPage)(PageId page) = nullptr;
        void (*BuildLayers)() = nullptr;
        void (*Shutdown)() = nullptr;
    };

    extern const DomainModule DesktopModule;
    extern const DomainModule OverviewModule;
    extern const DomainModule FoundationsModule;
    extern const DomainModule ControlsModule;
    extern const DomainModule InputsModule;
    extern const DomainModule PickersModule;
    extern const DomainModule LayoutModule;
    extern const DomainModule FeedbackModule;
    extern const DomainModule OverlaysModule;
    extern const DomainModule ShadersModule;

    Host::Config CreateConfig();
}
