#include "loopui/pch.h"
#include "loopui/runtime/offscreen_host.h"
#include "loopui/runtime/process.h"
#include "loopui/ui/components/alert.h"
#include "loopui/ui/components/avatar.h"
#include "loopui/ui/components/badge.h"
#include "loopui/ui/components/breadcrumb.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/card.h"
#include "loopui/ui/components/checkbox.h"
#include "loopui/ui/components/checkbox_button.h"
#include "loopui/ui/components/chip.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/empty_state.h"
#include "loopui/ui/components/grid.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/link.h"
#include "loopui/ui/components/progress.h"
#include "loopui/ui/components/radio_group.h"
#include "loopui/ui/components/segmented_button.h"
#include "loopui/ui/components/slider.h"
#include "loopui/ui/components/spinner.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/toggle.h"
#include "loopui/ui/components/toolbar.h"
#include "loopui/ui/components/accordion.h"
#include "loopui/ui/components/app_bar.h"
#include "loopui/ui/components/calendar.h"
#include "loopui/ui/components/collections/list_view.h"
#include "loopui/ui/components/flyouts/color_picker.h"
#include "loopui/ui/components/flyouts/date_picker.h"
#include "loopui/ui/components/flyouts/popover.h"
#include "loopui/ui/components/flyouts/time_picker.h"
#include "loopui/ui/components/modal.h"
#include "loopui/ui/components/sheet.h"
#include "loopui/ui/components/split_view.h"
#include "loopui/ui/components/text/number_field.h"
#include "loopui/ui/components/text/tag_input.h"
#include "loopui/ui/components/text/text_editor.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/toast.h"
#include <stdio.h>
#include <string.h>

// Every option a component offers must do something. Each component is built once plainly and
// once with each builder its Options type has, and a builder that changes neither the captured
// frame nor a pixel is one a caller can chain, compile and get nothing from.
//
// Not yet here, and so not yet held to it: Image, Tooltip, DropdownMenu and its items, ComboBox
// and its trigger, FlyoutCore, CommandPalette, FilterableListView, TableView, TreeView, Tabs, the
// modal's backdrop, a button's affixes, and the options a collection's rows and a split view's
// panes take.
namespace
{
    // The options an Options type may offer. Each is tried with two values, since one of them may
    // be what the component does anyway, over a setup that gives it something to act on: text
    // cannot wrap unless it is wider than its box, and a border has no colour without a width.
    //
    // Left out are those a still frame cannot show: the render callbacks, the cursor and layer,
    // keyboard navigation roots and capture, the overlays that draw only under the pointer, and
    // the flex values that act only when a line overflows or wraps.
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
    X(Offset, o.Position(UI::Position::Absolute), o.Offset(UI::Offset(31, 37)), o.Offset(UI::Offset(5, 11)))                                                          \
    X(Opacity, (void)o, o.Opacity(0.37f), o.Opacity(0.71f))                                                                                \
    X(Disabled, (void)o, o.Disabled(true), o.Disabled(false))                                                                              \
    X(Padding, (void)o, o.Padding(UI::Padding(19)), o.Padding(UI::Padding(3)))                                                             \
    X(Border, o.BorderColor(Color(0x00FF00)), o.Border(UI::Border(5)), o.Border(UI::Border(2)))                                            \
    X(BorderColor, o.Border(UI::Border(5)), o.BorderColor(Color(0x00FF00)), o.BorderColor(Color(0x0000FF)))                                \
    X(BgColor, (void)o, o.BgColor(Color(0xFF00FF)), o.BgColor(Color(0x00FFFF)))                                                            \
    X(CornerRadius, o.BgColor(Color(0xFF00FF)), o.CornerRadius(UI::CornerRadius(21)), o.CornerRadius(UI::CornerRadius(9)))                 \
    X(Shadow, (void)o, o.Shadow(Renderer::ShadowStyle{ .ShadowColor = Color(0xFF0000), .BlurRadius = 12.0f, .OffsetY = 6.0f }),                              \
        o.Shadow(Renderer::ShadowStyle{ .ShadowColor = Color(0x0000FF), .BlurRadius = 4.0f, .OffsetY = 2.0f }))                                              \
    X(Gap, (void)o, o.Gap(23), o.Gap(47))                                                                                                  \
    X(Direction, (void)o, o.Horizontal(), o.Vertical())                                                                                    \
    X(JustifyContent, o.Width(UI::SizePixels(400)).Height(UI::SizePixels(300)), o.JustifyContent(UI::JustifyContent::End),                 \
        o.JustifyContent(UI::JustifyContent::Center))                                                                                      \
    X(AlignItems, o.Width(UI::SizePixels(400)).Height(UI::SizePixels(300)), o.AlignItems(UI::AlignItems::End),                             \
        o.AlignItems(UI::AlignItems::Center))                                                                                              \
    X(Overflow, o.Width(UI::SizePixels(30)).Height(UI::SizePixels(12)), o.Overflow(UI::Overflow::Hidden), o.Overflow(UI::Overflow::Scroll)) \
    X(Wrap, o.Horizontal().Width(UI::SizePixels(40)), o.Wrap(true), o.Wrap(false))                                                                      \
    X(Reverse, (void)o, o.Reverse(true), o.Reverse(false))                                                                                 \
    X(FontColor, (void)o, o.FontColor(Color(0xFF00FF)), o.FontColor(Color(0x00FFFF)))                                                      \
    X(FontSize, (void)o, o.FontSize(41), o.FontSize(27))                                                                                   \
    X(FontFamily, (void)o, o.FontFamily(S("Courier New")), o.FontFamily(S("Times New Roman")))                                             \
    X(TextOverflow, o.Width(UI::SizePixels(24)), o.TextOverflow(Renderer::TextOverflow::Ellipsis),                                         \
        o.TextOverflow(Renderer::TextOverflow::Visible))                                                                                   \
    X(TextAlign, o.Width(UI::SizePixels(300)), o.TextAlign(Renderer::TextAlign::MiddleRight), o.TextAlign(Renderer::TextAlign::Center))    \
    X(TextWrap, o.Width(UI::SizePixels(24)), o.TextWrap(UI::TextWrap::Wrap), o.TextWrap(UI::TextWrap::NoWrap))                             \
    X(Bold, (void)o, o.Bold(true), o.Bold(false))                                                                                          \
    X(Italic, (void)o, o.Italic(true), o.Italic(false))                                                                                    \
    X(Underline, (void)o, o.Underline(true), o.Underline(false))                                                                           \
    X(Strikethrough, (void)o, o.Strikethrough(true), o.Strikethrough(false))                                                               \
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

    // What the component under test builds this frame: an option's setup alone, or with one of
    // its two values.
    enum Value : u32
    {
        Setup,
        First,
        Second,
    };
    u32 g_option = 0;
    Value g_value = Setup;

    // Applies the variation to a component's options. False when its Options type does not offer
    // the option.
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

    // Whether the component under test offers the option; set as it builds.
    bool g_offered = true;

    template <typename TOptions> TOptions Options()
    {
        TOptions options = {};
        g_offered = Vary(options);
        return options;
    }

    SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    // The state of the component under test, made the first time it builds in each app. A
    // component that must be opened or filled does that on the frame g_created is set.
    SArena* g_permanent = nullptr;
    void* g_state = nullptr;
    bool g_created = false;

    template <typename TState> TState* State(TState* (*make)(SArena*))
    {
        g_created = !g_state;
        if (!g_state) g_state = make(g_permanent);
        return (TState*)g_state;
    }

    // ── The components ───────────────────────────────────────────────────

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
        // With an affix, so that the options which arrange a button's parts have two to arrange.
        { "Button", [] { UI::Button(S("c"), Label(S("Button")), Options<UI::ButtonOptions>().Leading(UI::ButtonAffix{}.Icon(UI::IconId::Save))); } },
        { "IconButton", [] { UI::IconButton(S("c"), UI::IconId::Save, Options<UI::ButtonOptions>()); } },
        { "BeginButton",
            []
            {
                UI::BeginButton(S("c"), Options<UI::ButtonOptions>());
                UI::Text(S("a"), Label(S("One")));
                UI::Text(S("b"), Label(S("Two")));
                UI::EndButton();
            } },
        { "Checkbox", [] { UI::Checkbox(S("c"), true, Label(S("Checkbox")), Options<UI::CheckboxOptions>()); } },
        { "CheckboxButton", [] { UI::CheckboxButton(S("c"), true, Label(S("Checkbox")), Options<UI::CheckboxButtonOptions>()); } },
        { "Toggle", [] { UI::Toggle(S("c"), true, Label(S("Toggle")), Options<UI::ToggleOptions>()); } },
        { "Chip", [] { UI::Chip(S("c"), Label(S("Chip")), Options<UI::ChipOptions>()); } },
        { "Badge", [] { UI::Badge(S("c"), Label(S("Badge")), Options<UI::BadgeOptions>()); } },
        { "Avatar", [] { UI::Avatar(S("c"), Label(S("Ada Lovelace")), Options<UI::AvatarOptions>()); } },
        { "Alert", [] { UI::Alert(S("c"), Label(S("Title")), Label(S("A message.")), Options<UI::AlertOptions>()); } },
        { "Link", [] { UI::Link(S("c"), Label(S("A link")), Options<UI::LinkOptions>()); } },
        { "ProgressBar", [] { UI::ProgressBar(S("c"), 0.4f, Options<UI::ProgressOptions>()); } },
        { "ProgressRing", [] { UI::ProgressRing(S("c"), 0.4f, Options<UI::ProgressOptions>()); } },
        { "Spinner", [] { UI::Spinner(S("c"), Options<UI::SpinnerOptions>()); } },
        { "Slider", [] { UI::Slider(S("c"), 40.0f, Options<UI::SliderOptions>().ShowValue()); } },
        { "RangeSlider", [] { UI::RangeSlider(S("c"), 20.0f, 60.0f, Options<UI::SliderOptions>().ShowValue()); } },
        { "RadioGroup",
            []
            {
                const UI::RadioGroupItem items[] = { { Label(S("One")) }, { Label(S("Two")) }, { Label(S("Three")) } };
                UI::RadioGroup(S("c"), items, 3, 1, Options<UI::RadioGroupOptions>());
            } },
        { "SegmentedButton",
            []
            {
                UI::SegmentedButtonItem items[3] = {};
                items[0].Label = Label(S("One"));
                items[1].Label = Label(S("Two"));
                items[2].Label = Label(S("Three"));
                UI::SegmentedButton(S("c"), items, 3, 1, Options<UI::SegmentedButtonOptions>());
            } },
        { "Breadcrumb",
            []
            {
                const UI::BreadcrumbItem items[] = { { Label(S("Home")) }, { Label(S("Projects")) }, { Label(S("LoopUI")) } };
                UI::Breadcrumb(S("c"), items, 3, Options<UI::BreadcrumbOptions>());
            } },
        { "EmptyState",
            [] { UI::EmptyState(S("c"), Label(S("Nothing here")), Label(S("There is nothing to show yet.")), Options<UI::EmptyStateOptions>()); } },
        { "Card",
            []
            {
                UI::BeginCard(S("c"), Options<UI::CardOptions>());
                UI::CardHeader(S("h"), Label(S("Title")), Label(S("Subtitle")));
                UI::Text(S("a"), Label(S("Body")));
                UI::EndCard();
            } },
        { "CardHeader", [] { UI::CardHeader(S("c"), Label(S("Title")), Label(S("Subtitle")), Options<UI::CardHeaderOptions>()); } },
        // A component's texts, each through the options it takes for it.
        { "ButtonLabel", [] { UI::Button(S("c"), Label(S("Button")), UI::ButtonOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Label(Options<UI::TextOptions>())); } },
        { "CheckboxLabel", [] { UI::Checkbox(S("c"), true, Label(S("Checkbox")), UI::CheckboxOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Label(Options<UI::TextOptions>())); } },
        { "ToggleLabel", [] { UI::Toggle(S("c"), true, Label(S("Toggle")), UI::ToggleOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Label(Options<UI::TextOptions>())); } },
        { "AlertTitle",
            [] { UI::Alert(S("c"), Label(S("Title")), Label(S("A message.")), UI::AlertOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(160)).Title(Options<UI::TextOptions>())); } },
        { "AlertMessage",
            [] { UI::Alert(S("c"), Label(S("Title")), Label(S("A message.")), UI::AlertOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(160)).Message(Options<UI::TextOptions>())); } },
        { "EmptyStateTitle",
            []
            {
                UI::EmptyState(
                    S("c"), Label(S("Nothing here")), Label(S("There is nothing to show yet.")), UI::EmptyStateOptions{}.Height(UI::SizePixels(360)).Title(Options<UI::TextOptions>()));
            } },
        { "EmptyStateDescription",
            []
            {
                UI::EmptyState(S("c"), Label(S("Nothing here")), Label(S("There is nothing to show yet.")),
                    UI::EmptyStateOptions{}.Height(UI::SizePixels(360)).Description(Options<UI::TextOptions>()));
            } },
        { "CardHeaderTitle",
            [] { UI::CardHeader(S("c"), Label(S("Title")), Label(S("Subtitle")), UI::CardHeaderOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(120)).Title(Options<UI::TextOptions>())); } },
        { "CardHeaderSubtitle",
            []
            {
                UI::CardHeader(S("c"), Label(S("Title")), Label(S("Subtitle")), UI::CardHeaderOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(120)).Subtitle(Options<UI::TextOptions>()));
            } },
        { "Toolbar",
            []
            {
                UI::BeginToolbar(S("c"), Options<UI::ToolbarOptions>());
                UI::IconButton(S("a"), UI::IconId::Save, UI::ButtonOptions{}.Ghost());
                UI::IconButton(S("b"), UI::IconId::Save, UI::ButtonOptions{}.Ghost());
                UI::EndToolbar();
            } },
        { "StatusBar",
            []
            {
                UI::BeginStatusBar(S("c"), Options<UI::StatusBarOptions>());
                UI::StatusBarText(S("a"), Label(S("Ready")));
                UI::StatusBarItem(S("b"), Label(S("main")));
                UI::EndStatusBar();
            } },
        { "StatusBarText",
            []
            {
                UI::BeginStatusBar(S("bar"));
                UI::StatusBarText(S("c"), Label(S("Some status text")), Options<UI::TextOptions>());
                UI::EndStatusBar();
            } },
        { "StatusBarItem",
            []
            {
                UI::BeginStatusBar(S("bar"));
                UI::StatusBarItem(S("c"), Label(S("main")), UI::IconId::Save, Options<UI::StatusBarItemOptions>());
                UI::EndStatusBar();
            } },
        { "Grid",
            []
            {
                // Capped cells leave room in a row to justify them, and a taller cell gives the
                // others room to align against.
                UI::BeginGrid(S("c"), Options<UI::GridOptions>().MinColWidth(60).MaxColWidth(60));
                UI::Text(S("a"), Label(S("One")));
                UI::Text(S("b"), Label(S("Two")), UI::TextOptions{}.FontSize(30));
                UI::Text(S("d"), Label(S("Three")));
                UI::EndGrid();
            } },
        { "TextInput",
            []
            {
                auto* state = State<UI::TextInput::State>([](SArena* arena) { return UI::TextInput::MakeState(arena); });
                if (g_created) UI::TextInput::SetText(state, S("Some text"), 9);
                UI::TextInput::Build(S("c"), state, Options<UI::TextInput::Options>());
            } },
        { "TextEditor",
            []
            {
                auto* state = State<UI::TextEditor::State>([](SArena* arena) { return UI::TextEditor::MakeState(arena, 4096); });
                if (g_created) UI::TextEditor::SetText(state, S("Some text\nin two lines"), 22);
                UI::TextEditor::Build(S("c"), state, Options<UI::TextEditor::Options>());
            } },
        { "NumberField",
            []
            {
                auto* state = State<UI::NumberField::State>([](SArena* arena) { return UI::NumberField::MakeState(arena); });
                UI::NumberField::Build(S("c"), state, 42.0, Options<UI::NumberField::Options>());
            } },
        { "TagInput",
            []
            {
                auto* state = State<UI::TagInput::State>([](SArena* arena) { return UI::TagInput::MakeState(arena, 8, 16); });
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
                auto* state = State<UI::Calendar::State>([](SArena* arena) { return UI::Calendar::MakeState(arena); });
                UI::Calendar::Build(S("c"), state, UI::Date{ 2024, 5, 17 }, Options<UI::Calendar::Options>());
            } },
        { "DatePicker",
            []
            {
                auto* state = State<UI::DatePicker::State>([](SArena* arena) { return UI::DatePicker::MakeState(arena); });
                UI::DatePicker::Build(S("c"), state, UI::Date{ 2024, 5, 17 }, Options<UI::DatePicker::Options>());
            } },
        { "TimePicker",
            []
            {
                auto* state = State<UI::TimePicker::State>([](SArena* arena) { return UI::TimePicker::MakeState(arena); });
                UI::TimePicker::Build(S("c"), state, UI::TimeOfDay{ 14, 30 }, Options<UI::TimePicker::Options>());
            } },
        { "ColorPicker",
            []
            {
                auto* state = State<UI::ColorPicker::State>([](SArena* arena) { return UI::ColorPicker::MakeState(arena); });
                UI::ColorPicker::Build(S("c"), state, Color(0x30A46C), Options<UI::ColorPicker::Options>());
            } },
        { "Accordion",
            []
            {
                auto* state = State<UI::Accordion::State>([](SArena* arena) { return UI::Accordion::MakeState(arena); });
                if (g_created) UI::Accordion::SetExpanded(state, 1, true);
                UI::Accordion::BeginBuild(S("c"), state, Options<UI::Accordion::Options>());
                if (UI::Accordion::BeginItem(state, 1, Label(S("First")))) UI::Text(S("a"), Label(S("Content")));
                UI::Accordion::EndItem(state);
                if (UI::Accordion::BeginItem(state, 2, Label(S("Second")))) UI::Text(S("b"), Label(S("Content")));
                UI::Accordion::EndItem(state);
                UI::Accordion::EndBuild(state);
            } },
        { "AccordionItem",
            []
            {
                auto* state = State<UI::Accordion::State>([](SArena* arena) { return UI::Accordion::MakeState(arena); });
                UI::Accordion::BeginBuild(S("list"), state);
                if (UI::Accordion::BeginItem(state, 1, Label(S("A section title")), Options<UI::Accordion::ItemOptions>())) UI::Text(S("a"), Label(S("Content")));
                UI::Accordion::EndItem(state);
                UI::Accordion::EndBuild(state);
            } },
        { "SplitView",
            []
            {
                auto* state = State<UI::SplitView::State>([](SArena* arena) { return UI::SplitView::MakeState(arena, 0.3f); });
                UI::SplitView::BeginBuild(S("c"), state, Options<UI::SplitView::Options>());
                UI::SplitView::BeginItem(state, 0);
                UI::Text(S("a"), Label(S("One")));
                UI::SplitView::EndItem(state);
                UI::SplitView::BeginItem(state, 1);
                UI::Text(S("b"), Label(S("Two")));
                UI::SplitView::EndItem(state);
                UI::SplitView::EndBuild(state);
            } },
        { "Popover",
            []
            {
                auto* state = State<UI::Popover::State>([](SArena* arena) { return UI::Popover::MakeState(arena); });
                if (g_created) UI::Popover::Open(state);
                if (UI::Popover::BeginBuild(S("c"), state, Rect32{ 200, 100, 300, 130 }, Options<UI::Popover::Options>()))
                {
                    UI::Text(S("a"), Label(S("One")));
                    UI::Text(S("b"), Label(S("Two")));
                }
                UI::Popover::EndBuild(state);
            } },
        { "Sheet",
            []
            {
                auto* state = State<UI::Sheet::State>([](SArena* arena) { return UI::Sheet::MakeState(arena); });
                if (g_created) UI::Sheet::Open(state);
                if (UI::Sheet::BeginBuild(S("c"), state, Options<UI::Sheet::Options>().Title(S("A sheet"))))
                {
                    UI::Text(S("a"), Label(S("One")));
                    UI::Text(S("b"), Label(S("Two")));
                }
                UI::Sheet::EndBuild(state);
            } },
        { "Modal",
            []
            {
                auto* state = State<UI::Modal::State>([](SArena* arena) { return UI::Modal::MakeState(arena); });
                if (g_created) UI::Modal::Open(state);
                UI::Modal::Build(S("c"), state, Options<UI::Modal::Options>().Title(S("A dialog")).Message(S("With a message.")));
            } },
        { "Toast",
            []
            {
                auto* state = State<UI::Toast::State>([](SArena* arena) { return UI::Toast::MakeState(arena); });
                if (g_created)
                {
                    UI::Toast::Params params = {};
                    params.Title = Label(S("Saved"));
                    params.Message = Label(S("It stays until it is closed."));
                    params.DurationMs = 0;
                    UI::Toast::Show(state, params);
                }
                UI::Toast::Build(S("c"), state, Options<UI::Toast::Options>());
            } },
        { "ListView",
            []
            {
                auto* state = State<UI::ListView::State>([](SArena* arena) { return UI::ListView::MakeState(arena); });
                UI::ListView::RowInfo rows[3] = {};
                for (u32 i = 0; i < 3; ++i)
                {
                    rows[i].Key = i + 1;
                    rows[i].Height = 28.0f;
                }
                UI::ListView::Params params = {};
                params.Rows.Rows = rows;
                params.Rows.Count = 3;
                UI::ListView::BeginBuild(S("c"), state, params, Options<UI::ListView::Options>());
                for (u32 i = 0; i < 3; ++i)
                {
                    UI::ListView::BeginRow(state);
                    UI::Text(S("a"), Label(S("A row")));
                    UI::ListView::EndRow(state);
                }
                UI::ListView::EndBuild(state);
            } },
        { "AppBar", [] { UI::AppBar(S("c"), Label(S("A title")), Options<UI::AppBarOptions>()); } },
    };

    // ── Running one ──────────────────────────────────────────────────────

    const Component* g_component = nullptr;

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        g_permanent = permanentArena;
        g_state = nullptr;
    }

    // Options that do nothing where they are, for a reason that is the component's design. Each
    // is checked too: one that starts to do something has to leave this list.
    struct Exemption
    {
        const char* Component;
        const char* Options;
        const char* Reason;
    };

    constexpr Exemption c_exemptions[] = {
        { "Divider", "Height MaxHeight", "A rule owns its thin axis. Height is a vertical rule's length." },
        { "IconButton", "Gap Direction Wrap Reverse FontFamily TextOverflow TextAlign TextWrap Bold Italic Underline Strikethrough",
            "ButtonOptions is Button's and BeginButton's too. An icon button has one part, and an icon only a colour and a size." },
        { "BeginButton", "FontColor FontSize FontFamily TextOverflow TextAlign TextWrap Bold Italic Underline Strikethrough",
            "ButtonOptions is Button's too, whose label these style. Here the caller builds the content." },
        { "StatusBarText", "AlignSelf", "A status bar is one line tall, and what is in it is centred on that line." },
        { "StatusBarItem", "AlignSelf", "A status bar is one line tall, and what is in it is centred on that line." },
        { "Sheet", "MinHeight", "A side sheet runs the height of the window." },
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

    // The component among siblings, in a parent with room on both axes, so that sizing, alignment
    // and position have something to show against.
    void Build()
    {
        UI::BeginContainer(S("page"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Horizontal().Padding(UI::Padding(40)).Gap(8));
        UI::BeginContainer(S("before"), UI::ElementOptions{}.Width(UI::SizePixels(30)).Height(UI::SizePixels(30)).BgColor(Color(0x404040)));
        UI::EndContainer();
        g_component->Build();
        UI::BeginContainer(S("after"), UI::ElementOptions{}.Width(UI::SizePixels(30)).Height(UI::SizePixels(30)).BgColor(Color(0x404040)));
        UI::EndContainer();
        UI::EndContainer();
    }

    struct Frame
    {
        const SChar* Elements = S("");
        Renderer::FramePixels Pixels = {};
    };

    // The frame as an option can show in it: what was laid out, what each element can do and
    // holds, and what was drawn. The layout and style an element was asked for are left out,
    // because asking is not doing: a gap on an element with one child is recorded and changes
    // nothing.
    Frame Capture(Runtime::Offscreen::Host* host, u32 option, Value value, SArena* arena)
    {
        g_option = option;
        g_value = value;
        // The second frame is the settled one: the first is where a changed option lands.
        Runtime::Offscreen::Step(host, 16667);
        Runtime::Offscreen::Step(host, 16667);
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
        const Size32 size = Runtime::Offscreen::GetSize(host);
        frame.Pixels = Runtime::Offscreen::ReadFrame(host, { 0, 0, (i32)size.Width, (i32)size.Height }, arena);
        return frame;
    }

    bool Same(const Frame& a, const Frame& b)
    {
        if (SStr_Compare(a.Elements, b.Elements)) return false;
        if (a.Pixels.Width != b.Pixels.Width || a.Pixels.Height != b.Pixels.Height || !a.Pixels.Pixels || !b.Pixels.Pixels) return false;
        return !memcmp(a.Pixels.Pixels, b.Pixels.Pixels, (size_t)a.Pixels.Stride * a.Pixels.Height);
    }
}

int main(int, char**)
{
    Runtime::InitializeProcess({ S("LoopUIOptionsTests"), nullptr, nullptr, true });
    SArena arena = SArena_Make();
    Runtime::Config config = {};
    config.AppName = S("LoopUIOptionsTests");
    config.Initialize = Initialize;
    config.Build = Build;

    u32 inert = 0;
    u32 stale = 0;
    for (const Component& component : c_components)
    {
        g_component = &component;
        Runtime::Offscreen::HostDesc desc = {};
        desc.App = &config;
        desc.Size = { 640, 480 };
        desc.ReducedMotion = true;
        Runtime::Offscreen::Host* host = Runtime::Offscreen::Create(desc);

        printf("%s:", component.Name);
        for (u32 option = 0; option < OptionCount; ++option)
        {
            SArena_Reset(&arena);
            const Frame setup = Capture(host, option, Setup, &arena);
            if (!g_offered) continue;
            const Frame first = Capture(host, option, First, &arena);
            const Frame second = Capture(host, option, Second, &arena);
            const bool does = !Same(setup, first) || !Same(setup, second);
            const bool exempt = Exempt(component.Name, c_optionNames[option]);
            if (does && !exempt) continue;
            if (!does && exempt) continue;
            // Does nothing, or is listed as doing nothing and does something.
            printf(does ? " %s(exempt-but-works)" : " %s", c_optionNames[option]);
            ++(does ? stale : inert);
        }
        printf("\n");
        Runtime::Offscreen::Destroy(host);
    }
    Runtime::ShutdownProcess();
    printf("%u options do nothing, and %u exemptions are out of date\n", inert, stale);
    return inert || stale ? 1 : 0;
}
