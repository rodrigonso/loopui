#include "loopui/loopui.h"
#include "controls.h"
#include "loopui_shaders/Grayscale.h"

namespace Controls
{
    namespace
    {
        struct State
        {
            UI::TextInput::State* Field = nullptr;
            UI::TextInput::State* Search = nullptr;
            UI::TextInput::State* ReadOnly = nullptr;
            UI::TextInput::State* ErrorField = nullptr;
            UI::TextInput::State* DisabledField = nullptr;
            UI::ComboBox::State* Picker = nullptr;
            UI::ComboBox::State* BarePicker = nullptr;
            UI::Modal::State* Dialog = nullptr;
            ::Image::Handle Logo = {};
            f32 Grayscale = 1.0f;
            i64 Fruit = 0;
            i64 BareFruit = 2;
            bool Checked = true;
            bool On = true;
            bool Starred = false;
            bool Pinned = false;
            UI::Checkbox::CheckState TriState = UI::Checkbox::CheckState::Indeterminate;
            u32 CustomClicks = 0;
            i32 Segment = 0;
        };

        State* g = nullptr;

        constexpr const SChar* c_fruits[] = { S("Apple"), S("Banana"), S("Cherry"), S("Damson") };
        constexpr u32 c_fruitCount = sizeof(c_fruits) / sizeof(c_fruits[0]);

        void Buttons()
        {
            BeginSection(S("buttons"), S("Buttons"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::Button::Build(S("btn_secondary"), Label(S("Secondary")));
                UI::Button::Build(S("btn_primary"), Label(S("Primary")), UI::Button::Options{}.Primary());
                UI::Button::Build(S("btn_outline"), Label(S("Outline")), UI::Button::Options{}.Outline());
                UI::Button::Build(S("btn_ghost"), Label(S("Ghost")), UI::Button::Options{}.Ghost());
                UI::Button::Build(S("btn_danger"), Label(S("Delete")), UI::Button::Options{}.Danger());
                UI::Button::Build(S("btn_disabled"), Label(S("Disabled")), UI::Button::Options{}.Disabled());
                UI::Button::Build(S("btn_loading"), Label(S("Saving")), UI::Button::Options{}.Primary().Loading());
                if (UI::Button::Build(S("btn_toggled"), Label(S("Pin")), UI::Button::Options{}.Toggled(g->Pinned)).Activated()) g->Pinned = !g->Pinned;
                UI::Button::BuildIcon(S("btn_icon"), UI::IconId::Search, UI::Button::Options{}.Ghost());
                if (UI::Button::Build(S("open_dialog"), Label(S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                UI::Button::Begin(S("custom_button"), UI::Button::Options{}.Outline().Draggable(UI::DragMode::Threshold));
                {
                    UI::Icon(S("icon"), UI::IconId::Add);
                    UI::Text(S("label"), Label(S("Custom")));
                    UI::Badge::Build(S("count"), FormatCount(S("%u"), g->CustomClicks), UI::Badge::Options{}.Accent());
                }
                if (UI::Button::End().Activated()) g->CustomClicks++;
            }
            UI::EndContainer();
            EndSection();
        }

        void Fields()
        {
            BeginSection(S("fields"), S("Fields"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::TextInput::Build(S("field"), g->Field, UI::TextInput::Options{}.Placeholder(S("Name")).Width(UI::SizePixels(UI::Sp(170))));
                UI::TextInput::Build(S("search"), g->Search,
                    UI::TextInput::Options{}.Placeholder(S("Search")).LeadingIcon(UI::IconId::Search).Bare().Width(UI::SizePixels(UI::Sp(150))));
                UI::TextInput::Build(S("read_only"), g->ReadOnly, UI::TextInput::Options{}.ReadOnly().Width(UI::SizePixels(UI::Sp(130))));
                UI::TextInput::Build(S("error_field"), g->ErrorField,
                    UI::TextInput::Options{}.Placeholder(S("Error")).Status(UI::ValidationState::Error).Width(UI::SizePixels(UI::Sp(130))));
                UI::TextInput::Build(S("disabled_input"), g->DisabledField, UI::TextInput::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(130))));
                BuildCombo(S("picker"), S("picker_popup"), g->Picker, c_fruits, c_fruitCount, &g->Fruit);
                BuildCombo(S("bare_picker"), S("bare_picker_popup"), g->BarePicker, c_fruits, c_fruitCount, &g->BareFruit,
                    UI::ComboBox::TriggerOptions{}.Bare());
            }
            UI::EndContainer();
            EndSection();
        }

        void Selection()
        {
            BeginSection(S("selection"), S("Selection"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                if (UI::Checkbox::Build(S("checkbox"), g->Checked, Label(S("Checked"))).Toggled) g->Checked = !g->Checked;
                UI::Checkbox::Build(S("unchecked"), false, Label(S("Unchecked")));
                if (UI::Checkbox::Build(S("mixed_checkbox"), g->TriState, Label(S("Mixed"))).Toggled)
                    g->TriState = g->TriState == UI::Checkbox::CheckState::Checked ? UI::Checkbox::CheckState::Unchecked : UI::Checkbox::CheckState::Checked;
                UI::Checkbox::Build(S("disabled_checkbox"), true, Label(S("Disabled")), UI::Checkbox::Options{}.Disabled());
                if (UI::Checkbox::Build(S("checkbox_button"), g->Starred, Label(S("Starred")), UI::Checkbox::Options{}.Framed()).Toggled) g->Starred = !g->Starred;
                if (UI::Toggle::Build(S("toggle"), g->On, Label(S("On"))).Toggled) g->On = !g->On;
                UI::Toggle::Build(S("toggle_off"), false, Label(S("Off")));
                UI::Toggle::Build(S("toggle_disabled"), true, Label(S("Locked")), UI::Toggle::Options{}.Disabled());

                const SChar* views[] = { S("List"), S("Grid"), S("Board") };
                const i32 picked = Segmented(S("segmented"), views, g->Segment);
                if (picked >= 0) g->Segment = picked;
            }
            UI::EndContainer();
            EndSection();
        }

        void BadgesAndMedia()
        {
            BeginSection(S("badges"), S("Badges, text and images"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::Badge::Build(S("badge_neutral"), Label(S("Draft")));
                UI::Badge::Build(S("badge_accent"), Label(S("New")), UI::Badge::Options{}.Accent());
                UI::Badge::Build(S("badge_success"), Label(S("Ready")), UI::Badge::Options{}.Success());
                UI::Badge::Build(S("badge_warning"), Label(S("Pending")), UI::Badge::Options{}.Warning());
                UI::Badge::Build(S("badge_danger"), Label(S("Failed")), UI::Badge::Options{}.Danger());
                UI::Badge::Build(S("badge_dot"), SString{}, UI::Badge::Options{}.Success().Dot());
                UI::Badge::BuildCount(S("badge_count"), 120, 99, UI::Badge::Options{}.Accent());
                UI::Badge::BuildHotKey(S("hotkey"), Input::PrimaryChord(Input::Keys::Character(u'k')));
                UI::Spinner(S("spinner"));

                UI::Text(S("text_primary"), Label(S("Primary")));
                UI::Text(S("text_secondary"), Label(S("Secondary")), SecondaryText());
                UI::Text(S("text_muted"), Label(S("Muted")), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted)));
                UI::Text(S("text_mono"), Label(S("mono()")), UI::TextOptions{}.FontFamily(UI::Theme::MonoFontFamily()));

                const UI::Size side = UI::SizePixels(UI::Sp(40));
                UI::Image(S("logo"), g->Logo, UI::ImageOptions{}.Width(side).Height(side));
                UI::Image(S("logo_faded"), g->Logo, UI::ImageOptions{}.Width(side).Height(side).Opacity(0.6f));
                UI::Image(S("logo_cover"), g->Logo,
                    UI::ImageOptions{}.Width(UI::SizePixels(UI::Sp(80))).Height(side).Fit(UI::ImageFit::Cover).BorderRadius(UI::BorderRadius(UI::Sp(8))));
                UI::Image(S("image_fallback"), ::Image::Handle{},
                    UI::ImageOptions{}.Width(side).Height(side).FallbackIcon(UI::IconId::Picture).BorderRadius(UI::BorderRadius(UI::Sp(8))));
                UI::Text(S("grayscale_label"), Label(S("Grayscale")));
                const auto slider = UI::Slider::Build(S("grayscale"), g->Grayscale,
                    UI::Slider::Options{}.Range(0, 1).Step(0.05f).Width(UI::SizePixels(UI::Sp(120))));
                if (slider.Changed) g->Grayscale = slider.Value;
                UI::Image(S("logo_effect"), g->Logo, UI::ImageOptions{}.Width(side).Height(side)
                    .Transform(Matrix3x2::Scale(0.8f, 0.8f) * Matrix3x2::Rotation(LoopUI::PI / 8))
                    .Shader(ImageShaders::Grayscale, { g->Grayscale }));
            }
            UI::EndContainer();
            EndSection();
        }

        void GridMatrix()
        {
            BeginSection(S("grid_section"), S("Grid"));
            UI::BeginGrid(S("matrix_grid"), UI::GridOptions{}.Columns(3).Gap(UI::Sp(UI::Theme::Spacing::S)).Width(UI::SizeFill()));
            {
                for (u32 i = 0; i < 6; i++)
                {
                    UI::Card::Begin(UI::KeyedID(S("grid_cell"), i), UI::Card::Options{}.Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S))));
                    UI::Text(S("label"), FormatCount(S("Cell %u"), i + 1));
                    UI::Card::End();
                }
            }
            UI::EndGrid();
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->Field = UI::TextInput::MakeState(64);
            g->Search = UI::TextInput::MakeState(64);
            g->ReadOnly = UI::TextInput::MakeState(64);
            g->ErrorField = UI::TextInput::MakeState(64);
            g->DisabledField = UI::TextInput::MakeState(64);
            SetInputText(g->ReadOnly, S("Read only"));
            SetInputText(g->DisabledField, S("Locked"));
            g->Picker = UI::ComboBox::MakeState();
            g->BarePicker = UI::ComboBox::MakeState();
            g->Dialog = UI::Modal::MakeState();
            ::Image::LoadResult logo = ::Image::LoadFromResource(S("assets/logo.png"));
            S_FAIL_IF(!logo.Succeeded(), S("The packaged app logo could not be loaded"));
            g->Logo = logo.Image;
        }

        void Build()
        {
            Buttons();
            Fields();
            Selection();
            BadgesAndMedia();
            GridMatrix();
        }

        void BuildLayers()
        {
            UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("Cancel")),
                UI::Modal::Button{}.Label(S("Delete")).Variant(UI::Button::Variant::Danger) };
            const UI::Modal::Result dialog = UI::Modal::Build(S("dialog"), g->Dialog,
                UI::Modal::Options{}.Title(S("Delete note?")).Message(S("This cannot be undone.")).Buttons(buttons, 2));
            if (dialog.ButtonIndex >= 0) UI::Modal::Close(g->Dialog);
        }

        void Shutdown()
        {
            UI::TextInput::ReleaseState(g->Field);
            UI::TextInput::ReleaseState(g->Search);
            UI::TextInput::ReleaseState(g->ReadOnly);
            UI::TextInput::ReleaseState(g->ErrorField);
            UI::TextInput::ReleaseState(g->DisabledField);
            UI::ComboBox::ReleaseState(g->Picker);
            UI::ComboBox::ReleaseState(g->BarePicker);
            UI::Modal::ReleaseState(g->Dialog);
            ::Image::Release(&g->Logo);
        }
    }

    const Page CorePage = { S("Core"), Initialize, Build, BuildLayers, Shutdown };
}
