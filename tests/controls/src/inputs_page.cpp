#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        struct State
        {
            f32 Volume = 40.0f;
            f32 Opacity = 0.75f;
            f32 Rating = 3.0f;
            f32 MinSlider = 0.0f;
            f32 MaxSlider = 100.0f;
            f32 RangeLow = 20.0f;
            f32 RangeHigh = 80.0f;
            f32 Vertical = 50.0f;
            i32 Plan = 1;
            i32 Shipping = -1;
            i32 Align = 0;

            UI::NumberField::State* Quantity = nullptr;
            UI::NumberField::State* Price = nullptr;
            UI::NumberField::State* Weight = nullptr;
            UI::NumberField::State* MaxField = nullptr;
            UI::NumberField::State* DisabledNum = nullptr;
            f64 QuantityVal = 1.0;
            f64 PriceVal = 19.99;
            f64 WeightVal = 2.5;
            f64 MaxVal = 10.0;
            f64 DisabledVal = 42.0;

            UI::TextInput::State* Password = nullptr;
            UI::TextInput::State* RevealPassword = nullptr;
            UI::TextInput::State* DisabledPassword = nullptr;

            UI::TextInput::State* FormEmail = nullptr;
            UI::TextInput::State* FormProject = nullptr;
            bool FormInvalid = true;

            UI::TextInput::State* Comment = nullptr;
            UI::TextEditor::State* Document = nullptr;
            UI::DropdownMenu::State* DocumentMenu = nullptr;
            UI::TextEditor::WhitespaceMode Whitespace = UI::TextEditor::WhitespaceMode::None;
            UI::TextEditor::FindBarState* FindBar = nullptr;
            UI::TextEditor::State* Log = nullptr;
            UI::TextEditor::State* BareEditor = nullptr;
            UI::Markdown::State* Notes = nullptr;
            UI::Markdown::Actions Formatting = {};
            UI::Markdown::Mode NotesMode = UI::Markdown::Mode::Wysiwyg;

            UI::TagInput::State* Tags = nullptr;
            UI::TagInput::State* TagsBare = nullptr;
            UI::TagInput::State* TagsDisabled = nullptr;

            u32 FileDropAccepted = 0;
            u32 FileDropRejected = 0;
            u32 FileDropBrowses = 0;

            u32 DropCount = 0;
            u32 DropKinds = 0;
            SChar DropFiles[4][260] = {};
            u32 DropFileCount = 0;
            SChar DropVirtual[4][128] = {};
            u32 DropVirtualCount = 0;
            SChar DropUrl[260] = {};
            SChar DropText[256] = {};
            SChar DropHtmlImage[260] = {};
            SChar DropImageInfo[64] = {};
            ::Image::Handle DropThumb = {};
        };

        State* g = nullptr;

        void CopyBounded(SChar* dst, u32 cap, const SChar* src)
        {
            if (cap == 0) return;
            if (!src)
            {
                dst[0] = 0;
                return;
            }
            SStr_Copy(dst, cap, src);
        }

        void Sliders()
        {
            BeginSection(S("sliders"), S("Sliders"));
            UI::BeginContainer(S("row"), RowOptions().FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::Slider::Result r = UI::Slider::Build(S("volume_slider"), g->Volume, UI::Slider::Options{}.Width(UI::SizePixels(UI::Sp(180))));
                if (r.Changed) g->Volume = r.Value;

                r = UI::Slider::Build(S("opacity_slider"), g->Opacity, UI::Slider::Options{}.Range(0.0f, 1.0f).Step(0.05f).Width(UI::SizePixels(UI::Sp(160))));
                if (r.Changed) g->Opacity = r.Value;

                r = UI::Slider::Build(S("rating_slider"), g->Rating, UI::Slider::Options{}.Range(1.0f, 5.0f).Step(1.0f).Width(UI::SizePixels(UI::Sp(140))));
                if (r.Changed) g->Rating = r.Value;

                r = UI::Slider::Build(S("min_slider"), g->MinSlider, UI::Slider::Options{}.Width(UI::SizePixels(UI::Sp(120))));
                if (r.Changed) g->MinSlider = r.Value;

                r = UI::Slider::Build(S("max_slider"), g->MaxSlider, UI::Slider::Options{}.Width(UI::SizePixels(UI::Sp(120))));
                if (r.Changed) g->MaxSlider = r.Value;

                UI::Slider::Build(S("disabled_slider"), 60.0f, UI::Slider::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(120))));

                const UI::Slider::RangeResult rr = UI::Slider::BuildRange(S("price_range"), g->RangeLow, g->RangeHigh,
                    UI::Slider::Options{}.Range(0.0f, 100.0f).Step(5.0f).Width(UI::SizePixels(UI::Sp(200))));
                if (rr.Changed)
                {
                    g->RangeLow = rr.Low;
                    g->RangeHigh = rr.High;
                }

                UI::Slider::BuildRange(S("disabled_range"), 30.0f, 70.0f, UI::Slider::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(160))));

                r = UI::Slider::Build(S("vertical_slider"), g->Vertical, UI::Slider::Options{}.Vertical().Height(UI::SizePixels(UI::Sp(96))));
                if (r.Changed) g->Vertical = r.Value;
            }
            UI::EndContainer();
            EndSection();
        }

        void RadioGroups()
        {
            BeginSection(S("radio_groups"), S("Radio groups"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                const UI::RadioGroup::Item plans[] = {
                    { Label(S("Free")) },
                    { Label(S("Pro")) },
                    { Label(S("Team")) },
                    { Label(S("Enterprise")), true },
                };
                const UI::RadioGroup::Result pr = UI::RadioGroup::Build(S("plan_radio"), plans, 4, g->Plan);
                if (pr.Changed) g->Plan = pr.Selected;

                const UI::RadioGroup::Item shipping[] = { { Label(S("Standard")) }, { Label(S("Express")) } };
                const UI::RadioGroup::Result sr = UI::RadioGroup::Build(S("shipping_radio"), shipping, 2, g->Shipping);
                if (sr.Changed) g->Shipping = sr.Selected;

                UI::RadioGroup::Build(S("disabled_radio"), shipping, 2, 0, UI::RadioGroup::Options{}.Disabled());

                const UI::RadioGroup::Item aligns[] = { { Label(S("Left")) }, { Label(S("Center")) }, { Label(S("Right")) } };
                const UI::RadioGroup::Result ar = UI::RadioGroup::Build(S("align_radio"), aligns, 3, g->Align, UI::RadioGroup::Options{}.Row());
                if (ar.Changed) g->Align = ar.Selected;
            }
            UI::EndContainer();
            EndSection();
        }

        void NumberFields()
        {
            BeginSection(S("number_fields"), S("Number fields"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::NumberField::Result r = UI::NumberField::Build(S("quantity_field"), g->Quantity, g->QuantityVal,
                    UI::NumberField::Options{}.Range(0.0, 10.0).Step(1.0).Width(UI::SizePixels(UI::Sp(130))));
                if (r.Changed) g->QuantityVal = r.Value;

                r = UI::NumberField::Build(S("price_field"), g->Price, g->PriceVal,
                    UI::NumberField::Options{}.Min(0.0).Step(0.25).Decimals(2).Width(UI::SizePixels(UI::Sp(140))));
                if (r.Changed) g->PriceVal = r.Value;

                r = UI::NumberField::Build(S("weight_field"), g->Weight, g->WeightVal,
                    UI::NumberField::Options{}.Range(0.0, 50.0).Step(0.5).Decimals(1).Suffix(S("kg")).Width(UI::SizePixels(UI::Sp(150))));
                if (r.Changed) g->WeightVal = r.Value;

                r = UI::NumberField::Build(S("max_field"), g->MaxField, g->MaxVal,
                    UI::NumberField::Options{}.Range(0.0, 10.0).Status(UI::ValidationState::Warning).Width(UI::SizePixels(UI::Sp(130))));
                if (r.Changed) g->MaxVal = r.Value;

                UI::NumberField::Build(S("disabled_field"), g->DisabledNum, g->DisabledVal,
                    UI::NumberField::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(130))));
            }
            UI::EndContainer();
            EndSection();
        }

        void Passwords()
        {
            BeginSection(S("password_fields"), S("Passwords"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::TextInput::Build(S("password_field"), g->Password,
                    UI::TextInput::Options{}.Password().Placeholder(S("Password")).Width(UI::SizePixels(UI::Sp(200))));
                UI::TextInput::Build(S("reveal_password"), g->RevealPassword,
                    UI::TextInput::Options{}.Password().Revealable().Width(UI::SizePixels(UI::Sp(200))));
                UI::TextInput::Build(S("disabled_password"), g->DisabledPassword,
                    UI::TextInput::Options{}.Password().Disabled().Width(UI::SizePixels(UI::Sp(200))));
            }
            UI::EndContainer();
            EndSection();
        }

        void FormFields()
        {
            BeginSection(S("form_fields"), S("Form fields"));
            UI::Toggle::Begin(S("ff_toggle_error"), g->FormInvalid);
            UI::Icon(S("validation_icon"), UI::IconId::Warning);
            UI::Text(S("validation_label"), Label(S("Simulate validation error")));
            if (UI::Toggle::End().Toggled)
                g->FormInvalid = !g->FormInvalid;

            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                const UI::ValidationState status = g->FormInvalid ? UI::ValidationState::Error : UI::ValidationState::Success;
                const SChar* msg = g->FormInvalid ? S("Enter a valid work email") : S("Looks good");
                UI::FormField::Begin(S("ff_email"),
                    UI::FormField::Options{}
                        .Label(Label(S("Work email")))
                        .HelperText(Label(S("Used for receipts")))
                        .Message(Label(msg))
                        .Status(status)
                        .Required()
                        .Width(UI::SizePixels(UI::Sp(280))));
                UI::TextInput::Build(S("ff_email_input"), g->FormEmail,
                    UI::TextInput::Options{}.Placeholder(S("you@example.com")).Status(status).Width(UI::SizeFill()));
                UI::FormField::End();

                UI::FormField::Begin(S("ff_project"),
                    UI::FormField::Options{}
                        .Label(Label(S("Project")))
                        .Horizontal()
                        .LabelWidth(UI::SizePixels(UI::Sp(84)))
                        .Width(UI::SizePixels(UI::Sp(300))));
                UI::TextInput::Build(S("ff_project_input"), g->FormProject,
                    UI::TextInput::Options{}.Placeholder(S("loopui-app")).Width(UI::SizeFill()));
                UI::FormField::End();
            }
            UI::EndContainer();
            EndSection();
        }

        void Editors()
        {
            BeginSection(S("editors"), S("Multiline and text editor"));
            UI::BeginContainer(S("editor_actions"), RowOptions().FlexWrap());
            if (UI::Button::Build(S("open_find"), Label(S("Find & Replace")), UI::Button::Options{}.Small()).Activated())
                UI::TextEditor::OpenFindBar(g->FindBar, true);
            UI::Text(S("whitespace_label"), Label(S("Whitespace")), SecondaryText());
            const SChar* modes[] = { S("None"), S("Selection"), S("Boundary"), S("Trailing"), S("All") };
            const i32 picked = Segmented(S("whitespace"), modes, (i32)g->Whitespace);
            if (picked >= 0) g->Whitespace = (UI::TextEditor::WhitespaceMode)picked;
            UI::EndContainer();

            UI::TextEditor::BuildFindBar(S("doc_find_bar"), g->Document, g->FindBar);

            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::TextInput::Build(S("comment"), g->Comment,
                    UI::TextInput::Options{}.Multiline().Placeholder(S("Write a comment")).Width(UI::SizePixels(UI::Sp(240))).Height(UI::SizePixels(UI::Sp(110))));
                const auto document = UI::TextEditor::Build(S("document"), g->Document,
                    UI::TextEditor::Options{}.LineNumbers().TabWidth(4).RenderWhitespace(g->Whitespace)
                        .Width(UI::SizePixels(UI::Sp(300))).Height(UI::SizePixels(UI::Sp(140))));
                UI::DropdownMenu::HandleContextMenu(g->DocumentMenu, document);
                UI::TextEditor::Build(S("log"), g->Log,
                    UI::TextEditor::Options{}.ReadOnly().FontFamily(UI::Theme::MonoFontFamily()).Width(UI::SizePixels(UI::Sp(220))).Height(UI::SizePixels(UI::Sp(110))));
                UI::TextEditor::Build(S("bare_editor"), g->BareEditor,
                    UI::TextEditor::Options{}.Bare().Placeholder(S("Bare editor")).Width(UI::SizePixels(UI::Sp(200))).Height(UI::SizePixels(UI::Sp(90))));
            }
            UI::EndContainer();

            UI::DropdownMenu::Begin(S("document_menu"), g->DocumentMenu, {});
            if (UI::DropdownMenu::AcceptsContent(g->DocumentMenu))
            {
                const auto range = UI::TextEditor::Selection(g->Document);
                const auto copy = UI::DropdownMenu::BuildItem(S("document_copy"), g->DocumentMenu, Label(S("Copy")),
                    UI::DropdownMenu::ItemOptions{}.Disabled(range.Start == range.End));
                if (copy.Activated())
                {
                    const auto text = UI::TextEditor::Text(g->Document);
                    Clipboard::SetText(text.Data + range.Start, range.End - range.Start);
                }
            }
            UI::DropdownMenu::End(g->DocumentMenu);
            EndSection();
        }

        void Tags()
        {
            BeginSection(S("tag_inputs"), S("Tag inputs"));
            UI::BeginContainer(S("row"), WrapRowOptions());
            {
                UI::TagInput::Build(S("tags"), g->Tags, UI::TagInput::Options{}.Placeholder(S("Add tag")).Width(UI::SizePixels(UI::Sp(320))));
                UI::TagInput::Build(S("tags_bare"), g->TagsBare, UI::TagInput::Options{}.Bare().Placeholder(S("Bare tags")).Width(UI::SizePixels(UI::Sp(200))));
                UI::TagInput::Build(S("tags_disabled"), g->TagsDisabled, UI::TagInput::Options{}.Disabled().Width(UI::SizePixels(UI::Sp(220))));
            }
            UI::EndContainer();
            EndSection();
        }

        void RecordDrop(const ::Input::DropPayload* payload)
        {
            g->DropCount++;
            g->DropKinds = payload->Kinds;
            g->DropFileCount = payload->FileCount < 4 ? payload->FileCount : 4;
            for (u32 i = 0; i < g->DropFileCount; i++) CopyBounded(g->DropFiles[i], 260, payload->Files[i]);
            g->DropVirtualCount = payload->VirtualFileCount < 4 ? payload->VirtualFileCount : 4;
            for (u32 i = 0; i < g->DropVirtualCount; i++)
            {
                SChar entry[128];
                SStr_Format(entry, S("%s, %llu bytes"), payload->VirtualFiles[i].Name, (unsigned long long)payload->VirtualFiles[i].Size);
                CopyBounded(g->DropVirtual[i], 128, entry);
            }
            CopyBounded(g->DropUrl, 260, payload->UrlCount > 0 ? payload->Urls[0] : nullptr);
            CopyBounded(g->DropText, 256, payload->Text);
            g->DropHtmlImage[0] = 0;
            if (payload->Html && payload->Html[0])
            {
                const SChar* src = ::Input::FindHtmlImageSource(UI::GetArena(), payload->Html);
                if (src) CopyBounded(g->DropHtmlImage, 260, src);
            }
            g->DropImageInfo[0] = 0;
            ::Image::Release(&g->DropThumb);
            if (payload->Image.Png && payload->Image.PngSize > 0)
            {
                const ::Image::LoadResult decoded = ::Image::LoadFromMemory(payload->Image.Png, payload->Image.PngSize);
                if (decoded.Succeeded())
                {
                    g->DropThumb = decoded.Image;
                    const auto info = ::Image::GetInfo(g->DropThumb);
                    const u32 w = payload->Image.Width > 0 ? payload->Image.Width : info.Width;
                    const u32 h = payload->Image.Height > 0 ? payload->Image.Height : info.Height;
                    SStr_Format(g->DropImageInfo, S("%ux%u PNG (%u bytes)"), w, h, payload->Image.PngSize);
                }
            }
        }

        void Drops()
        {
            BeginSection(S("drops"), S("File drop zone and OS drops"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::BeginContainer(S("fdz_col"), UI::ElementOptions{}.Width(UI::SizePixels(UI::Sp(320))).Column().Gap(UI::Sp(UI::Theme::Spacing::XS)));
                const UI::FileDropZone::Result fdz = UI::FileDropZone::Build(S("file_drop_zone"),
                    UI::FileDropZone::Options{}
                        .Icon(UI::IconId::Picture)
                        .Title(Label(S("Drop images here")))
                        .Description(Label(S("PNG, JPG, SVG, or WebP")))
                        .BrowseLabel(Label(S("Browse files")))
                        .AcceptExtensions(Label(S(".png,.jpg,.jpeg,.svg,.webp")))
                        .Width(UI::SizeFill()));
                if (fdz.FileCount > 0 || fdz.RejectedCount > 0)
                {
                    g->FileDropAccepted += fdz.FileCount;
                    g->FileDropRejected += fdz.RejectedCount;
                }
                if (fdz.BrowseClicked) g->FileDropBrowses++;
                SChar fdzSummary[96];
                SStr_Format(fdzSummary, S("Accepted: %u | Rejected: %u | Browse: %u"), g->FileDropAccepted, g->FileDropRejected, g->FileDropBrowses);
                UI::Text(S("file_drop_status"), Label(fdzSummary), SecondaryText().FontSize(UI::Em(UI::Theme::Type::Small)));
                UI::EndContainer();

                const UI::DropState state = UI::GetDropState();
                UI::Element& zone = UI::BeginContainer(S("drop_zone"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(UI::Sp(360)))
                        .MinHeight(UI::SizePixels(UI::Sp(130)))
                        .Column()
                        .Gap(UI::Sp(UI::Theme::Spacing::XS))
                        .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M)))
                        .BorderRadius(UI::BorderRadius(UI::Sp(8)))
                        .Border(UI::Border(1))
                        .BorderColor(state.Active ? UI::Theme::GetColor(UI::Theme::ColorToken::Accent) : Color(0, 0, 0, 0))
                        .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                        .Droppable(::Input::DropKind::All));
                const bool dragOver = state.Active && state.TargetID == zone.ID;
                if (const ::Input::DropPayload* payload = UI::GetDropPayload(zone.ID)) RecordDrop(payload);

                SChar statusBuf[64];
                if (dragOver && state.Summary.FileCount > 0)
                    SStr_Format(statusBuf, S("Release to drop %u files"), state.Summary.FileCount);
                else if (dragOver)
                    SStr_Copy(statusBuf, S("Release to drop"));
                else if (g->DropCount > 0)
                    SStr_Copy(statusBuf, S("Dropped"));
                else
                    SStr_Copy(statusBuf, S("Drop anything here"));
                UI::Text(S("drop_status"), Label(statusBuf), UI::TextOptions{}.Bold());

                SChar kinds[128] = {};
                if (g->DropKinds & ::Input::DropKind::Files) SStr_Append(kinds, S("files "));
                if (g->DropKinds & ::Input::DropKind::Text) SStr_Append(kinds, S("text "));
                if (g->DropKinds & ::Input::DropKind::Urls) SStr_Append(kinds, S("url "));
                if (g->DropKinds & ::Input::DropKind::Html) SStr_Append(kinds, S("html "));
                if (g->DropKinds & ::Input::DropKind::VirtualFiles) SStr_Append(kinds, S("virtual "));
                if (g->DropKinds & ::Input::DropKind::Image) SStr_Append(kinds, S("image "));
                if (kinds[0]) UI::Text(S("drop_kinds"), Label(kinds), SecondaryText());

                for (u32 i = 0; i < g->DropFileCount; i++) UI::Text(UI::KeyedID(S("drop_file"), i), Label(g->DropFiles[i]));
                for (u32 i = 0; i < g->DropVirtualCount; i++) UI::Text(UI::KeyedID(S("drop_virtual"), i), Label(g->DropVirtual[i]));
                if (g->DropUrl[0]) UI::Text(S("drop_url"), Label(g->DropUrl));
                if (g->DropText[0]) UI::Text(S("drop_text"), Label(g->DropText));
                if (g->DropHtmlImage[0]) UI::Text(S("drop_html_image"), Label(g->DropHtmlImage));
                if (g->DropImageInfo[0]) UI::Text(S("drop_image"), Label(g->DropImageInfo));
                if (::Image::GetInfo(g->DropThumb).Status == ::Image::Status::Ready)
                    UI::Image(S("drop_thumbnail"), g->DropThumb, UI::ImageOptions{}.Width(UI::SizePixels(UI::Sp(48))).Height(UI::SizePixels(UI::Sp(48))));
                UI::EndContainer();
            }
            UI::EndContainer();
            EndSection();
        }

        void Notes()
        {
            BeginSection(S("notes_section"), S("Markdown"));
            const bool isRead = g->NotesMode == UI::Markdown::Mode::ReadOnly;
            const bool isSource = g->NotesMode == UI::Markdown::Mode::Source;
            if (UI::Toggle::Build(S("notes_read"), isRead, Label(S("Read only"))).Toggled)
                g->NotesMode = isRead ? UI::Markdown::Mode::Wysiwyg : UI::Markdown::Mode::ReadOnly;
            if (UI::Toggle::Build(S("notes_source"), isSource, Label(S("Source"))).Toggled)
                g->NotesMode = isSource ? UI::Markdown::Mode::Wysiwyg : UI::Markdown::Mode::Source;
            auto options = UI::Markdown::Options{}.Mode(g->NotesMode).CodeHeaders()
                .Placeholder(S("Write something")).Shortcuts(g->Formatting);
            if (g->NotesMode != UI::Markdown::Mode::ReadOnly) options.Height(UI::SizePixels(UI::Sp(160)));
            UI::Markdown::Build(S("notes"), g->Notes, options);
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            g = SArena_Push<State>(permanentArena);
            g->Quantity = UI::NumberField::MakeState();
            g->Price = UI::NumberField::MakeState();
            g->Weight = UI::NumberField::MakeState();
            g->MaxField = UI::NumberField::MakeState();
            g->DisabledNum = UI::NumberField::MakeState();

            g->Password = UI::TextInput::MakeState(64);
            g->RevealPassword = UI::TextInput::MakeState(64);
            g->DisabledPassword = UI::TextInput::MakeState(64);
            SetInputText(g->RevealPassword, S("open sesame"));
            SetInputText(g->DisabledPassword, S("secret123"));

            g->FormEmail = UI::TextInput::MakeState(128);
            g->FormProject = UI::TextInput::MakeState(64);

            g->Comment = UI::TextInput::MakeState(512);
            g->Document = UI::TextEditor::MakeState(4096);
            g->DocumentMenu = UI::DropdownMenu::MakeState();
            g->FindBar = UI::TextEditor::MakeFindBarState();
            g->Log = UI::TextEditor::MakeState(1024);
            g->BareEditor = UI::TextEditor::MakeState(512);
            g->Notes = UI::Markdown::MakeState();
            g->Formatting = UI::Markdown::RegisterActions();
            SetEditorText(g->Document, S("alpha line one  \nbeta line two\t\nalpha  line three"));
            SetEditorText(g->Log, S("[info] ready\n[warn] cache miss"));

            g->Tags = UI::TagInput::MakeState();
            g->TagsBare = UI::TagInput::MakeState();
            g->TagsDisabled = UI::TagInput::MakeState();
            const SChar* seedTags[] = { S("ui"), S("input"), S("focus"), S("keyboard") };
            for (u32 i = 0; i < 4; i++) UI::TagInput::Add(g->Tags, seedTags[i], SStr_Length(seedTags[i]));
            UI::TagInput::Add(g->TagsDisabled, S("locked"), SStr_Length(S("locked")));
            UI::TagInput::Add(g->TagsDisabled, S("readonly"), SStr_Length(S("readonly")));
        }

        void Build()
        {
            Sliders();
            RadioGroups();
            NumberFields();
            Passwords();
            FormFields();
            Editors();
            Tags();
            Drops();
            Notes();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::NumberField::ReleaseState(g->Quantity);
            UI::NumberField::ReleaseState(g->Price);
            UI::NumberField::ReleaseState(g->Weight);
            UI::NumberField::ReleaseState(g->MaxField);
            UI::NumberField::ReleaseState(g->DisabledNum);
            UI::TextInput::ReleaseState(g->Password);
            UI::TextInput::ReleaseState(g->RevealPassword);
            UI::TextInput::ReleaseState(g->DisabledPassword);
            UI::TextInput::ReleaseState(g->FormEmail);
            UI::TextInput::ReleaseState(g->FormProject);
            UI::TextInput::ReleaseState(g->Comment);
            UI::TextEditor::ReleaseState(g->Document);
            UI::DropdownMenu::ReleaseState(g->DocumentMenu);
            UI::TextEditor::ReleaseFindBarState(g->FindBar);
            UI::TextEditor::ReleaseState(g->Log);
            UI::TextEditor::ReleaseState(g->BareEditor);
            UI::Markdown::ReleaseState(g->Notes);
            UI::TagInput::ReleaseState(g->Tags);
            UI::TagInput::ReleaseState(g->TagsBare);
            UI::TagInput::ReleaseState(g->TagsDisabled);
            ::Image::Release(&g->DropThumb);
        }
    }

    const Page InputsPage = { S("Inputs"), Initialize, Build, BuildLayers, Shutdown };
}
