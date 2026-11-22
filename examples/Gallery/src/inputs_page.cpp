#include "loopui/pch.h"
#include "gallery.h"
#include "loopui/ui/components/radio_group.h"
#include "loopui/ui/components/slider.h"
#include "loopui/ui/components/text/number_field.h"
#include "loopui/ui/components/text/text_editor.h"
#include "loopui/ui/components/text/text_input.h"

namespace Gallery
{
    namespace
    {
        struct State
        {
            f32 Volume = 40.0f;
            f32 Opacity = 0.5f;
            f32 Rating = 3.0f;
            f32 PriceLow = 20.0f;
            f32 PriceHigh = 80.0f;
            i32 Plan = 1;
            i32 Align = 0;
            i32 Shipping = -1;
            f64 Quantity = 1.0;
            f64 Price = 19.99;
            f64 Weight = 2.5;
            UI::NumberField::State* QuantityField = nullptr;
            UI::NumberField::State* PriceField = nullptr;
            UI::NumberField::State* WeightField = nullptr;
            UI::NumberField::State* MaxField = nullptr;
            UI::NumberField::State* DisabledField = nullptr;
            UI::TextInput::State* Password = nullptr;
            UI::TextInput::State* RevealPassword = nullptr;
            UI::TextInput::State* DisabledPassword = nullptr;
            UI::TextInput::State* Comment = nullptr;
            UI::TextEditor::State* Document = nullptr;
            UI::TextEditor::State* Log = nullptr;
        };

        State* g = nullptr;

        void Sliders()
        {
            BeginSection(S("sliders"), S("Sliders"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                g->Volume = UI::Slider(S("volume_slider"), g->Volume).Value;
                g->Opacity = UI::Slider(S("opacity_slider"), g->Opacity, UI::SliderOptions{}.Range(0.0f, 1.0f).Step(0.05f).ShowValue().Decimals(2)).Value;
                g->Rating = UI::Slider(S("rating_slider"), g->Rating, UI::SliderOptions{}.Range(1.0f, 5.0f).Step(1.0f).ShowValue()).Value;
            }
            UI::EndContainer();
            UI::BeginContainer(S("bounds_row"), RowOptions());
            {
                UI::Slider(S("min_slider"), 0.0f, UI::SliderOptions{}.ShowValue());
                UI::Slider(S("max_slider"), 100.0f, UI::SliderOptions{}.ShowValue());
                UI::Slider(S("disabled_slider"), 60.0f, UI::SliderOptions{}.ShowValue().Disabled());
            }
            UI::EndContainer();
            UI::BeginContainer(S("range_row"), RowOptions());
            {
                UI::RangeSliderResult price = UI::RangeSlider(S("price_range"), g->PriceLow, g->PriceHigh, UI::SliderOptions{}.Step(5.0f).ShowValue());
                g->PriceLow = price.Low;
                g->PriceHigh = price.High;
                UI::RangeSlider(S("disabled_range"), 30.0f, 70.0f, UI::SliderOptions{}.ShowValue().Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void RadioGroups()
        {
            BeginSection(S("radio_groups"), S("Radio groups"));
            UI::BeginContainer(S("row"), RowOptions().Height(UI::SizeFit()).AlignItems(UI::AlignItems::Start).Gap(UI::Sp(UI::Theme::Spacing::XXL)));
            {
                const UI::RadioGroupItem plans[] = { { Label(S("Free")) }, { Label(S("Pro")) }, { Label(S("Team")) }, { Label(S("Enterprise")), true } };
                g->Plan = UI::RadioGroup(S("plan_radio"), plans, 4, g->Plan).Selected;

                const UI::RadioGroupItem shipping[] = { { Label(S("Standard")) }, { Label(S("Express")) } };
                g->Shipping = UI::RadioGroup(S("shipping_radio"), shipping, 2, g->Shipping).Selected;

                const UI::RadioGroupItem locked[] = { { Label(S("Monthly")) }, { Label(S("Yearly")) } };
                UI::RadioGroup(S("disabled_radio"), locked, 2, 1, UI::RadioGroupOptions{}.Disabled());
            }
            UI::EndContainer();
            UI::BeginContainer(S("horizontal_row"), RowOptions());
            {
                const UI::RadioGroupItem aligns[] = { { Label(S("Left")) }, { Label(S("Center")) }, { Label(S("Right")) } };
                g->Align = UI::RadioGroup(S("align_radio"), aligns, 3, g->Align, UI::RadioGroupOptions{}.Row()).Selected;
            }
            UI::EndContainer();
            EndSection();
        }

        void NumberFields()
        {
            BeginSection(S("number_fields"), S("Number fields"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                UI::NumberField::Result quantity =
                    UI::NumberField::Build(S("quantity_field"), g->QuantityField, g->Quantity, UI::NumberField::Options{}.Range(0.0, 10.0));
                if (quantity.Changed) g->Quantity = quantity.Value;

                UI::NumberField::Result price = UI::NumberField::Build(
                    S("price_field"), g->PriceField, g->Price, UI::NumberField::Options{}.Min(0.0).Step(0.25).Decimals(2));
                if (price.Changed) g->Price = price.Value;

                UI::NumberField::BeginBuild(S("weight_field"), g->WeightField, g->Weight, UI::NumberField::Options{}.Range(0.0, 50.0).Step(0.5));
                UI::Text(S("unit"), Label(S("kg")), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)).FlexShrink(0));
                UI::NumberField::Result weight = UI::NumberField::EndBuild(g->WeightField);
                if (weight.Changed) g->Weight = weight.Value;

                UI::NumberField::Build(S("max_field"), g->MaxField, 10.0, UI::NumberField::Options{}.Range(0.0, 10.0));
                UI::NumberField::Build(S("disabled_field"), g->DisabledField, 42.0, UI::NumberField::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void PasswordFields()
        {
            BeginSection(S("password_fields"), S("Password fields"));
            UI::BeginContainer(S("row"), RowOptions());
            {
                const UI::Size width = UI::SizePixels(UI::Sp(200));
                UI::TextInput::Build(S("password_field"), g->Password, UI::TextInput::Options{}.Password().Placeholder(S("Password")).Width(width));
                UI::TextInput::Build(
                    S("reveal_password"), g->RevealPassword, UI::TextInput::Options{}.Password().Revealable().Placeholder(S("Password")).Width(width));
                UI::TextInput::Build(S("disabled_password"), g->DisabledPassword, UI::TextInput::Options{}.Password().Disabled().Width(width));
            }
            UI::EndContainer();
            EndSection();
        }

        void TextAreas()
        {
            BeginSection(S("text_areas"), S("Multiline text"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start));
            {
                UI::TextInput::Build(S("comment"), g->Comment,
                    UI::TextInput::Options{}.Multiline().MinLines(3).MaxLines(6).Placeholder(S("A comment that grows with its text")).Width(UI::SizePixels(UI::Sp(240))));
                UI::TextEditor::Build(S("document"), g->Document,
                    UI::TextEditor::Options{}.LineNumbers().Width(UI::SizePixels(UI::Sp(320))).Height(UI::SizePixels(UI::Sp(160))));
                UI::TextEditor::Build(S("log"), g->Log,
                    UI::TextEditor::Options{}.ReadOnly().ScrollPastEnd(false).WrapText(false).FontFamily(UI::Theme::MonoFontFamily())
                        .Width(UI::SizePixels(UI::Sp(320))).Height(UI::SizePixels(UI::Sp(160))));
            }
            UI::EndContainer();
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_PushAndZeroStruct(permanentArena, State);
            *g = {};
            g->QuantityField = UI::NumberField::MakeState(permanentArena);
            g->PriceField = UI::NumberField::MakeState(permanentArena);
            g->WeightField = UI::NumberField::MakeState(permanentArena);
            g->MaxField = UI::NumberField::MakeState(permanentArena);
            g->DisabledField = UI::NumberField::MakeState(permanentArena);
            g->Password = UI::TextInput::MakeState(permanentArena);
            g->RevealPassword = UI::TextInput::MakeState(permanentArena);
            g->DisabledPassword = UI::TextInput::MakeState(permanentArena);
            const SChar* seeded = S("open sesame");
            UI::TextInput::SetText(g->RevealPassword, seeded, (u32)SStr_Length(seeded));
            UI::TextInput::SetText(g->DisabledPassword, seeded, (u32)SStr_Length(seeded));
            g->Comment = UI::TextInput::MakeState(permanentArena, 512);
            g->Document = UI::TextEditor::MakeState(permanentArena, 4096);
            g->Log = UI::TextEditor::MakeState(permanentArena, 4096);
            const SChar* document = S("# Notes\n\nA text editor for documents: Enter inserts a newline, Tab indents,\nand long lines wrap to the editor's width.\n\n- Line numbers run down the left.\n- Undo and redo with Ctrl+Z and Ctrl+Y.\n");
            UI::TextEditor::SetText(g->Document, document, (u32)SStr_Length(document));
            const SChar* log = S("12:00:01 INFO  App started\n12:00:01 INFO  Loaded 3 notebooks\n12:00:02 WARN  Sync is paused while offline\n12:00:05 INFO  Saved note 'Groceries'\n12:00:09 INFO  Reconnected; sync resumed\n12:00:10 INFO  Pulled 2 changes\n12:00:14 ERROR Could not reach the attachment server, retrying in 30 s\n12:00:44 INFO  Attachment upload finished\n");
            UI::TextEditor::SetText(g->Log, log, (u32)SStr_Length(log));
        }

        void Build()
        {
            Sliders();
            RadioGroups();
            NumberFields();
            PasswordFields();
            TextAreas();
        }

        void BuildLayers() {}
    }

    const Page InputsPage = { S("Inputs"), Initialize, Build, BuildLayers };
}