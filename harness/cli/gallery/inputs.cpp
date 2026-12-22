#include "loopui/pch.h"
#include "harness/cli/gallery/code_highlighter.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Inputs
    {
        struct State
        {
            UI::TextInput::State* SingleInput = nullptr;
            UI::TextInput::State* MultiInput = nullptr;
            UI::ComboBox::State* InputModePicker = nullptr;
            bool InputClearable = true;
            bool InputDisabled = false;

            UI::TextInput::State* FieldEmail = nullptr;
            UI::TextInput::State* FieldSlug = nullptr;
            bool FieldForceError = false;

            UI::NumberField::State* NumState = nullptr;
            f64 NumValue = 1280.0;
            UI::ComboBox::State* NumPresetPicker = nullptr;
            bool NumDisabled = false;

            f32 SliderVal = 65.0f;
            f32 RangeLow = 25.0f;
            f32 RangeHigh = 75.0f;
            UI::ComboBox::State* SliderModePicker = nullptr;
            bool SliderDisabled = false;

            UI::TextEditor::State* Editor = nullptr;
            UI::DropdownMenu::State* EditorMenu = nullptr;
            UI::TextEditor::FindBarState* FindBar = nullptr;
            bool EditorLineNums = true;
            bool EditorReadOnly = false;
            UI::TextEditor::WhitespaceMode EditorWhitespace = UI::TextEditor::WhitespaceMode::None;

            UI::TagInput::State* Tags = nullptr;
            bool TagsDisabled = false;

            bool DropDisabled = false;
            u32 DroppedCount = 0;
        };

        State* g = nullptr;

        void AddTag(UI::TagInput::State* state, const SChar* text)
        {
            UI::TagInput::Add(state, text, SStr_Length(text));
        }

        void Initialize(SArena* permanentArena, GalleryHost*)
        {
            g = SArena_Push<State>(permanentArena);
            g->InputModePicker = MakeChoice();
            g->NumPresetPicker = MakeChoice();
            g->SliderModePicker = MakeChoice();
            g->SingleInput = UI::TextInput::MakeState(128);
            g->MultiInput = UI::TextInput::MakeState(512);
            g->FieldEmail = UI::TextInput::MakeState(128);
            g->FieldSlug = UI::TextInput::MakeState(64);
            g->NumState = UI::NumberField::MakeState();
            g->Editor = UI::TextEditor::MakeState(4096);
            g->EditorMenu = UI::DropdownMenu::MakeState();
            g->FindBar = UI::TextEditor::MakeFindBarState();
            g->Tags = UI::TagInput::MakeState();

            SetInputText(g->SingleInput, S("LoopUI Desktop"));
            SetInputText(g->MultiInput, S("Immediate-mode native UI\nFast layout and crisp vector text."));
            SetInputText(g->FieldEmail, S("design@loopui.dev"));
            SetInputText(g->FieldSlug, S("loopui-gallery"));
            const SChar* sampleCode =
                S("void BuildToolbar(bool& saving) {\n"
                  "    UI::Toolbar::Begin(S(\"bar\"));\n"
                  "    if (UI::Button::Build(S(\"save\"), S(\"Save\"), UI::Button::Options{}.Primary()).Activated())\n"
                  "        saving = true;  \n"
                  "    UI::Toolbar::End();\t\n"
                  "}\n");
            UI::TextEditor::SetText(g->Editor, sampleCode, SStr_Length(sampleCode));
            AddTag(g->Tags, S("design-system"));
            AddTag(g->Tags, S("native"));
            AddTag(g->Tags, S("gpu-rendered"));
        }

        void BuildTextInputPage()
        {
            StoryHeader(S("Single-line, password, search, and multiline inputs with clear buttons and adornments."));

            BeginPlayground(S("ti_stage"));
            {
                UI::BeginContainer(S("ti_wrap"), PreviewWidth(380));
                const auto mode = UI::ComboBox::SelectedIndex(g->InputModePicker);
                auto opts = UI::TextInput::Options{}.Width(UI::SizeFill()).Disabled(g->InputDisabled);
                if (mode == 3)
                {
                    UI::TextInput::Build(S("stage_ti_multi"), g->MultiInput, opts.Height(UI::SizePixels(UI::Sp(110))).Multiline());
                }
                else
                {
                    opts.Clearable(g->InputClearable);
                    if (mode == 0) opts.Placeholder(S("Workspace name..."));
                    else if (mode == 1) opts.Password().Revealable().Placeholder(S("Enter password..."));
                    else opts.LeadingIcon(UI::IconId::Search).Placeholder(S("Search components..."));
                    UI::TextInput::Build(S("stage_ti"), g->SingleInput, opts);
                }
                UI::EndContainer();
            }
            BeginProperties();
            {
                const SChar* modes[] = { S("Text"), S("Password"), S("Search"), S("Multiline") };
                ChoiceProperty(S("ctrl_ti_mode"), S("Mode"), modes, g->InputModePicker);
                ToggleProperty(S("ctrl_ti_clr"), S("Clearable"), g->InputClearable);
                ToggleProperty(S("ctrl_ti_dis"), S("Disabled"), g->InputDisabled);
            }
            EndPlayground();
        }

        void BuildFormFieldPage()
        {
            StoryHeader(S("Structured field wrapper combining labels, required indicators, helper hints, and live validation."));

            BeginPlayground(S("ff_stage"));
            {
                UI::BeginContainer(S("ff_col"), PreviewWidth(400).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
                {
                    const SString email = UI::TextInput::Text(g->FieldEmail);
                    const bool badEmail = g->FieldForceError || !ContainsCI(SString_Cstr(email), Label(S("@")));
                    const UI::ValidationState status = badEmail ? UI::ValidationState::Error : UI::ValidationState::Success;
                    const SChar* msg = badEmail ? S("Enter a valid email address containing '@'.") : S("Looks good.");
                    UI::FormField::Begin(S("ff_email"),
                        UI::FormField::Options{}
                            .Label(Label(S("Work email")))
                            .Required()
                            .HelperText(Label(S("Used for release notifications.")))
                            .Message(Label(msg))
                            .Status(status)
                            .Width(UI::SizeFill()));
                    UI::TextInput::Build(S("ff_email_in"), g->FieldEmail, UI::TextInput::Options{}.Width(UI::SizeFill()).Status(status));
                    UI::FormField::End();

                    UI::FormField::Begin(S("ff_slug"),
                        UI::FormField::Options{}
                            .Label(Label(S("Project slug")))
                            .HelperText(Label(S("Lowercase letters and hyphens only.")))
                            .Width(UI::SizeFill()));
                    UI::TextInput::Build(S("ff_slug_in"), g->FieldSlug, UI::TextInput::Options{}.Width(UI::SizeFill()).Clearable());
                    UI::FormField::End();
                }
                UI::EndContainer();
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_ff_err"), S("Simulate validation error"), g->FieldForceError);
            }
            EndPlayground();
        }

        void BuildNumberFieldPage()
        {
            StoryHeader(S("Numeric input with clamped ranges, decimal precision, step buttons, and unit affixes."));

            BeginPlayground(S("nf_stage"));
            {
                UI::BeginContainer(S("nf_wrap"), PreviewWidth(240));
                UI::NumberField::Options opts = UI::NumberField::Options{}.Width(UI::SizeFill()).Disabled(g->NumDisabled);
                const auto preset = UI::ComboBox::SelectedIndex(g->NumPresetPicker);
                if (preset == 0) opts.Range(320.0, 3840.0).Step(16.0).Decimals(0).Suffix(S("px"));
                else if (preset == 1) opts.Range(0.0, 100.0).Step(0.5).Decimals(1).Suffix(S("%"));
                else opts.Range(0.0, 10000.0).Step(5.0).Decimals(2).Suffix(S("USD"));
                const UI::NumberField::Result r = UI::NumberField::Build(S("stage_nf"), g->NumState, g->NumValue, opts);
                if (r.Changed) g->NumValue = r.Value;
                UI::EndContainer();
            }
            BeginProperties();
            {
                const SChar* presets[] = { S("Pixels"), S("Percentage"), S("Currency") };
                constexpr f64 defaults[] = { 1280.0, 75.5, 49.99 };
                if (ChoiceProperty(S("ctrl_nf_pre"), S("Format"), presets, g->NumPresetPicker))
                    g->NumValue = defaults[UI::ComboBox::SelectedIndex(g->NumPresetPicker)];
                ToggleProperty(S("ctrl_nf_dis"), S("Disabled"), g->NumDisabled);
            }
            EndPlayground();
        }

        void BuildSliderPage()
        {
            StoryHeader(S("Direct-manipulation value sliders supporting continuous tracks, steps, dual ranges, and vertical axes."));

            BeginPlayground(S("sl_stage"));
            {
                const auto mode = UI::ComboBox::SelectedIndex(g->SliderModePicker);
                auto opts = UI::Slider::Options{}.Range(0.0f, 100.0f).Disabled(g->SliderDisabled);
                if (mode == 3)
                {
                    const UI::Slider::Result r = UI::Slider::Build(S("stage_sl_v"), g->SliderVal,
                        opts.Vertical().Height(UI::SizePixels(UI::Sp(160))));
                    if (r.Changed) g->SliderVal = r.Value;
                }
                else
                {
                    UI::BeginContainer(S("sl_wrap"), PreviewWidth(380).Column().Gap(UI::Sp(UI::Theme::Spacing::S)));
                    opts.Width(UI::SizeFill());
                    if (mode == 2)
                    {
                        const auto r = UI::Slider::BuildRange(S("stage_sl_r"), g->RangeLow, g->RangeHigh, opts.Step(5.0f));
                        if (r.Changed) { g->RangeLow = r.Low; g->RangeHigh = r.High; }
                    }
                    else
                    {
                        if (mode == 1) opts.Step(10.0f);
                        const auto r = UI::Slider::Build(mode == 1 ? S("stage_sl_s") : S("stage_sl_c"), g->SliderVal, opts);
                        if (r.Changed) g->SliderVal = r.Value;
                    }
                    UI::EndContainer();
                }

                if (mode == 2)
                {
                    SChar buf[64];
                    SStr_Format(buf, S("Range: %u - %u"), (u32)g->RangeLow, (u32)g->RangeHigh);
                    UI::Text(S("sl_readout"), Label(buf), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
                }
                else
                {
                    UI::Text(S("sl_readout"), FormatU32(S("Value: %u"), (u32)g->SliderVal), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
                }
            }
            BeginProperties();
            {
                const SChar* modes[] = { S("Continuous"), S("Stepped"), S("Range"), S("Vertical") };
                ChoiceProperty(S("ctrl_sl_mode"), S("Mode"), modes, g->SliderModePicker);
                ToggleProperty(S("ctrl_sl_dis"), S("Disabled"), g->SliderDisabled);
            }
            EndPlayground();
        }

        void HighlightEditor(void*, const UI::TextVisibleRange& visible, UI::TextHighlightSink* sink)
        {
            CodeHighlighter::Highlight(nullptr, { .Visible = visible, .Language = { S("cpp"), 3 }, .End = visible.TextLength }, sink);
        }

        void BuildTextEditorPage()
        {
            StoryHeader(S("Full-featured monospace code editor with line numbers, selection, and integrated find & replace bar."));

            BeginStage(S("ed_stage"), 260, false);
            {
                UI::TextEditor::BuildFindBar(S("stage_find_bar"), g->Editor, g->FindBar);
                UI::TextEditor::Options opts = UI::TextEditor::Options{}
                                                   .Width(UI::SizeFill())
                                                   .Height(UI::SizePixels(UI::Sp(220)))
                                                   .FontFamily(UI::Theme::MonoFontFamily())
                                                   .TabWidth(4)
                                                   .RenderWhitespace(g->EditorWhitespace)
                                                   .Highlights(HighlightEditor)
                                                   .LineNumbers(g->EditorLineNums)
                                                   .ReadOnly(g->EditorReadOnly);
                const auto editor = UI::TextEditor::Build(S("stage_editor"), g->Editor, opts);
                UI::DropdownMenu::HandleContextMenu(g->EditorMenu, editor);
                UI::DropdownMenu::Begin(S("editor_menu"), g->EditorMenu, {});
                if (UI::DropdownMenu::AcceptsContent(g->EditorMenu))
                {
                    const auto range = UI::TextEditor::Selection(g->Editor);
                    const auto copy = UI::DropdownMenu::BuildItem(S("copy"), g->EditorMenu, Label(S("Copy")),
                        UI::DropdownMenu::ItemOptions{}.Disabled(range.Start == range.End));
                    if (copy.Activated())
                    {
                        const auto text = UI::TextEditor::Text(g->Editor);
                        Clipboard::SetText(text.Data + range.Start, range.End - range.Start);
                    }
                    if (UI::DropdownMenu::BuildItem(S("select_all"), g->EditorMenu, Label(S("Select all"))).Activated())
                        UI::TextEditor::RequestFocus(g->Editor, true);
                }
                UI::DropdownMenu::End(g->EditorMenu);
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::XL)));
                {
                    const SChar* modes[] = { S("None"), S("Selection"), S("Boundary"), S("Trailing"), S("All") };
                    UI::Text(S("whitespace_label"), Label(S("Whitespace")), MutedText());
                    const i32 picked = Segmented(S("ctrl_ed_whitespace"), modes, (i32)g->EditorWhitespace);
                    if (picked >= 0) g->EditorWhitespace = (UI::TextEditor::WhitespaceMode)picked;
                    if (UI::Toggle::Build(S("ctrl_ed_ln"), g->EditorLineNums, Label(S("Line numbers"))).Toggled) g->EditorLineNums = !g->EditorLineNums;
                    if (UI::Toggle::Build(S("ctrl_ed_ro"), g->EditorReadOnly, Label(S("Read-only"))).Toggled) g->EditorReadOnly = !g->EditorReadOnly;
                    if (UI::Button::Build(S("ctrl_ed_find"), Label(S("Find & Replace")), UI::Button::Options{}.Outline().Small()).Activated())
                        UI::TextEditor::OpenFindBar(g->FindBar, true);
                }
                UI::EndContainer();
            }
            EndControls();
        }

        void BuildTagInputPage()
        {
            StoryHeader(S("Editable token field for adding, removing, and keyboard-navigating tag chips."));

            BeginPlayground(S("tag_stage"));
            {
                UI::BeginContainer(S("tag_wrap"), PreviewWidth(420));
                UI::TagInput::Begin(S("stage_tags"), g->Tags,
                    UI::TagInput::Options{}.Width(UI::SizeFill()).Placeholder(S("Add label and press Enter...")).Disabled(g->TagsDisabled));
                for (u32 i = 0; i < UI::TagInput::Count(g->Tags); i++)
                {
                    UI::TagInput::BeginItem(g->Tags, i);
                    UI::Icon(S("tag_icon"), UI::IconId::Library);
                    UI::Text(S("tag_label"), UI::TagInput::Get(g->Tags, i));
                    UI::TagInput::EndItem(g->Tags);
                }
                UI::TagInput::End(g->Tags);
                UI::EndContainer();
            }
            BeginProperties();
            {
                if (UI::Button::Build(S("ctrl_tag_add"), Label(S("Add Sample Tag")), UI::Button::Options{}.Outline().Small()).Activated())
                    AddTag(g->Tags, S("v0.6"));
                ToggleProperty(S("ctrl_tag_dis"), S("Disabled"), g->TagsDisabled);
            }
            EndPlayground();
        }

        void BuildFileDropPage()
        {
            StoryHeader(S("Drag-and-drop upload surface with click-to-browse affordance and extension filtering."));

            BeginPlayground(S("drop_stage"));
            {
                UI::BeginContainer(S("drop_wrap"), PreviewWidth(420));
                const UI::FileDropZone::Result r = UI::FileDropZone::Build(S("stage_drop"),
                    UI::FileDropZone::Options{}
                        .Width(UI::SizeFill())
                        .Icon(UI::IconId::Upload)
                        .Title(Label(S("Drop release assets here")))
                        .Description(Label(S("PNG, SVG, or ZIP up to 25 MB")))
                        .BrowseLabel(Label(S("Browse files")))
                        .Disabled(g->DropDisabled));
                if (r.FileCount > 0) g->DroppedCount += r.FileCount;
                if (r.BrowseClicked)
                {
                    const SChar* extensions[] = { S("png"), S("svg"), S("zip") };
                    const Desktop::FileFilter assets = { S("Release assets"), extensions, 3 };
                    Desktop::OpenFile({ .Filters = &assets, .FilterCount = 1, .Multiple = true },
                        [](const Desktop::Result& result) { if (result.Accepted()) g->DroppedCount += result.PathCount; });
                }
                UI::EndContainer();
                if (g->DroppedCount > 0)
                    UI::Text(S("drop_cnt"), FormatU32(S("Selected %u file(s)"), g->DroppedCount), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            BeginProperties();
            {
                ToggleProperty(S("ctrl_drop_dis"), S("Disabled"), g->DropDisabled);
            }
            EndPlayground();
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::TextInput: BuildTextInputPage(); break;
                case PageId::FormField: BuildFormFieldPage(); break;
                case PageId::NumberField: BuildNumberFieldPage(); break;
                case PageId::Slider: BuildSliderPage(); break;
                case PageId::TextEditor: BuildTextEditorPage(); break;
                case PageId::TagInput: BuildTagInputPage(); break;
                case PageId::FileDropZone: BuildFileDropPage(); break;
                default: S_FAIL(S("Unknown Inputs example"));
            }
        }

        void Shutdown()
        {
            UI::ComboBox::ReleaseState(g->InputModePicker);
            UI::ComboBox::ReleaseState(g->NumPresetPicker);
            UI::ComboBox::ReleaseState(g->SliderModePicker);
            UI::TextInput::ReleaseState(g->SingleInput);
            UI::TextInput::ReleaseState(g->MultiInput);
            UI::TextInput::ReleaseState(g->FieldEmail);
            UI::TextInput::ReleaseState(g->FieldSlug);
            UI::NumberField::ReleaseState(g->NumState);
            UI::TextEditor::ReleaseState(g->Editor);
            UI::DropdownMenu::ReleaseState(g->EditorMenu);
            UI::TextEditor::ReleaseFindBarState(g->FindBar);
            UI::TagInput::ReleaseState(g->Tags);
        }
    }

    const DomainModule InputsModule = {
        .Initialize = Inputs::Initialize,
        .BuildPage = Inputs::BuildPage,
        .Shutdown = Inputs::Shutdown,
    };
}
