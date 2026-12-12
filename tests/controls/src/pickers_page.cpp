#include "loopui/loopui.h"
#include "controls.h"

namespace Controls
{
    namespace
    {
        constexpr UI::Calendar::Date c_day = { 2024, 5, 17 };
        constexpr UI::Calendar::Date c_firstDay = { 2024, 5, 6 };
        constexpr UI::Calendar::Date c_lastDay = { 2024, 6, 20 };

        const Color c_presets[] = {
            Color(0xE5484D), Color(0xF76B15), Color(0xFFC53D), Color(0x30A46C), Color(0x12A594), Color(0x0090FF),
            Color(0x3E63DD), Color(0x8E4EC6), Color(0xD6409F), Color(0x8B8D98), Color(0x1C2024), Color(0xFFFFFF),
        };
        constexpr u32 c_presetCount = sizeof(c_presets) / sizeof(c_presets[0]);

        constexpr const SChar* c_tags[] = {
            S("Design"), S("Engineering"), S("Frontend"), S("Backend"),
            S("Performance"), S("Accessibility"), S("Documentation"), S("Release"),
        };
        constexpr i64 c_tagCount = (i64)(sizeof(c_tags) / sizeof(c_tags[0]));

        constexpr UI::TreeSelect::Node c_orgNodes[] = {
            { 1, 0, true },
            { 2, 1, true },
            { 3, 2, false },
            { 4, 2, false },
            { 5, 1, false },
            { 6, 0, true },
            { 7, 6, false },
            { 8, 6, false },
        };
        constexpr const SChar* c_orgLabels[] = {
            S("Engineering"), S("Platform"), S("UI Core"), S("Renderer"),
            S("Developer Tools"), S("Design"), S("Systems"), S("Brand"),
        };
        constexpr i64 c_orgCount = (i64)(sizeof(c_orgNodes) / sizeof(c_orgNodes[0]));

        SString TagLabelAt(i64 index, void*) { return SString_FromCStr(UI::GetArena(), c_tags[index]); }
        SString OrgLabelAt(i64 index, void*) { return SString_FromCStr(UI::GetArena(), c_orgLabels[index]); }

        struct State
        {
            UI::Calendar::State* Calendar = nullptr;
            UI::Calendar::State* MondayCalendar = nullptr;
            UI::Calendar::State* DisabledCalendar = nullptr;
            UI::Calendar::Date Day = {};
            UI::Calendar::Date MondayDay = {};

            UI::DatePicker::State* EmptyDate = nullptr;
            UI::DatePicker::State* IsoDate = nullptr;
            UI::DatePicker::State* LongDate = nullptr;
            UI::DatePicker::State* RangeDate = nullptr;
            UI::DatePicker::State* BareDate = nullptr;
            UI::DatePicker::State* DisabledDate = nullptr;
            UI::Calendar::Date EmptyDateValue = {};
            UI::Calendar::Date IsoDateValue = {};
            UI::Calendar::Date LongDateValue = {};
            UI::Calendar::DateRange RangeDateValue = {};
            UI::Calendar::Date BareDateValue = {};

            UI::TimePicker::State* Time24 = nullptr;
            UI::TimePicker::State* Time12 = nullptr;
            UI::TimePicker::State* BareTime = nullptr;
            UI::TimePicker::State* DisabledTime = nullptr;
            UI::TimePicker::State* EmptyTime = nullptr;
            UI::TimePicker::TimeOfDay EmptyTimeValue = UI::TimePicker::NoTime;
            UI::TimePicker::TimeOfDay Time24Value = {};
            UI::TimePicker::TimeOfDay Time12Value = {};
            UI::TimePicker::TimeOfDay BareTimeValue = {};

            UI::ColorPicker::State* PresetColor = nullptr;
            UI::ColorPicker::State* AlphaColor = nullptr;
            UI::ColorPicker::State* SwatchColor = nullptr;
            UI::ColorPicker::State* BareColor = nullptr;
            UI::ColorPicker::State* DisabledColor = nullptr;
            Color ColorValue = {};
            Color AlphaColorValue = {};
            Color SwatchColorValue = {};
            Color BareColorValue = {};

            UI::MultiSelect::State* Tags = nullptr;
            UI::MultiSelect::State* CompactTags = nullptr;
            UI::MultiSelect::State* BareTags = nullptr;
            UI::TreeSelect::State* Team = nullptr;
            UI::TreeSelect::State* BareTeam = nullptr;
            UI::TextInput::State* Email = nullptr;
            UI::TextInput::State* Project = nullptr;
            bool TreeLeafOnly = true;
            bool SimulateError = false;
            u32 BrowseClicks = 0;
            u32 DroppedAccepted = 0;
            u32 DroppedRejected = 0;
            SChar LastFile[256] = {};
        };

        State* p = nullptr;

        Color MutedText() { return UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted); }

        void BeginItem(const SChar* id, const SChar* caption)
        {
            UI::BeginContainer(id, UI::ElementOptions{}.Column().Width(UI::SizeFit()).Gap(UI::Sp(UI::Theme::Spacing::XS)));
            UI::Text(S("caption"), Label(caption), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Caption)).FontColor(MutedText()));
        }

        void EndItem() { UI::EndContainer(); }

        void Calendars()
        {
            BeginSection(S("calendars"), S("Calendar"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(UI::Theme::Spacing::XXL)));
            {
                BeginItem(S("ranged"), S("May 6 to June 20"));
                UI::Calendar::Build(S("inline_calendar"), p->Calendar, &p->Day, UI::Calendar::Options{}.Min(c_firstDay).Max(c_lastDay));
                SChar picked[16];
                UI::Calendar::FormatDateIso(p->Day, picked, 16);
                UI::Text(S("calendar_value"), Label(picked), UI::TextOptions{}.FontColor(MutedText()));
                EndItem();

                BeginItem(S("monday"), S("Weeks from Monday"));
                UI::Calendar::Build(S("monday_calendar"), p->MondayCalendar, &p->MondayDay,
                    UI::Calendar::Options{}.FirstDayOfWeek(UI::Calendar::Weekday::Monday));
                EndItem();

                BeginItem(S("off"), S("Disabled"));
                UI::Calendar::Build(S("disabled_calendar"), p->DisabledCalendar, c_day, UI::Calendar::Options{}.Disabled());
                EndItem();
            }
            UI::EndContainer();
            EndSection();
        }

        void DatePickers()
        {
            BeginSection(S("date_pickers"), S("Date pickers"));
            UI::BeginContainer(S("row"), RowOptions().FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::DatePicker::Build(S("date_empty"), p->EmptyDate, &p->EmptyDateValue,
                    UI::DatePicker::Options{}.Placeholder(Label(S("Pick a date"))));
                UI::DatePicker::Build(S("date_value"), p->IsoDate, &p->IsoDateValue,
                    UI::DatePicker::Options{}.Min(c_firstDay).Max(c_lastDay));
                UI::DatePicker::Build(S("date_long"), p->LongDate, &p->LongDateValue,
                    UI::DatePicker::Options{}.Format(UI::DatePicker::Format::Long).FirstDayOfWeek(UI::Calendar::Weekday::Monday));
                UI::DatePicker::BuildRange(S("date_range"), p->RangeDate, &p->RangeDateValue,
                    UI::DatePicker::Options{}.Placeholder(Label(S("Pick a range"))));
                UI::DatePicker::Build(S("date_bare"), p->BareDate, &p->BareDateValue, UI::DatePicker::Options{}.Bare());
                UI::DatePicker::Build(S("date_disabled"), p->DisabledDate, c_day, UI::DatePicker::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void TimePickers()
        {
            BeginSection(S("time_pickers"), S("Time pickers"));
            UI::BeginContainer(S("row"), RowOptions().FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::TimePicker::Build(S("time_empty"), p->EmptyTime, &p->EmptyTimeValue, UI::TimePicker::Options{}.Placeholder(Label(S("Pick a time"))));
                UI::TimePicker::Build(S("time_24"), p->Time24, &p->Time24Value, UI::TimePicker::Options{}.MinuteStep(5));
                UI::TimePicker::Build(S("time_12"), p->Time12, &p->Time12Value, UI::TimePicker::Options{}.Use12Hour());
                UI::TimePicker::Build(S("time_bare"), p->BareTime, &p->BareTimeValue, UI::TimePicker::Options{}.Bare().MinuteStep(5));
                UI::TimePicker::Build(S("time_disabled"), p->DisabledTime, UI::TimePicker::TimeOfDay{ 8, 0 }, UI::TimePicker::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void ColorPickers()
        {
            BeginSection(S("color_pickers"), S("Colour pickers"));
            UI::BeginContainer(S("row"), RowOptions().FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::ColorPicker::Build(S("color_presets"), p->PresetColor, &p->ColorValue, UI::ColorPicker::Options{}.Presets(c_presets, c_presetCount));
                UI::ColorPicker::Build(S("color_alpha"), p->AlphaColor, &p->AlphaColorValue,
                    UI::ColorPicker::Options{}.ShowAlpha().Presets(c_presets, c_presetCount));
                UI::ColorPicker::Build(S("color_swatch"), p->SwatchColor, &p->SwatchColorValue, UI::ColorPicker::Options{}.SwatchOnly());
                UI::ColorPicker::Build(S("color_bare"), p->BareColor, &p->BareColorValue,
                    UI::ColorPicker::Options{}.Bare().Presets(c_presets, c_presetCount));
                UI::ColorPicker::Build(S("color_disabled"), p->DisabledColor, Color(0x8E4EC6), UI::ColorPicker::Options{}.Disabled());
            }
            UI::EndContainer();
            EndSection();
        }

        void MultiAndTreePickers()
        {
            BeginSection(S("multi_tree_pickers"), S("MultiSelect & TreeSelect"));
            UI::BeginContainer(S("row"), RowOptions().AlignItems(UI::AlignItems::Start).FlexWrap().RowGap(UI::Sp(UI::Theme::Spacing::M)).Gap(UI::Sp(UI::Theme::Spacing::XL)));
            {
                UI::BeginFormField(S("ff_tags"),
                    UI::FormFieldOptions{}
                        .Label(Label(S("Labels (MultiSelect)")))
                        .HelperText(Label(S("Searchable, chips + overflow badge, Select all / Clear.")))
                        .Width(UI::SizePixels(UI::Sp(280))));
                UI::MultiSelect::Build(S("gallery_multiselect"), p->Tags,
                    { .ItemCount = c_tagCount, .PopupMaxRows = 6, .LabelAt = TagLabelAt },
                    UI::MultiSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Select labels...")))
                        .MaxVisibleChips(2)
                        .Clearable()
                        .Searchable()
                        .ShowSelectAll());
                UI::EndFormField();

                UI::BeginFormField(S("ff_tags_count"),
                    UI::FormFieldOptions{}
                        .Label(Label(S("Summary mode")))
                        .HelperText(Label(S("MaxVisibleChips(0) shows selected count.")))
                        .Width(UI::SizePixels(UI::Sp(200))));
                UI::MultiSelect::Build(S("gallery_multiselect_count"), p->CompactTags,
                    { .ItemCount = c_tagCount, .PopupMaxRows = 6, .LabelAt = TagLabelAt },
                    UI::MultiSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Pick tags...")))
                        .MaxVisibleChips(0)
                        .Clearable());
                UI::EndFormField();

                UI::BeginFormField(S("ff_team"),
                    UI::FormFieldOptions{}
                        .Label(Label(S("Team (TreeSelect)")))
                        .HelperText(Label(S("Full ancestor path & searchable tree.")))
                        .Width(UI::SizePixels(UI::Sp(260))));
                UI::TreeSelect::Build(S("gallery_treeselect"), p->Team,
                    { .Nodes = c_orgNodes, .NodeCount = c_orgCount, .PopupMaxRows = 7, .LabelAt = OrgLabelAt },
                    UI::TreeSelect::Options{}
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Select a team...")))
                        .Clearable()
                        .Searchable()
                        .ShowPath()
                        .SelectParents(!p->TreeLeafOnly));
                UI::EndFormField();

                UI::BeginContainer(S("tree_opts"), UI::ElementOptions{}.Column().Padding(UI::Padding(UI::Sp(22), 0, 0, 0)));
                if (UI::Toggle(S("tree_leaf_only"), p->TreeLeafOnly, Label(S("Leaf-only"))).Toggled)
                    p->TreeLeafOnly = !p->TreeLeafOnly;
                UI::EndContainer();

                UI::BeginFormField(S("ff_tags_bare"),
                    UI::FormFieldOptions{}
                        .Label(Label(S("Bare MultiSelect")))
                        .Width(UI::SizePixels(UI::Sp(240))));
                UI::MultiSelect::Build(S("gallery_multiselect_bare"), p->BareTags,
                    { .ItemCount = c_tagCount, .PopupMaxRows = 6, .LabelAt = TagLabelAt },
                    UI::MultiSelect::Options{}
                        .Bare()
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Pick labels...")))
                        .MaxVisibleChips(2)
                        .Clearable());
                UI::EndFormField();

                UI::BeginFormField(S("ff_team_bare"),
                    UI::FormFieldOptions{}
                        .Label(Label(S("Bare TreeSelect")))
                        .Width(UI::SizePixels(UI::Sp(240))));
                UI::TreeSelect::Build(S("gallery_treeselect_bare"), p->BareTeam,
                    { .Nodes = c_orgNodes, .NodeCount = c_orgCount, .PopupMaxRows = 7, .LabelAt = OrgLabelAt },
                    UI::TreeSelect::Options{}
                        .Bare()
                        .Width(UI::SizeFill())
                        .Placeholder(Label(S("Select a team...")))
                        .Clearable()
                        .ShowPath());
                UI::EndFormField();
            }
            UI::EndContainer();
            EndSection();
        }

        void FormFieldAndDropZone()
        {
            BeginSection(S("form_drop_section"), S("FormField & FileDropZone"));
            UI::BeginContainer(S("form_drop_row"), RowOptions().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(UI::Theme::Spacing::XXL)));
            {
                UI::BeginContainer(S("form_col"), UI::ElementOptions{}.Column().Width(UI::SizePixels(UI::Sp(420))).Gap(UI::Sp(UI::Theme::Spacing::M)));
                if (UI::Toggle(S("toggle_validation"), p->SimulateError, Label(S("Simulate validation error"))).Toggled)
                    p->SimulateError = !p->SimulateError;

                UI::FormFieldOptions emailOpts = UI::FormFieldOptions{}
                                                     .Label(Label(S("Work email")))
                                                     .Required()
                                                     .HelperText(Label(S("Used for build alerts and release summaries.")))
                                                     .Width(UI::SizeFill());
                if (p->SimulateError)
                    emailOpts.Status(UI::ValidationState::Error).Message(Label(S("Enter a valid email address.")));
                else if (!SString_IsEmpty(UI::TextInput::Text(p->Email)))
                    emailOpts.Status(UI::ValidationState::Success).Message(Label(S("Looks good.")));

                UI::BeginFormField(S("ff_email"), emailOpts);
                UI::TextInput::Build(S("ff_email_input"), p->Email,
                    UI::TextInput::Options{}
                        .Placeholder(S("alex@example.com"))
                        .Width(UI::SizeFill())
                        .Status(p->SimulateError ? UI::ValidationState::Error
                                                 : (!SString_IsEmpty(UI::TextInput::Text(p->Email)) ? UI::ValidationState::Success : UI::ValidationState::None)));
                UI::EndFormField();

                UI::BeginFormField(S("ff_project"),
                    UI::FormFieldOptions{}
                        .Label(Label(S("Project name")))
                        .Horizontal()
                        .LabelWidth(UI::SizePixels(UI::Sp(110)))
                        .HelperText(Label(S("Horizontal form field layout.")))
                        .Width(UI::SizeFill()));
                UI::TextInput::Build(S("ff_project_input"), p->Project, UI::TextInput::Options{}.Placeholder(S("LoopUI")).Width(UI::SizeFill()));
                UI::EndFormField();
                UI::EndContainer();

                UI::BeginContainer(S("drop_col"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).FlexGrow(1).Gap(UI::Sp(UI::Theme::Spacing::S)));
                const UI::FileDropZoneResult dz = UI::FileDropZone(S("gallery_dropzone"),
                    UI::FileDropZoneOptions{}
                        .Title(Label(S("Drag and drop images here")))
                        .Description(Label(S("Accepts .png, .jpg, .svg, .webp — drop files from Explorer")))
                        .BrowseLabel(Label(S("Browse files")))
                        .AcceptExtensions(Label(S(".png, .jpg, .jpeg, .svg, .webp")))
                        .Status(p->DroppedRejected > 0 && p->DroppedAccepted == 0 ? UI::ValidationState::Warning : UI::ValidationState::None));
                if (dz.BrowseClicked) p->BrowseClicks++;
                if (dz.Dropped())
                {
                    p->DroppedAccepted = dz.FileCount;
                    p->DroppedRejected = dz.RejectedCount;
                    if (dz.FileCount > 0 && dz.Files)
                        SStr_Copy(p->LastFile, dz.Files[0]);
                    else
                        p->LastFile[0] = 0;
                }

                SChar statusBuf[320];
                if (p->LastFile[0])
                    SStr_Format(statusBuf, S("Accepted: %u | Rejected: %u | First: %s | Browse clicks: %u"), p->DroppedAccepted, p->DroppedRejected, p->LastFile, p->BrowseClicks);
                else
                    SStr_Format(statusBuf, S("Accepted: %u | Rejected: %u | Browse clicks: %u"), p->DroppedAccepted, p->DroppedRejected, p->BrowseClicks);
                UI::Text(S("dropzone_status"), Label(statusBuf),
                    UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Small)).FontColor(MutedText()));
                UI::EndContainer();
            }
            UI::EndContainer();
            EndSection();
        }

        void Initialize(SArena* permanentArena)
        {
            p = SArena_Push<State>(permanentArena);
            p->Calendar = UI::Calendar::MakeState();
            p->MondayCalendar = UI::Calendar::MakeState();
            p->DisabledCalendar = UI::Calendar::MakeState();
            p->Day = c_day;
            p->MondayDay = c_day;

            p->EmptyDate = UI::DatePicker::MakeState();
            p->IsoDate = UI::DatePicker::MakeState();
            p->LongDate = UI::DatePicker::MakeState();
            p->RangeDate = UI::DatePicker::MakeState();
            p->BareDate = UI::DatePicker::MakeState();
            p->DisabledDate = UI::DatePicker::MakeState();
            p->IsoDateValue = c_day;
            p->LongDateValue = c_day;
            p->RangeDateValue = { { 2024, 5, 10 }, { 2024, 5, 17 } };
            p->BareDateValue = c_day;

            p->Time24 = UI::TimePicker::MakeState();
            p->Time12 = UI::TimePicker::MakeState();
            p->BareTime = UI::TimePicker::MakeState();
            p->DisabledTime = UI::TimePicker::MakeState();
            p->EmptyTime = UI::TimePicker::MakeState();
            p->Time24Value = { 14, 30 };
            p->Time12Value = { 9, 15 };
            p->BareTimeValue = { 16, 45 };

            p->PresetColor = UI::ColorPicker::MakeState();
            p->AlphaColor = UI::ColorPicker::MakeState();
            p->SwatchColor = UI::ColorPicker::MakeState();
            p->BareColor = UI::ColorPicker::MakeState();
            p->DisabledColor = UI::ColorPicker::MakeState();
            p->ColorValue = Color(0x0090FF);
            p->AlphaColorValue = Color(0x30, 0xA4, 0x6C, 0x99);
            p->SwatchColorValue = Color(0xF76B15);
            p->BareColorValue = Color(0x3E63DD);

            p->Tags = UI::MultiSelect::MakeState();
            p->CompactTags = UI::MultiSelect::MakeState();
            p->BareTags = UI::MultiSelect::MakeState();
            p->Team = UI::TreeSelect::MakeState();
            p->BareTeam = UI::TreeSelect::MakeState();
            p->Email = UI::TextInput::MakeState(128);
            p->Project = UI::TextInput::MakeState(128);
            p->TreeLeafOnly = true;
            UI::MultiSelect::SetSelected(p->Tags, 0, true);
            UI::MultiSelect::SetSelected(p->Tags, 1, true);
            UI::MultiSelect::SetSelected(p->Tags, 4, true);
            UI::MultiSelect::SetSelected(p->CompactTags, 2, true);
            UI::MultiSelect::SetSelected(p->CompactTags, 5, true);
            UI::MultiSelect::SetSelected(p->BareTags, 0, true);
            UI::MultiSelect::SetSelected(p->BareTags, 3, true);
            UI::TreeSelect::SetSelectedNodeID(p->Team, 3);
            UI::TreeSelect::SetExpanded(p->Team, 1, true);
            UI::TreeSelect::SetExpanded(p->Team, 2, true);
            UI::TreeSelect::SetSelectedNodeID(p->BareTeam, 7);
            UI::TreeSelect::SetExpanded(p->BareTeam, 6, true);
        }

        void Build()
        {
            Calendars();
            DatePickers();
            TimePickers();
            ColorPickers();
            MultiAndTreePickers();
            FormFieldAndDropZone();
        }

        void BuildLayers() {}

        void Shutdown()
        {
            UI::Calendar::ReleaseState(p->Calendar);
            UI::Calendar::ReleaseState(p->MondayCalendar);
            UI::Calendar::ReleaseState(p->DisabledCalendar);
            UI::DatePicker::ReleaseState(p->EmptyDate);
            UI::DatePicker::ReleaseState(p->IsoDate);
            UI::DatePicker::ReleaseState(p->LongDate);
            UI::DatePicker::ReleaseState(p->RangeDate);
            UI::DatePicker::ReleaseState(p->BareDate);
            UI::DatePicker::ReleaseState(p->DisabledDate);
            UI::TimePicker::ReleaseState(p->Time24);
            UI::TimePicker::ReleaseState(p->Time12);
            UI::TimePicker::ReleaseState(p->BareTime);
            UI::TimePicker::ReleaseState(p->DisabledTime);
            UI::TimePicker::ReleaseState(p->EmptyTime);
            UI::ColorPicker::ReleaseState(p->PresetColor);
            UI::ColorPicker::ReleaseState(p->AlphaColor);
            UI::ColorPicker::ReleaseState(p->SwatchColor);
            UI::ColorPicker::ReleaseState(p->BareColor);
            UI::ColorPicker::ReleaseState(p->DisabledColor);
            UI::MultiSelect::ReleaseState(p->Tags);
            UI::MultiSelect::ReleaseState(p->CompactTags);
            UI::MultiSelect::ReleaseState(p->BareTags);
            UI::TreeSelect::ReleaseState(p->Team);
            UI::TreeSelect::ReleaseState(p->BareTeam);
            UI::TextInput::ReleaseState(p->Email);
            UI::TextInput::ReleaseState(p->Project);
        }
    }

    const Page PickersPage = { S("Pickers"), Initialize, Build, BuildLayers, Shutdown };
}
