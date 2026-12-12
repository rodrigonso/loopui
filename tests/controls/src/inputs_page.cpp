#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        constexpr u32 c_shownFiles = 4;

        struct Dropped
        {
            SChar Kinds[96] = {};
            SChar Files[c_shownFiles][260] = {};
            u32 FileCount = 0;
            SChar VirtualFiles[c_shownFiles][160] = {};
            u32 VirtualFileCount = 0;
            SChar Url[260] = {};
            SChar Text[160] = {};
            SChar HtmlImage[260] = {};
            SChar Image[64] = {};
        };

        struct State
        {
            Dropped LastDrop = {};
            ::Image::Handle DroppedImage = {};
            bool DropHovering = false;
            f32 Volume = 40.0f;
            f32 Opacity = 0.5f;
            f32 Rating = 3.0f;
            f32 VerticalLevel = 60.0f;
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
            UI::TextEditor::State* BareDocument = nullptr;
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
                g->VerticalLevel = UI::Slider(S("vertical_slider"), g->VerticalLevel,
                    UI::SliderOptions{}.Vertical().ShowTicks().TickInterval(25.0f).Height(UI::SizePixels(UI::Sp(100)))).Value;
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

                UI::NumberField::Result weight = UI::NumberField::Build(
                    S("weight_field"), g->WeightField, g->Weight, UI::NumberField::Options{}.Range(0.0, 50.0).Step(0.5).Suffix(S("kg")));
                if (weight.Changed) g->Weight = weight.Value;

                UI::NumberField::Build(S("max_field"), g->MaxField, 10.0, UI::NumberField::Options{}.Range(0.0, 10.0).Status(UI::ValidationState::Warning));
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
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::TextInput::Build(S("comment"), g->Comment,
                    UI::TextInput::Options{}.Multiline().MinLines(3).MaxLines(6).Placeholder(S("A comment that grows with its text")).Width(UI::SizePixels(UI::Sp(240))));
                UI::TextEditor::Build(S("document"), g->Document,
                    UI::TextEditor::Options{}.LineNumbers().Width(UI::SizePixels(UI::Sp(320))).Height(UI::SizePixels(UI::Sp(160))));
                UI::TextEditor::Build(S("log"), g->Log,
                    UI::TextEditor::Options{}.ReadOnly().ScrollPastEnd(false).WrapText(false).FontFamily(UI::Theme::MonoFontFamily())
                        .Width(UI::SizePixels(UI::Sp(320))).Height(UI::SizePixels(UI::Sp(160))));
                UI::TextEditor::Build(S("bare_editor"), g->BareDocument,
                    UI::TextEditor::Options{}.Bare().Placeholder(S("Bare text editor")).Width(UI::SizePixels(UI::Sp(280))).Height(UI::SizePixels(UI::Sp(160))));
            }
            UI::EndContainer();
            EndSection();
        }

        template <u32 N> void Keep(SChar (&into)[N], const SChar* text)
        {
            into[0] = 0;
            if (!text) return;
            const u32 length = SStr_Length(text);
            SStr_CopyCounted(into, N, text, length < N - 1 ? length : N - 2);
            if (length >= N - 1) SStr_Append(into, S("\u2026"));
        }

        void KeepDrop(const Input::DropPayload& payload)
        {
            Dropped& dropped = g->LastDrop;
            dropped = {};
            constexpr const SChar* c_kinds[] = { S("files"), S("virtual files"), S("links"), S("text"), S("HTML"), S("an image") };
            for (u32 i = 0; i < 6; i++)
            {
                if (!payload.Has(1u << i)) continue;
                if (dropped.Kinds[0]) SStr_Append(dropped.Kinds, S(", "));
                SStr_Append(dropped.Kinds, c_kinds[i]);
            }
            if (payload.Truncated) SStr_Append(dropped.Kinds, S(" (some left out)"));
            dropped.FileCount = payload.FileCount;
            for (u32 i = 0; i < payload.FileCount && i < c_shownFiles; i++) Keep(dropped.Files[i], payload.Files[i]);
            dropped.VirtualFileCount = payload.VirtualFileCount;
            for (u32 i = 0; i < payload.VirtualFileCount && i < c_shownFiles; i++)
            {
                const Input::DropVirtualFile& file = payload.VirtualFiles[i];
                SStr_Format(dropped.VirtualFiles[i], S("%s, %llu bytes"), file.Name, (unsigned long long)file.Size);
            }
            if (payload.UrlCount) Keep(dropped.Url, payload.Urls[0]);
            Keep(dropped.Text, payload.Text);
            Keep(dropped.HtmlImage, Input::FindHtmlImageSource(UI::GetArena(), payload.Html));
            ::Image::Release(&g->DroppedImage);
            if (payload.Has(Input::DropKind::Image))
            {
                SStr_Format(dropped.Image, S("%u \u00d7 %u PNG, %u bytes"), payload.Image.Width, payload.Image.Height, payload.Image.PngSize);
                const ::Image::LoadResult loaded = ::Image::LoadFromMemory(payload.Image.Png, payload.Image.PngSize);
                if (loaded.Succeeded()) g->DroppedImage = loaded.Image;
            }
        }

        const SChar* DragDescription(const Input::DropSummary& summary)
        {
            SChar* text = SArena_PushArrayRaw<SChar>(UI::GetArena(), 64);
            const u32 files = summary.FileCount + summary.VirtualFileCount;
            if (files) SStr_Format(text, 64, S("Release to drop %u file%s"), files, files == 1 ? S("") : S("s"));
            else if (summary.Has(Input::DropKind::Image)) SStr_Copy(text, 64, S("Release to drop the image"));
            else if (summary.Has(Input::DropKind::Urls)) SStr_Copy(text, 64, S("Release to drop the link"));
            else SStr_Copy(text, 64, S("Release to drop the text"));
            return text;
        }

        void Line(u32* line, const SChar* id, const SChar* label, const SChar* text)
        {
            if (!text[0]) return;
            UI::BeginContainer(UI::KeyedID(S("line"), (*line)++), RowOptions().Gap(UI::Sp(UI::Theme::Spacing::S)));
            UI::Text(S("label"), Label(label), UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)).FlexShrink(0));
            UI::Text(id, Label(text), UI::TextOptions{}.TextOverflow(Renderer::TextOverflow::Ellipsis));
            UI::EndContainer();
        }

        void DropZone()
        {
            BeginSection(S("drop_section"), S("Dropping from other apps"));
            const bool hovering = g->DropHovering;
            const UI::DropState drag = UI::GetDropState();
            UI::BeginContainer(S("drop_zone"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizePixels(UI::Sp(120)))
                                                   .Column()
                                                   .AlignItems(UI::AlignItems::Center)
                                                   .JustifyContent(UI::JustifyContent::Center)
                                                   .Gap(UI::Sp(UI::Theme::Spacing::XS))
                                                   .Border(UI::Border(1))
                                                   .BorderRadius(UI::BorderRadius(UI::Sp(8)))
                                                   .BorderColor(UI::Theme::GetColor(hovering ? UI::Theme::ColorToken::Accent : UI::Theme::ColorToken::BorderStrong))
                                                   .BackgroundColor(UI::Theme::GetColor(hovering ? UI::Theme::ColorToken::AccentSubtle : UI::Theme::ColorToken::Surface))
                                                   .Droppable());
            {
                const SChar* status = hovering ? DragDescription(drag.Summary)
                                    : drag.Active ? S("Bring it here")
                                                  : S("Drop files, a link, text or an image from another app");
                UI::Text(S("drop_status"), Label(status), UI::TextOptions{}.Bold(hovering));
                UI::Text(S("drop_hint"), Label(S("Files from a file manager, or a link or an image from a browser")),
                    UI::TextOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary)));
            }
            const UI::ElementResult zone = UI::EndContainer();
            g->DropHovering = zone.DropHovering();
            if (const Input::DropPayload* payload = zone.Dropped() ? UI::GetDropPayload(zone.Box->ID) : nullptr) KeepDrop(*payload);

            const Dropped& dropped = g->LastDrop;
            if (dropped.Kinds[0])
            {
                UI::BeginContainer(S("dropped"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                u32 line = 0;
                Line(&line, S("drop_kinds"), S("Dropped"), dropped.Kinds);
                for (u32 i = 0; i < dropped.FileCount && i < c_shownFiles; i++) Line(&line, UI::KeyedID(S("drop_file"), i), S("File"), dropped.Files[i]);
                if (dropped.FileCount > c_shownFiles)
                {
                    SChar more[32];
                    SStr_Format(more, S("%u more"), dropped.FileCount - c_shownFiles);
                    Line(&line, S("drop_more_files"), S("And"), more);
                }
                for (u32 i = 0; i < dropped.VirtualFileCount && i < c_shownFiles; i++)
                    Line(&line, UI::KeyedID(S("drop_virtual"), i), S("Virtual file"), dropped.VirtualFiles[i]);
                Line(&line, S("drop_url"), S("Link"), dropped.Url);
                Line(&line, S("drop_text"), S("Text"), dropped.Text);
                Line(&line, S("drop_html_image"), S("HTML image"), dropped.HtmlImage);
                Line(&line, S("drop_image"), S("Image"), dropped.Image);
                if (::Image::IsValid(g->DroppedImage))
                {
                    const UI::Size side = UI::SizePixels(UI::Sp(96));
                    UI::Image(S("drop_thumbnail"), g->DroppedImage, UI::ImageOptions{}.Width(side).Height(side).Fit(UI::ImageFit::Contain));
                }
                UI::EndContainer();
            }
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->QuantityField = UI::NumberField::MakeState();
            g->PriceField = UI::NumberField::MakeState();
            g->WeightField = UI::NumberField::MakeState();
            g->MaxField = UI::NumberField::MakeState();
            g->DisabledField = UI::NumberField::MakeState();
            g->Password = UI::TextInput::MakeState();
            g->RevealPassword = UI::TextInput::MakeState();
            g->DisabledPassword = UI::TextInput::MakeState();
            const SChar* seeded = S("open sesame");
            UI::TextInput::SetText(g->RevealPassword, seeded, (u32)SStr_Length(seeded));
            UI::TextInput::SetText(g->DisabledPassword, seeded, (u32)SStr_Length(seeded));
            g->Comment = UI::TextInput::MakeState(512);
            g->Document = UI::TextEditor::MakeState(4096);
            g->Log = UI::TextEditor::MakeState(4096);
            g->BareDocument = UI::TextEditor::MakeState(1024);
            const SChar* document = S("# Notes\n\nA text editor for documents: Enter inserts a newline, Tab indents,\nand long lines wrap to the editor's width.\n\n- Line numbers run down the left.\n- Undo and redo with Ctrl+Z and Ctrl+Y.\n");
            UI::TextEditor::SetText(g->Document, document, (u32)SStr_Length(document));
            const SChar* log = S("12:00:01 INFO  App started\n12:00:01 INFO  Loaded 3 notebooks\n12:00:02 WARN  Sync is paused while offline\n12:00:05 INFO  Saved note 'Groceries'\n12:00:09 INFO  Reconnected; sync resumed\n12:00:10 INFO  Pulled 2 changes\n12:00:14 ERROR Could not reach the attachment server, retrying in 30 s\n12:00:44 INFO  Attachment upload finished\n");
            UI::TextEditor::SetText(g->Log, log, (u32)SStr_Length(log));
            const SChar* bareDoc = S("Bare editor without chrome, border, or shadow.\nUseful for embedded notes and canvas editors.");
            UI::TextEditor::SetText(g->BareDocument, bareDoc, (u32)SStr_Length(bareDoc));
        }

        void Build()
        {
            Sliders();
            RadioGroups();
            NumberFields();
            PasswordFields();
            TextAreas();
            DropZone();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::NumberField::ReleaseState(g->QuantityField);
            UI::NumberField::ReleaseState(g->PriceField);
            UI::NumberField::ReleaseState(g->WeightField);
            UI::NumberField::ReleaseState(g->MaxField);
            UI::NumberField::ReleaseState(g->DisabledField);
            UI::TextInput::ReleaseState(g->Password);
            UI::TextInput::ReleaseState(g->RevealPassword);
            UI::TextInput::ReleaseState(g->DisabledPassword);
            UI::TextInput::ReleaseState(g->Comment);
            UI::TextEditor::ReleaseState(g->Document);
            UI::TextEditor::ReleaseState(g->Log);
            UI::TextEditor::ReleaseState(g->BareDocument);
            Image::Release(&g->DroppedImage);
        }
    }

    const Page InputsPage = { S("Inputs"), Initialize, Build, BuildLayers, Shutdown };
}