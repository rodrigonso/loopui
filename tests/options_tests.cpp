#include "tests/test_common.h"
#include "loopui/host/host_internal.h"
#include "loopui/ui/components/controls/alert.h"
#include "loopui/ui/components/controls/avatar.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/card.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/controls/empty_state.h"
#include "loopui/ui/components/controls/file_drop_zone.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/controls/link.h"
#include "loopui/ui/components/controls/pagination.h"
#include "loopui/ui/components/primitives/progress.h"
#include "loopui/ui/components/controls/radio_group.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/controls/stepper.h"
#include "loopui/ui/components/primitives/spinner.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/grid_view.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"
#include "loopui/ui/components/composites/pickers/date_picker.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/overlays/popover.h"
#include "loopui/ui/components/composites/pickers/time_picker.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/overlays/sheet.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/overlays/toast.h"
#include <stdio.h>
#include <string.h>
#include <type_traits>

namespace
{
    static_assert(!std::is_convertible_v<const SChar*, Font::Family>);

#define OPTIONS(X)                                                                                                                         \
    X(Width, (void)o, o.Width(UI::SizePixels(137)), o.Width(UI::SizePixels(211)))                                                          \
    X(Height, (void)o, o.Height(UI::SizePixels(93)), o.Height(UI::SizePixels(151)))                                                        \
    X(MinWidth, (void)o, o.MinWidth(UI::SizePixels(511)), o.MinWidth(UI::SizePixels(403)))                                                 \
    X(MinHeight, (void)o, o.MinHeight(UI::SizePixels(437)), o.MinHeight(UI::SizePixels(451)))                                              \
    X(MaxWidth, o.Width(UI::SizePixels(300)), o.MaxWidth(UI::SizePixels(110)), o.MaxWidth(UI::SizePixels(170)))                                                   \
    X(MaxHeight, o.Height(UI::SizePixels(300)), o.MaxHeight(UI::SizePixels(110)), o.MaxHeight(UI::SizePixels(170)))                                                 \
    X(Margin, (void)o, o.Margin(UI::Margin(17)), o.Margin(UI::Margin(9)))                                                                  \
    X(FlexGrow, o.Width(UI::SizePixels(100)), o.FlexGrow(3), o.FlexGrow(1))                                                                                     \
    X(AlignSelf, o.Height(UI::SizePixels(50)), o.AlignSelf(UI::AlignSelf::End), o.AlignSelf(UI::AlignSelf::Center))                                             \
    X(Position, (void)o, o.Position(UI::Position::Absolute), o.Position(UI::Position::Relative))                                           \
    X(Offset, o.Position(UI::Position::Absolute), o.Inset(UI::Inset(37, 31)), o.Inset(UI::Inset(11, 5)))                                                          \
    X(Opacity, (void)o, o.Opacity(0.37f), o.Opacity(0.71f))                                                                                \
    X(Disabled, (void)o, o.Disabled(true), o.Disabled(false))                                                                              \
    X(Padding, (void)o, o.Padding(UI::Padding(19)), o.Padding(UI::Padding(3)))                                                             \
    X(Border, o.BorderColor(Color(0x00FF00)), o.Border(UI::Border(5)), o.Border(UI::Border(2)))                                            \
    X(BorderColor, o.Border(UI::Border(5)), o.BorderColor(Color(0x00FF00)), o.BorderColor(Color(0x0000FF)))                                \
    X(BackgroundColor, (void)o, o.BackgroundColor(Color(0xFF00FF)), o.BackgroundColor(Color(0x00FFFF)))                                                            \
    X(BorderRadius, o.BackgroundColor(Color(0xFF00FF)), o.BorderRadius(UI::BorderRadius(21)), o.BorderRadius(UI::BorderRadius(9)))                 \
    X(Shadow, (void)o, o.BoxShadow(Renderer::ShadowStyle{ .ShadowColor = Color(0xFF0000), .BlurRadius = 12.0f, .OffsetY = 6.0f }),                              \
        o.BoxShadow(Renderer::ShadowStyle{ .ShadowColor = Color(0x0000FF), .BlurRadius = 4.0f, .OffsetY = 2.0f }))                                              \
    X(Gap, (void)o, o.Gap(23), o.Gap(47))                                                                                                  \
    X(Direction, (void)o, o.Row(), o.Column())                                                                                    \
    X(JustifyContent, o.Width(UI::SizePixels(400)).Height(UI::SizePixels(300)), o.JustifyContent(UI::JustifyContent::End),                 \
        o.JustifyContent(UI::JustifyContent::Center))                                                                                      \
    X(AlignItems, o.Width(UI::SizePixels(400)).Height(UI::SizePixels(300)), o.AlignItems(UI::AlignItems::End),                             \
        o.AlignItems(UI::AlignItems::Center))                                                                                              \
    X(Overflow, o.Width(UI::SizePixels(30)).Height(UI::SizePixels(12)), o.Overflow(UI::Overflow::Hidden), o.Overflow(UI::Overflow::Scroll)) \
    X(Wrap, o.Row().Width(UI::SizePixels(40)), o.FlexWrap(true), o.FlexWrap(false))                                                                      \
    X(Reverse, (void)o, o.Reverse(true), o.Reverse(false))                                                                                 \
    X(FontColor, (void)o, o.FontColor(Color(0xFF00FF)), o.FontColor(Color(0x00FFFF)))                                                      \
    X(FontSize, (void)o, o.FontSize(41), o.FontSize(27))                                                                                   \
    X(FontFamily, (void)o, o.FontFamily(Font::Monospace), o.FontFamily(Font::Serif))                                                      \
    X(TextOverflow, o.Width(UI::SizePixels(24)), o.TextOverflow(Renderer::TextOverflow::Ellipsis),                                         \
        o.TextOverflow(Renderer::TextOverflow::Visible))                                                                                   \
    X(TextAlign, o.Width(UI::SizePixels(300)), o.TextAlign(Renderer::TextAlign::MiddleRight), o.TextAlign(Renderer::TextAlign::Center))    \
    X(TextWrap, o.Width(UI::SizePixels(24)), o.TextWrap(UI::TextWrap::Wrap), o.TextWrap(UI::TextWrap::NoWrap))                             \
    X(MaxLines, o.Width(UI::SizePixels(24)).TextWrap(UI::TextWrap::Wrap), o.MaxLines(1), o.MaxLines(2))                                    \
    X(LineHeight, (void)o, o.LineHeight(3.5f), o.LineHeight(1.0f))                                                                         \
    X(LetterSpacing, (void)o, o.LetterSpacing(6.0f), o.LetterSpacing(0.0f))                                                                \
    X(Bold, (void)o, o.Bold(true), o.Bold(false))                                                                                          \
    X(FontWeight, (void)o, o.FontWeight(Renderer::FontWeight::Light), o.FontWeight(Renderer::FontWeight::Black))                           \
    X(Italic, (void)o, o.Italic(true), o.Italic(false))                                                                                    \
    X(Underline, (void)o, o.Underline(true), o.Underline(false))                                                                           \
    X(WavyUnderline, (void)o, o.WavyUnderline(true), o.WavyUnderline(false))                                                               \
    X(DashedUnderline, (void)o, o.DashedUnderline(true), o.DashedUnderline(false))                                                         \
    X(Strikethrough, (void)o, o.Strikethrough(true), o.Strikethrough(false))                                                               \
    X(DecorationColor, o.Underline(true), o.DecorationColor(Color::Rgb(0xFF0000)), o.DecorationColor(Color::Rgb(0x00FF00)))                \
    X(DecorationThickness, o.Underline(true), o.DecorationThickness(1.0f), o.DecorationThickness(4.0f))                                    \
    X(Hoverable, (void)o, o.Hoverable(true), o.Hoverable(false))                                                                           \
    X(Clickable, (void)o, o.Clickable(true), o.Clickable(false))                                                                           \
    X(Draggable, (void)o, o.Draggable(true), o.Draggable(false))                                                                           \
    X(Droppable, (void)o, o.Droppable(true), o.Droppable(false))                                                                           \
    X(KeyboardFocusable, (void)o, o.KeyboardFocusable(true), o.KeyboardFocusable(false))                                                   \
    X(KeyboardActivatable, (void)o, o.KeyboardActivatable(true), o.KeyboardActivatable(false))                                             \
    X(Selected, (void)o, o.Selected(true), o.Selected(false))                                                                              \
    X(Size, (void)o, o.Small(), o.Large())

    enum Option : u32
    {
#define X(name, setup, first, second) O_##name,
        OPTIONS(X)
#undef X
        OptionCount,
    };

    constexpr const char* c_optionNames[] = {
#define X(name, setup, first, second) #name,
        OPTIONS(X)
#undef X
    };

    enum Value : u32
    {
        Setup,
        First,
        Second,
    };
    u32 g_option = 0;
    Value g_value = Setup;

    template <typename TOptions> bool Vary(TOptions& o)
    {
        switch (g_option)
        {
#define X(name, setup, first, second)                                                                                                      \
    case O_##name:                                                                                                                         \
        if constexpr (requires { setup; first; })                                                                                            \
        {                                                                                                                                  \
            setup;                                                                                                                         \
            if (g_value == First) first;                                                                                                   \
            if (g_value == Second) second;                                                                                                 \
            return true;                                                                                                                   \
        }                                                                                                                                  \
        else return false;
            OPTIONS(X)
#undef X
        default: return false;
        }
    }

    bool g_offered = true;

    template <typename TOptions> TOptions Options()
    {
        TOptions options = {};
        g_offered = Vary(options);
        return options;
    }

    SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    void* g_state = nullptr;
    void (*g_releaseState)(void*) = nullptr;
    bool g_created = false;

    template <typename TState, void (*Release)(TState*)> TState* State(TState* (*make)())
    {
        g_created = !g_state;
        if (!g_state)
        {
            g_state = make();
            g_releaseState = [](void* state) { Release((TState*)state); };
        }
        return (TState*)g_state;
    }

    struct Component
    {
        const char* Name;
        void (*Build)();
    };

    const Component c_components[] = {
        { "Text", [] { UI::Text(S("c"), Label(S("Some text to lay out")), Options<UI::TextOptions>()); } },
        { "Icon", [] { UI::Icon(S("c"), UI::IconId::Save, Options<UI::IconOptions>()); } },
        { "Divider", [] { UI::Divider(S("c"), Options<UI::DividerOptions>()); } },
        { "Container",
            []
            {
                UI::BeginContainer(S("c"), Options<UI::ElementOptions>());
                UI::Text(S("a"), Label(S("One")));
                UI::Text(S("b"), Label(S("Two")));
                UI::EndContainer();
            } },
        { "Button", [] { UI::Button::Build(S("c"), Label(S("Button")), Options<UI::Button::Options>().Leading(UI::Button::Affix{}.Icon(UI::IconId::Save))); } },
        { "IconButton", [] { UI::Button::BuildIcon(S("c"), UI::IconId::Save, Options<UI::Button::Options>()); } },
        { "BeginButton",
            []
            {
                UI::Button::Begin(S("c"), Options<UI::Button::Options>());
                UI::Text(S("a"), Label(S("One")));
                UI::Text(S("b"), Label(S("Two")));
                UI::Button::End();
            } },
        { "Checkbox", [] { UI::Checkbox::Build(S("c"), true, Label(S("Checkbox")), Options<UI::Checkbox::Options>()); } },
        { "CheckboxFramed", [] { UI::Checkbox::Build(S("c"), true, Label(S("Checkbox")), Options<UI::Checkbox::Options>().Framed()); } },
        { "Toggle", [] { UI::Toggle::Build(S("c"), true, Label(S("Toggle")), Options<UI::Toggle::Options>()); } },
        { "Chip", [] { UI::Chip::Build(S("c"), Label(S("Chip")), Options<UI::Chip::Options>()); } },
        { "Badge", [] { UI::Badge::Build(S("c"), Label(S("Badge")), Options<UI::Badge::Options>()); } },
        { "Avatar", [] { UI::Avatar::Build(S("c"), Label(S("Ada Lovelace")), Options<UI::Avatar::Options>()); } },
        { "Alert", [] { UI::Alert::Build(S("c"), Label(S("Title")), Label(S("A message.")), Options<UI::Alert::Options>()); } },
        { "Link", [] { UI::Link::Build(S("c"), Label(S("A link")), Options<UI::Link::Options>()); } },
        { "ProgressBar", [] { UI::ProgressBar(S("c"), 0.4f, Options<UI::ProgressOptions>()); } },
        { "ProgressRing", [] { UI::ProgressRing(S("c"), 0.4f, Options<UI::ProgressOptions>()); } },
        { "Spinner", [] { UI::Spinner(S("c"), Options<UI::SpinnerOptions>()); } },
        { "Slider", [] { UI::Slider::Build(S("c"), 40.0f, Options<UI::Slider::Options>().ShowValue()); } },
        { "RangeSlider", [] { UI::Slider::BuildRange(S("c"), 20.0f, 60.0f, Options<UI::Slider::Options>().ShowValue()); } },
        { "RadioGroup",
            []
            {
                const UI::RadioGroup::Item items[] = { { Label(S("One")) }, { Label(S("Two")) }, { Label(S("Three")) } };
                UI::RadioGroup::Build(S("c"), items, 3, 1, Options<UI::RadioGroup::Options>());
            } },
        { "SegmentedButton",
            []
            {
                UI::SegmentedButton::Item items[3] = {};
                items[0].Label = Label(S("One"));
                items[1].Label = Label(S("Two"));
                items[2].Label = Label(S("Three"));
                UI::SegmentedButton::Build(S("c"), items, 3, 1, Options<UI::SegmentedButton::Options>());
            } },
        { "Breadcrumb",
            []
            {
                const UI::Breadcrumb::Item items[] = { { Label(S("Home")) }, { Label(S("Projects")) }, { Label(S("LoopUI")) } };
                UI::Breadcrumb::Build(S("c"), items, 3, Options<UI::Breadcrumb::Options>());
            } },
        { "EmptyState",
            [] { UI::EmptyState::Build(S("c"), Label(S("Nothing here")), Label(S("There is nothing to show yet.")), Options<UI::EmptyState::Options>()); } },
        { "Card",
            []
            {
                UI::Card::Begin(S("c"), Options<UI::Card::Options>());
                UI::Card::BuildHeader(S("h"), Label(S("Title")), Label(S("Subtitle")));
                UI::Text(S("a"), Label(S("Body")));
                UI::Card::End();
            } },
        { "CardHeader", [] { UI::Card::BuildHeader(S("c"), Label(S("Title")), Label(S("Subtitle")), Options<UI::Card::HeaderOptions>()); } },
        { "ButtonLabel", [] { UI::Button::Build(S("c"), Label(S("Button")), UI::Button::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Label(Options<UI::TextOptions>())); } },
        { "CheckboxLabel", [] { UI::Checkbox::Build(S("c"), true, Label(S("Checkbox")), UI::Checkbox::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Label(Options<UI::TextOptions>())); } },
        { "ToggleLabel", [] { UI::Toggle::Build(S("c"), true, Label(S("Toggle")), UI::Toggle::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Label(Options<UI::TextOptions>())); } },
        { "AlertTitle",
            [] { UI::Alert::Build(S("c"), Label(S("Title")), Label(S("A message.")), UI::Alert::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(160)).Title(Options<UI::TextOptions>())); } },
        { "AlertMessage",
            [] { UI::Alert::Build(S("c"), Label(S("Title")), Label(S("A message.")), UI::Alert::Options{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(160)).Message(Options<UI::TextOptions>())); } },
        { "EmptyStateTitle",
            []
            {
                UI::EmptyState::Build(
                    S("c"), Label(S("Nothing here")), Label(S("There is nothing to show yet.")), UI::EmptyState::Options{}.Height(UI::SizePixels(360)).Title(Options<UI::TextOptions>()));
            } },
        { "EmptyStateDescription",
            []
            {
                UI::EmptyState::Build(S("c"), Label(S("Nothing here")), Label(S("There is nothing to show yet.")),
                    UI::EmptyState::Options{}.Height(UI::SizePixels(360)).Description(Options<UI::TextOptions>()));
            } },
        { "CardHeaderTitle",
            [] { UI::Card::BuildHeader(S("c"), Label(S("Title")), Label(S("Subtitle")), UI::Card::HeaderOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(120)).Title(Options<UI::TextOptions>())); } },
        { "CardHeaderSubtitle",
            []
            {
                UI::Card::BuildHeader(S("c"), Label(S("Title")), Label(S("Subtitle")), UI::Card::HeaderOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(120)).Subtitle(Options<UI::TextOptions>()));
            } },
        { "Toolbar",
            []
            {
                UI::Toolbar::Begin(S("c"), Options<UI::Toolbar::Options>());
                UI::Button::BuildIcon(S("a"), UI::IconId::Save, UI::Button::Options{}.Ghost());
                UI::Button::BuildIcon(S("b"), UI::IconId::Save, UI::Button::Options{}.Ghost());
                UI::Toolbar::End();
            } },
        { "StatusBar",
            []
            {
                UI::StatusBar::Begin(S("c"), Options<UI::StatusBar::Options>());
                UI::StatusBar::Text(S("a"), Label(S("Ready")));
                UI::StatusBar::BuildItem(S("b"), Label(S("main")));
                UI::StatusBar::End();
            } },
        { "StatusBarText",
            []
            {
                UI::StatusBar::Begin(S("bar"));
                UI::StatusBar::Text(S("c"), Label(S("Some status text")), Options<UI::TextOptions>());
                UI::StatusBar::End();
            } },
        { "StatusBarItem",
            []
            {
                UI::StatusBar::Begin(S("bar"));
                UI::StatusBar::BuildItem(S("c"), Label(S("main")), UI::IconId::Save, Options<UI::StatusBar::ItemOptions>());
                UI::StatusBar::End();
            } },
        { "TextInput",
            []
            {
                auto* state = State<UI::TextInput::State, UI::TextInput::ReleaseState>([] { return UI::TextInput::MakeState(); });
                if (g_created) UI::TextInput::SetText(state, S("Some text"), 9);
                UI::TextInput::Build(S("c"), state, Options<UI::TextInput::Options>());
            } },
        { "TextEditor",
            []
            {
                auto* state = State<UI::TextEditor::State, UI::TextEditor::ReleaseState>([] { return UI::TextEditor::MakeState(4096); });
                if (g_created) UI::TextEditor::SetText(state, S("Some text\nin two lines"), 22);
                UI::TextEditor::Build(S("c"), state, Options<UI::TextEditor::Options>());
            } },
        { "NumberField",
            []
            {
                auto* state = State<UI::NumberField::State, UI::NumberField::ReleaseState>([] { return UI::NumberField::MakeState(); });
                UI::NumberField::Build(S("c"), state, 42.0, Options<UI::NumberField::Options>());
            } },
        { "TagInput",
            []
            {
                auto* state = State<UI::TagInput::State, UI::TagInput::ReleaseState>([] { return UI::TagInput::MakeState(8, 16); });
                if (g_created)
                {
                    UI::TagInput::Add(state, S("design"), 6);
                    UI::TagInput::SetText(state, S("draft"), 5);
                }
                UI::TagInput::Build(S("c"), state, Options<UI::TagInput::Options>());
            } },
        { "Calendar",
            []
            {
                auto* state = State<UI::Calendar::State, UI::Calendar::ReleaseState>([] { return UI::Calendar::MakeState(); });
                UI::Calendar::Build(S("c"), state, UI::Calendar::Date{ 2024, 5, 17 }, Options<UI::Calendar::Options>());
            } },
        { "DatePicker",
            []
            {
                auto* state = State<UI::DatePicker::State, UI::DatePicker::ReleaseState>([] { return UI::DatePicker::MakeState(); });
                UI::DatePicker::Build(S("c"), state, UI::Calendar::Date{ 2024, 5, 17 }, Options<UI::DatePicker::Options>());
            } },
        { "TimePicker",
            []
            {
                auto* state = State<UI::TimePicker::State, UI::TimePicker::ReleaseState>([] { return UI::TimePicker::MakeState(); });
                UI::TimePicker::Build(S("c"), state, UI::TimePicker::TimeOfDay{ 14, 30 }, Options<UI::TimePicker::Options>());
            } },
        { "ColorPicker",
            []
            {
                auto* state = State<UI::ColorPicker::State, UI::ColorPicker::ReleaseState>([] { return UI::ColorPicker::MakeState(); });
                UI::ColorPicker::Build(S("c"), state, Color(0x30A46C), Options<UI::ColorPicker::Options>());
            } },
        { "Accordion",
            []
            {
                auto* state = State<UI::Accordion::State, UI::Accordion::ReleaseState>([] { return UI::Accordion::MakeState(); });
                if (g_created) UI::Accordion::SetExpanded(state, 1, true);
                UI::Accordion::Begin(S("c"), state, Options<UI::Accordion::Options>());
                UI::Accordion::BeginItem(state, 1);
                UI::Accordion::BuildHeader(state, Label(S("First")));
                if (UI::Accordion::AcceptsContent(state)) UI::Text(S("a"), Label(S("Content")));
                UI::Accordion::EndItem(state);
                UI::Accordion::BeginItem(state, 2);
                UI::Accordion::BuildHeader(state, Label(S("Second")));
                if (UI::Accordion::AcceptsContent(state)) UI::Text(S("b"), Label(S("Content")));
                UI::Accordion::EndItem(state);
                UI::Accordion::End(state);
            } },
        { "AccordionItem",
            []
            {
                auto* state = State<UI::Accordion::State, UI::Accordion::ReleaseState>([] { return UI::Accordion::MakeState(); });
                UI::Accordion::Begin(S("list"), state);
                UI::Accordion::BeginItem(state, 1);
                UI::Accordion::BuildHeader(state, Label(S("A section title")), Options<UI::Accordion::ItemOptions>());
                if (UI::Accordion::AcceptsContent(state)) UI::Text(S("a"), Label(S("Content")));
                UI::Accordion::EndItem(state);
                UI::Accordion::End(state);
            } },
        { "SplitView",
            []
            {
                auto* state = State<UI::SplitView::State, UI::SplitView::ReleaseState>([] { return UI::SplitView::MakeState(0.3f); });
                UI::SplitView::Begin(S("c"), state, Options<UI::SplitView::Options>());
                UI::SplitView::BeginItem(state, 0);
                UI::Text(S("a"), Label(S("One")));
                UI::SplitView::EndItem(state);
                UI::SplitView::BeginItem(state, 1);
                UI::Text(S("b"), Label(S("Two")));
                UI::SplitView::EndItem(state);
                UI::SplitView::End(state);
            } },
        { "Popover",
            []
            {
                auto* state = State<UI::Popover::State, UI::Popover::ReleaseState>([] { return UI::Popover::MakeState(); });
                if (g_created) UI::Popover::Open(state);
                UI::Popover::Begin(S("c"), state, Physical::Rect{ 200, 100, 300, 130 }, Options<UI::Popover::Options>());
                if (UI::Popover::AcceptsContent(state))
                {
                    UI::Text(S("a"), Label(S("One")));
                    UI::Text(S("b"), Label(S("Two")));
                }
                UI::Popover::End(state);
            } },
        { "Sheet",
            []
            {
                auto* state = State<UI::Sheet::State, UI::Sheet::ReleaseState>([] { return UI::Sheet::MakeState(); });
                if (g_created) UI::Sheet::Open(state);
                UI::Sheet::Begin(S("c"), state, Options<UI::Sheet::Options>().Title(S("A sheet")));
                if (UI::Sheet::AcceptsContent(state))
                {
                    UI::Text(S("a"), Label(S("One")));
                    UI::Text(S("b"), Label(S("Two")));
                }
                UI::Sheet::End(state);
            } },
        { "Modal",
            []
            {
                auto* state = State<UI::Modal::State, UI::Modal::ReleaseState>([] { return UI::Modal::MakeState(); });
                if (g_created) UI::Modal::Open(state);
                UI::Modal::Begin(S("c"), state, Options<UI::Modal::Options>().Title(S("A dialog")));
                if (UI::Modal::AcceptsContent(state))
                {
                    UI::Text(S("a"), Label(S("One")));
                    UI::Text(S("b"), Label(S("Two")));
                }
                UI::Modal::End(state);
            } },
        { "Toast",
            []
            {
                auto* state = State<UI::Toast::State, UI::Toast::ReleaseState>([] { return UI::Toast::MakeState(); });
                if (g_created)
                {
                    UI::Toast::Params params = {};
                    params.Title = Label(S("Saved"));
                    params.Message = Label(S("It stays until it is closed."));
                    params.DurationMs = 0;
                    UI::Toast::Show(state, params);
                }
                UI::Toast::Begin(S("c"), state, Options<UI::Toast::Options>());
                for (u32 i = 0; i < UI::Toast::VisibleItemCount(state); ++i)
                {
                    UI::Toast::BeginItem(state, i);
                    UI::Text(S("a"), Label(S("One")));
                    UI::Button::Build(S("b"), Label(S("Two")));
                    UI::Toast::EndItem(state);
                }
                UI::Toast::End(state);
            } },
        { "GridView",
            []
            {
                auto* state = State<UI::GridView::State, UI::GridView::ReleaseState>([] { return UI::GridView::MakeState(); });
                UI::GridView::Begin(S("c"), state, { .ItemCount = 2, .Columns = 2, .ItemHeight = UI::SizePixels(44) }, Options<UI::GridView::Options>());
                UI::GridView::BuildItem(state, 0, Label(S("First")));
                UI::GridView::BuildItem(state, 1, Label(S("Second")));
                UI::GridView::End(state);
            } },
        { "ListView",
            []
            {
                auto* state = State<UI::ListView::State, UI::ListView::ReleaseState>([] { return UI::ListView::MakeState(); });
                UI::ListView::RowInfo rows[3] = {};
                for (u32 i = 0; i < 3; ++i)
                {
                    rows[i].Key = i + 1;
                    rows[i].Height = UI::SizePixels(28);
                }
                UI::ListView::Params params = {};
                params.Rows.Rows = rows;
                params.Rows.Count = 3;
                UI::ListView::Begin(S("c"), state, params, Options<UI::ListView::Options>());
                for (u32 i = 0; i < 3; ++i)
                {
                    UI::ListView::BeginRow(state, i);
                    UI::Text(S("a"), Label(S("A row")));
                    UI::ListView::EndRow(state);
                }
                UI::ListView::End(state);
            } },
        { "AppBar", [] { UI::AppBar::Build(S("c"), Label(S("A title")), Options<UI::AppBar::Options>()); } },
        { "FormField",
            []
            {
                UI::FormField::Begin(S("c"), Options<UI::FormField::Options>().Label(Label(S("Email"))).HelperText(Label(S("We will not share it"))));
                UI::Text(S("a"), Label(S("Input")));
                UI::FormField::End();
            } },
        { "FileDropZone",
            []
            {
                UI::FileDropZone::Build(S("c"), Options<UI::FileDropZone::Options>().Title(Label(S("Drop files"))).Description(Label(S("PNG or JPG"))));
            } },
        { "Pagination", [] { UI::Pagination::Build(S("c"), 3, 10, Options<UI::Pagination::Options>()); } },
        { "Stepper",
            []
            {
                const UI::Stepper::Item items[3] = {
                    { .Label = Label(S("Details")), .Description = Label(S("Enter info")) },
                    { .Label = Label(S("Review")), .Description = Label(S("Check data")) },
                    { .Label = Label(S("Finish")), .Description = Label(S("Confirm")) },
                };
                UI::Stepper::Build(S("c"), items, 3, 1, Options<UI::Stepper::Options>());
            } },
        { "MultiSelect",
            []
            {
                static constexpr const SChar* kLabels[3] = { S("Alpha"), S("Beta"), S("Gamma") };
                auto* state = State<UI::MultiSelect::State, UI::MultiSelect::ReleaseState>([] { return UI::MultiSelect::MakeState(); });
                UI::MultiSelect::Params params = {
                    .ItemCount = 3,
                    .LabelAt = [](i64 i, void*) { return SString_FromCStr(UI::GetArena(), kLabels[i]); },
                };
                UI::MultiSelect::Build(S("c"), state, params, Options<UI::MultiSelect::Options>().Placeholder(Label(S("Pick items"))));
            } },
        { "TreeSelect",
            []
            {
                static const UI::TreeSelect::Node kNodes[3] = { { 1, 0, true }, { 2, 1, false }, { 3, 0, false } };
                static constexpr const SChar* kLabels[3] = { S("Root"), S("Child"), S("Other") };
                auto* state = State<UI::TreeSelect::State, UI::TreeSelect::ReleaseState>([] { return UI::TreeSelect::MakeState(); });
                if (g_created) UI::TreeSelect::SetSelectedNodeID(state, 2);
                UI::TreeSelect::Params params = {
                    .Nodes = kNodes,
                    .NodeCount = 3,
                    .LabelAt = [](i64 i, void*) { return SString_FromCStr(UI::GetArena(), kLabels[i]); },
                };
                UI::TreeSelect::Build(S("c"), state, params, Options<UI::TreeSelect::Options>().Placeholder(Label(S("Pick node"))));
            } },
    };

    const Component* g_component = nullptr;

    void Initialize(SArena*, SArena*, const SChar*)
    {
        g_state = nullptr;
        g_releaseState = nullptr;
    }

    void Shutdown()
    {
        if (g_releaseState && g_state) g_releaseState(g_state);
        g_state = nullptr;
        g_releaseState = nullptr;
    }

    struct Exemption
    {
        const char* Component;
        const char* Options;
        const char* Reason;
    };

    constexpr Exemption c_exemptions[] = {
        { "Divider", "Height MaxHeight", "A rule owns its thin axis. Height is a vertical rule's length." },
        { "IconButton", "Gap Direction Wrap Reverse FontFamily TextOverflow TextAlign TextWrap MaxLines LineHeight LetterSpacing Bold FontWeight Italic Underline WavyUnderline DashedUnderline Strikethrough DecorationColor DecorationThickness",
            "Button::Options also serves Build and Begin. An icon button has one part, and an icon only a colour and a size." },
        { "BeginButton", "TextOverflow MaxLines Underline WavyUnderline DashedUnderline Strikethrough DecorationColor DecorationThickness",
            "These options style the label in Button::Build. The content the caller builds takes the inherited text style, which these are not part of." },
        { "Sheet", "MinHeight", "A side sheet runs the height of the window." },
        { "Modal", "JustifyContent", "A dialog is as tall as its content, so its body has no free space to distribute." },
        { "AppBar", "MinWidth", "The bar spans the window." },
    };

    bool Exempt(const char* component, const char* option)
    {
        const size_t length = strlen(option);
        for (const Exemption& exemption : c_exemptions)
        {
            if (strcmp(exemption.Component, component)) continue;
            for (const char* at = strstr(exemption.Options, option); at; at = strstr(at + 1, option))
            {
                const bool starts = at == exemption.Options || at[-1] == ' ';
                if (starts && (at[length] == ' ' || !at[length])) return true;
            }
        }
        return false;
    }

    void Build()
    {
        UI::BeginContainer(S("page"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(40)).Gap(8));
        UI::BeginContainer(S("before"), UI::ElementOptions{}.Width(UI::SizePixels(30)).Height(UI::SizePixels(30)).BackgroundColor(Color(0x404040)));
        UI::EndContainer();
        g_component->Build();
        UI::BeginContainer(S("after"), UI::ElementOptions{}.Width(UI::SizePixels(30)).Height(UI::SizePixels(30)).BackgroundColor(Color(0x404040)));
        UI::EndContainer();
        UI::EndContainer();
    }

    struct Frame
    {
        const SChar* Elements = S("");
        Image::Pixels Pixels = {};
    };

    Frame Capture(Host::Instance* host, u32 option, Value value, SArena* arena)
    {
        g_option = option;
        g_value = value;
        Host::Step(host, 16667);
        Host::Step(host, 16667);
        Frame frame;
        const UI::FrameSnapshot snapshot = UI::CaptureFrame(arena);
        const Json::Value* elements = Json::Get(&snapshot.Root, S("elements"));
        if (elements && Json::IsArray(elements))
        {
            auto shown = Json::MakeArray(arena, elements->ArrayValue.Count);
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const Json::Value& element = elements->ArrayValue.Items[i];
                auto kept = Json::MakeObject(arena, element.ObjectValue.Count);
                for (u32 m = 0; m < element.ObjectValue.Count; ++m)
                {
                    const auto& member = element.ObjectValue.Members[m];
                    if (SStr_Compare(member.Key, S("layout")) && SStr_Compare(member.Key, S("style"))) Json::ObjectSet(arena, &kept, member.Key, member.Value);
                }
                Json::ArrayPush(arena, &shown, kept);
            }
            frame.Elements = Json::Serialize(arena, shown, false);
        }
        const Physical::Size size = ToPhysical(Host::GetSize(host), Host::GetScale(host));
        frame.Pixels = Host::ReadFrame(host, { 0, 0, (i32)size.Width, (i32)size.Height }, arena);
        return frame;
    }

    bool Same(const Frame& a, const Frame& b)
    {
        if (SStr_Compare(a.Elements, b.Elements)) return false;
        if (a.Pixels.Width != b.Pixels.Width || a.Pixels.Height != b.Pixels.Height || !a.Pixels.Data || !b.Pixels.Data) return false;
        return !memcmp(a.Pixels.Data, b.Pixels.Data, (size_t)a.Pixels.Stride * a.Pixels.Height);
    }
}

namespace UiTests
{
    void Options_OfferedProperties_AffectOutputUnlessExempt()
    {
        SArena* arena = SArena_Create({ .Name = "options tests" });
        Host::Config config = {};
        config.AppName = S("LoopUIOptionsTests");
        config.Initialize = Initialize;
        config.Build = Build;
        config.Shutdown = Shutdown;

        u32 inert = 0;
        u32 stale = 0;
        for (const Component& component : c_components)
        {
            g_component = &component;
            Host::OffscreenDesc desc = {};
            desc.App = &config;
            desc.Size = { 640, 480 };
            desc.ReducedMotion = true;
            Host::Instance* host = Host::CreateOffscreen(desc);

            for (u32 option = 0; option < OptionCount; ++option)
            {
                SArena_Reset(arena);
                const Frame setup = Capture(host, option, Setup, arena);
                if (!g_offered) continue;
                const Frame first = Capture(host, option, First, arena);
                const Frame second = Capture(host, option, Second, arena);
                const bool does = !Same(setup, first) || !Same(setup, second);
                const bool exempt = Exempt(component.Name, c_optionNames[option]);
                if (does && !exempt) continue;
                if (!does && exempt) continue;
                printf("  FAIL %s: %s.%s %s\n", LoopTest::g_currentCase, component.Name, c_optionNames[option], does ? "(exempt-but-works)" : "(does nothing)");
                ++(does ? stale : inert);
            }
            Host::Destroy(host);
        }
        SArena_Release(arena);
        LoopTest::Expect(inert == 0 && stale == 0, "all offered options have an effect and all exemptions are current");
    }
}
