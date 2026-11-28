#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/runtime/app.h"
#include "loopui/ui/components/app_bar.h"
#include "loopui/ui/components/badge.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/checkbox.h"
#include "loopui/ui/components/checkbox_button.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/flyouts/combo_box.h"
#include "loopui/ui/components/image.h"
#include "loopui/ui/components/modal.h"
#include "loopui/ui/components/segmented_button.h"
#include "loopui/ui/components/spinner.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/components/toggle.h"
#include "loopui/ui/settings.h"

namespace App
{
    namespace
    {
        using Gallery::BeginSection;
        using Gallery::EndSection;
        using Gallery::Label;
        using Gallery::RowOptions;

        struct State
        {
            UI::TextInput::State* Field = nullptr;
            UI::TextInput::State* Search = nullptr;
            UI::TextInput::State* ReadOnly = nullptr;
            UI::ComboBox::State* Accent = nullptr;
            UI::ComboBox::State* Picker = nullptr;
            UI::ComboBox::State* BarePicker = nullptr;
            UI::Modal::State* Dialog = nullptr;
            Image::Handle Logo = {};
            i64 Fruit = 0;
            i64 BareFruit = 2;
            bool Checked = true;
            bool On = true;
            bool Starred = false;
            u32 CustomClicks = 0;
            i32 Segment = 0;
            i32 Page = 0;
        };

        State* g = nullptr;

        constexpr const SChar* c_fruits[] = { S("Apple"), S("Banana"), S("Cherry"), S("Damson") };
        constexpr u32 c_fruitCount = sizeof(c_fruits) / sizeof(c_fruits[0]);

        const Gallery::Page* const c_pages[] = { nullptr, &Gallery::InputsPage, &Gallery::OverlaysPage, &Gallery::LayoutPage,
            &Gallery::FeedbackPage, &Gallery::PickersPage, &Gallery::TabsPage, &Gallery::CollectionsPage };
        constexpr u32 c_pageCount = sizeof(c_pages) / sizeof(c_pages[0]);

        template <u32 N>
        i32 Segmented(const SChar* id, const SChar* const (&labels)[N], i32 active)
        {
            UI::SegmentedButtonItem items[N] = {};
            for (u32 i = 0; i < N; i++) items[i] = { Label(labels[i]) };
            const i32 clicked = UI::SegmentedButton(id, items, N, active).ClickedIndex;
            return clicked != active ? clicked : -1;
        }

        void Picker(const SChar* id, const SChar* popupId, UI::ComboBox::State* combo, const SChar* const* labels, u32 count, i64* selected,
            UI::ComboBox::TriggerOptions options = {})
        {
            UI::ComboBox::SetSelectedIndex(combo, *selected);
            const auto labelAt = [](i64 index, void* context) { return SString_FromCStr(UI::GetArena(), ((const SChar* const*)context)[index]); };
            UI::ComboBox::Trigger(id, combo, { .ItemCount = (i64)count, .LabelAt = labelAt, .LabelContext = (void*)labels },
                options.SelectedLabel(Label(*selected >= 0 ? labels[*selected] : S(""))).Width(UI::SizePixels(UI::Sp(160))));
            UI::ComboBox::BeginBuild(popupId, combo);
            if (UI::ComboBox::AcceptsContent(combo))
            {
                const i64 last = UI::ComboBox::LastVisibleRow(combo);
                for (i64 i = UI::ComboBox::FirstVisibleRow(combo); i < last && i < (i64)count; i++)
                    UI::ComboBox::Item(combo, i, Label(labels[i]));
            }
            UI::ComboBox::Result result = UI::ComboBox::EndBuild(combo);
            if (result.SelectionChanged && result.SelectedIndex >= 0) *selected = result.SelectedIndex;
        }

        void Appearance()
        {
            BeginSection(S("appearance"), S("Appearance"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                const SChar* themes[] = { S("Dark"), S("Light") };
                const i32 pickedTheme = Segmented(S("theme"), themes, UI::Settings::IsEffectiveThemeDark() ? 0 : 1);
                if (pickedTheme >= 0) UI::Settings::SetThemeMode(pickedTheme == 0 ? UI::Settings::ThemeMode::Dark : UI::Settings::ThemeMode::Light);

                const SChar* accents[(u32)UI::Theme::Accent::Count] = {};
                for (u32 i = 0; i < (u32)UI::Theme::Accent::Count; i++) accents[i] = UI::Theme::AccentName((UI::Theme::Accent)i);
                i64 accent = (i64)UI::Settings::GetAccent();
                Picker(S("accent"), S("accent_popup"), g->Accent, accents, (u32)UI::Theme::Accent::Count, &accent);
                UI::Settings::SetAccent((UI::Theme::Accent)accent);

                const SChar* sizes[] = { S("Small"), S("Medium"), S("Large") };
                const i32 pickedSize = Segmented(S("size"), sizes, (i32)UI::Settings::GetDefaultComponentSize());
                if (pickedSize >= 0) UI::Settings::SetDefaultComponentSize((UI::ComponentSize)pickedSize);

                if (UI::Toggle(S("frost"), UI::Settings::IsFrostedLayersEnabled(), Label(S("Frosted layers"))).Toggled)
                    UI::Settings::SetFrostedLayers(!UI::Settings::IsFrostedLayersEnabled());
            }
            UI::EndContainer();

            UI::BeginContainer(S("pages"), RowOptions());
            {
                const SChar* pages[c_pageCount] = { S("Controls") };
                for (u32 i = 1; i < c_pageCount; i++) pages[i] = c_pages[i]->Name;
                const i32 picked = Segmented(S("page_picker"), pages, g->Page);
                if (picked >= 0) g->Page = picked;
            }
            UI::EndContainer();
            EndSection();
        }

        void Buttons()
        {
            BeginSection(S("buttons"), S("Buttons"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::Button(S("secondary"), Label(S("Secondary")));
                UI::Button(S("primary"), Label(S("Primary")), UI::ButtonOptions{}.Primary());
                UI::Button(S("outline"), Label(S("Outline")), UI::ButtonOptions{}.Outline());
                UI::Button(S("ghost"), Label(S("Ghost")), UI::ButtonOptions{}.Ghost());
                UI::Button(S("danger"), Label(S("Delete")), UI::ButtonOptions{}.Danger());
                UI::Button(S("disabled"), Label(S("Disabled")), UI::ButtonOptions{}.Disabled());
                UI::IconButton(S("icon"), UI::IconId::Search, UI::ButtonOptions{}.Ghost());
                if (UI::Button(S("open_dialog"), Label(S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                UI::BeginButton(S("custom_button"), UI::ButtonOptions{}.Outline());
                {
                    UI::Icon(S("icon"), UI::IconId::Add);
                    UI::Text(S("label"), Label(S("Custom content")));
                    SChar count[12];
                    SStr_Format(count, S("%u"), g->CustomClicks);
                    UI::Badge(S("count"), Label(count), UI::BadgeOptions{}.Accent());
                }
                if (UI::EndButton().Activated()) g->CustomClicks++;
            }
            UI::EndContainer();
            EndSection();
        }

        void Fields()
        {
            BeginSection(S("fields"), S("Fields"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::TextInput::Build(S("field"), g->Field, UI::TextInput::Options{}.Placeholder(S("Name")).Width(UI::SizePixels(UI::Sp(180))));
                UI::TextInput::Build(S("search"), g->Search,
                    UI::TextInput::Options{}.Placeholder(S("Search")).LeadingIcon(UI::IconId::Search).Bare().Width(UI::SizePixels(UI::Sp(160))));
                UI::TextInput::Build(S("read_only"), g->ReadOnly, UI::TextInput::Options{}.ReadOnly().Width(UI::SizePixels(UI::Sp(160))));
                Picker(S("picker"), S("picker_popup"), g->Picker, c_fruits, c_fruitCount, &g->Fruit);
                Picker(S("bare_picker"), S("bare_picker_popup"), g->BarePicker, c_fruits, c_fruitCount, &g->BareFruit, UI::ComboBox::TriggerOptions{}.Bare());
            }
            UI::EndContainer();
            EndSection();
        }

        void Selection()
        {
            BeginSection(S("selection"), S("Selection"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                if (UI::Checkbox(S("checkbox"), g->Checked, Label(S("Checked"))).Toggled) g->Checked = !g->Checked;
                UI::Checkbox(S("unchecked"), false, Label(S("Unchecked")));
                UI::Checkbox(S("disabled"), true, Label(S("Disabled")), UI::CheckboxOptions{}.Disabled());
                if (UI::Toggle(S("toggle"), g->On, Label(S("On"))).Toggled) g->On = !g->On;
                UI::Toggle(S("toggle_off"), false, Label(S("Off")));
                if (UI::CheckboxButton(S("checkbox_button"), g->Starred, Label(S("Starred"))).Toggled) g->Starred = !g->Starred;

                const SChar* views[] = { S("List"), S("Grid"), S("Board") };
                const i32 picked = Segmented(S("segmented"), views, g->Segment);
                if (picked >= 0) g->Segment = picked;
            }
            UI::EndContainer();
            EndSection();
        }

        void Badges()
        {
            BeginSection(S("badges"), S("Badges and feedback"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::Badge(S("neutral"), Label(S("Draft")));
                UI::Badge(S("accent"), Label(S("New")), UI::BadgeOptions{}.Accent());
                UI::Badge(S("danger"), Label(S("Failed")), UI::BadgeOptions{}.Danger());
                UI::HotKeyBadge(S("hotkey"), Input::PrimaryChord(Input::Keys::Character(u'k')));
                UI::Spinner(S("spinner"));
            }
            UI::EndContainer();
            EndSection();
        }

        void Type()
        {
            BeginSection(S("type"), S("Text"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::Text(S("primary"), Label(S("Primary text")));
                UI::Text(S("secondary"), Label(S("Secondary text")),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
                UI::Text(S("muted"), Label(S("Muted text")), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted)));
                UI::Text(S("mono"), Label(S("monospace()")), UI::TextOptions{}.FontFamily(UI::Theme::MonoFontFamily()));
            }
            UI::EndContainer();
            EndSection();
        }

        void Images()
        {
            BeginSection(S("images"), S("Images"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                const UI::Size side = UI::SizePixels(UI::Sp(48));
                UI::Image(S("logo"), g->Logo, UI::ImageOptions{}.Width(side).Height(side));
                UI::Image(S("logo_faded"), g->Logo, UI::ImageOptions{}.Width(side).Height(side).Opacity(0.6f));
                UI::Image(S("logo_cover"), g->Logo,
                    UI::ImageOptions{}.Width(UI::SizePixels(UI::Sp(96))).Height(side).Fit(UI::ImageFit::Cover).BorderRadius(UI::BorderRadius(UI::Sp(8))));
                UI::Image(S("logo_greyscale"), g->Logo, UI::ImageOptions{}.Width(side).Height(side).Adjustments({ .Saturation = 0.0f }));
                UI::Image(S("logo_levels"), g->Logo,
                    UI::ImageOptions{}.Width(side).Height(side).Adjustments({ .Black = 0.25f, .White = 0.75f, .Midtones = 1.5f, .Contrast = 1.25f }));
                Image::Info info = {};
                if (Image::GetInfo(g->Logo, &info))
                {
                    // A quarter turn, and a slight tilt whose turned corners fall outside the picture.
                    const f32 w = (f32)info.Width, h = (f32)info.Height;
                    const Renderer::ImageRegion turned = { w * 0.5f, h * 0.5f, h, w, 1.5707964f, false };
                    UI::Image(S("logo_turned"), g->Logo, UI::ImageOptions{}.Width(side).Height(side).Region(turned));
                    const f32 tilt = 0.5f;
                    const Renderer::ImageRegion tilted = { w * 0.5f, h * 0.5f, w * cosf(tilt) + h * sinf(tilt), w * sinf(tilt) + h * cosf(tilt), tilt, true };
                    UI::Image(S("logo_tilted"), g->Logo, UI::ImageOptions{}.Width(side).Height(side).Region(tilted));
                }
            }
            UI::EndContainer();
            EndSection();
        }
    }

    void Configure(Runtime::Config& config) { config.AppName = S("Gallery"); }

    void Initialize(SArena* permanentArena, SArena* frameArena, const SChar*)
    {
        (void)frameArena;
        g = SArena_PushAndZeroStruct(permanentArena, State);
        *g = {};
        g->Field = UI::TextInput::MakeState(permanentArena, 64);
        g->Search = UI::TextInput::MakeState(permanentArena, 64);
        g->ReadOnly = UI::TextInput::MakeState(permanentArena, 64);
        const SChar* readOnly = S("Read only");
        UI::TextInput::SetText(g->ReadOnly, readOnly, SStr_Length(readOnly));
        g->Accent = UI::ComboBox::MakeState(permanentArena);
        g->Picker = UI::ComboBox::MakeState(permanentArena);
        g->BarePicker = UI::ComboBox::MakeState(permanentArena);
        g->Dialog = UI::Modal::MakeState(permanentArena);
        Image::LoadResult logo = Image::LoadFromAppResource(S("assets/logo.png"));
        S_FAIL_IF(!logo.Succeeded(), S("The packaged app logo could not be loaded"));
        g->Logo = logo.Image;
        for (u32 i = 1; i < c_pageCount; i++) c_pages[i]->Initialize(permanentArena);
    }

    void Begin() {}

    void Build()
    {
        UI::BeginAppBar(S("app_bar"));
        {
            UI::Text(S("title"), Label(S("Gallery")));
            UI::AppBarPlatformControls();
        }
        UI::EndAppBar();

        const u16 gutter = UI::Sp(UI::Theme::Spacing::XXL);
        UI::BeginContainer(S("page"), UI::ElementOptions{}
                                          .Width(UI::SizeFill())
                                          .Height(UI::SizeFill())
                                          .Column()
                                          .Gap(gutter)
                                          .Padding(UI::Padding((u16)(UI::AppBarHeight() + gutter), gutter, gutter, gutter))
                                          .Overflow(UI::Overflow::Auto));
        {
            Appearance();
            UI::Divider(S("divider"));
            if (g->Page == 0)
            {
                Buttons();
                Fields();
                Selection();
                Badges();
                Type();
                Images();
            }
            else c_pages[g->Page]->Build();
        }
        UI::EndContainer();

        for (u32 i = 1; i < c_pageCount; i++) c_pages[i]->BuildLayers();

        if (UI::Modal::IsOpen(g->Dialog))
        {
            UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("Cancel")),
                UI::Modal::Button{}.Label(S("Delete")).Variant(UI::ButtonVariant::Danger) };
            UI::Modal::Result dialog = UI::Modal::Build(S("dialog"), g->Dialog,
                UI::Modal::Options{}.Title(S("Delete note?")).Message(S("This cannot be undone.")).Buttons(buttons, 2));
            if (dialog.ButtonIndex >= 0) UI::Modal::Close(g->Dialog);
        }
    }

    void End() {}

    void Shutdown() { Image::Release(&g->Logo); }
}
