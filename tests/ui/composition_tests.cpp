#include "tests/ui/support.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/alert.h"
#include "loopui/ui/components/controls/link.h"
#include "loopui/ui/components/controls/empty_state.h"
#include "loopui/ui/components/controls/breadcrumb.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/controls/chip.h"
#include "loopui/ui/components/controls/file_drop_zone.h"
#include "loopui/ui/components/controls/radio_group.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/stepper.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct ControlsComposedContentApp
    {
        static inline bool Checked, On, Removed, Dismissed, Browse, Selected, Linked, EmptyAction;

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Custom"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Gap(4));
            Checkbox::Begin(S("check"), Checked, Checkbox::Options{}.LabelSide(Checkbox::LabelSide::Left));
            Icon(S("check_icon"), IconId::Home);
            Text(S("check_label"), label);
            if (Checkbox::End().Toggled) Checked = !Checked;
            Toggle::Begin(S("switch"), On);
            Text(S("switch_label"), label);
            if (Toggle::End().Toggled) On = !On;

            Chip::Begin(S("chip"), Chip::Options{}.Selectable(Selected).Removable());
            Badge::Begin(S("nested"));
            Text(S("chip_text"), label);
            Badge::End();
            const auto chip = Chip::End();
            Selected = chip.Selected;
            Removed |= chip.Removed;

            Link::Begin(S("link"));
            Text(S("link_text"), label);
            const auto link = Link::End();
            Linked |= link.Activated();
            Tooltip::Begin(S("tip"), link, Tooltip::Options{}.Delay(0));
            if (Tooltip::AcceptsContent()) Text(S("tip_text"), label);
            Tooltip::End();

            Alert::Begin(S("notice"), Alert::Options{}.Dismissible().Banner());
            Alert::BeginBody();
            Text(S("notice_text"), label);
            Alert::EndBody();
            Button::Build(S("action"), label);
            Dismissed |= Alert::End().Dismissed;

            FileDropZone::Begin(S("zone"), FileDropZone::Options{}.BrowseLabel(label).AcceptExtensions(SString_Literal(GetArena(), S("png"))));
            Text(S("drop_text"), label);
            const auto zone = FileDropZone::End();
            Browse |= zone.BrowseClicked;
            if (zone.Payload) CHECK(zone.FileCount == 1 && zone.RejectedCount == 1);

            const Opt<Color> outside = GetInheritedStyle().Text.FontColor;
            Button::Begin(S("primary"), Button::Options{}.Primary());
            CHECK(GetInheritedStyle().Text.FontColor.Set);
            Text(S("primary_text"), label);
            Button::End();
            CHECK(GetInheritedStyle().Text.FontColor.Set == outside.Set);

            StatusBar::Begin(S("status"));
            StatusBar::BeginItem(S("status_item"));
            Icon(S("status_icon"), IconId::Home);
            StatusBar::EndItem();
            StatusBar::End();
            EmptyState::Begin(S("empty"), EmptyState::Options{}.ActionLabel(label));
            Badge::Begin(S("dot"), Badge::Options{}.Dot());
            CHECK(!Badge::AcceptsContent());
            Badge::End();
            EmptyAction |= EmptyState::End().ActionActivated;
            EndContainer();
        }
    };

    void Controls_ComposedContent_RoutesChildActions()
    {
        using App = ControlsComposedContentApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        DO(app->Engine, "assert tip open == false");
        DO(app->Engine, "click check_label --wait");
        CHECK(App::Checked);
        DO(app->Engine, "click switch_label --wait");
        CHECK(App::On);
        DO(app->Engine, "click chip_text --wait");
        CHECK(App::Selected);
        DO(app->Engine, "click __remove --in chip --wait");
        CHECK(App::Removed);
        DO(app->Engine, "hover link --wait");
        DO(app->Engine, "assert link_text data.style contains underline");
        DO(app->Engine, "assert tip_text");
        DO(app->Engine, "click link_text --wait");
        CHECK(App::Linked);
        DO(app->Engine, "assert tip open == false");
        DO(app->Engine, "click __dismiss --in notice --wait");
        CHECK(App::Dismissed);
        DO(app->Engine, "click __browse --in zone --wait");
        CHECK(App::Browse);
        DO(app->Engine, "drop zone --files C:/a.png,C:/b.txt --hold");
        DO(app->Engine, "drop zone");
        DO(app->Engine, "click __action --in empty --wait");
        CHECK(App::EmptyAction);
        Close(app);
    }

    struct FieldsCompositionApp
    {
        static constexpr const SChar* c_fruits[3] = { S("Apple"), S("Banana"), S("Cherry") };
        static constexpr UI::TreeSelect::Node c_nodes[3] = { { 1, 0, true }, { 2, 1, false }, { 3, 0, false } };
        static inline UI::TextInput::State* Field = nullptr;
        static inline UI::NumberField::State* Number = nullptr;
        static inline UI::TagInput::State* Tags = nullptr;
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::MultiSelect::State* Multi = nullptr;
        static inline UI::TreeSelect::State* Tree = nullptr;
        static inline bool LeadingClicked, TagRemoved;
        static inline i64 Toggled = -1;
        static inline u64 TreeSelected = 0;

        static SString LabelAt(i64 i, void*) { return SString_FromCStr(UI::GetArena(), c_fruits[i]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Field = UI::TextInput::MakeState();
            Number = UI::NumberField::MakeState();
            Tags = UI::TagInput::MakeState(4, 16);
            UI::TagInput::Add(Tags, S("one"), 3);
            UI::TagInput::Add(Tags, S("two"), 3);
            Combo = UI::ComboBox::MakeState();
            Multi = UI::MultiSelect::MakeState();
            UI::MultiSelect::SetSelected(Multi, 1, true);
            Tree = UI::TreeSelect::MakeState();
            LeadingClicked = TagRemoved = false;
            Toggled = -1;
            TreeSelected = 0;
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Field);
            UI::NumberField::ReleaseState(Number);
            UI::TagInput::ReleaseState(Tags);
            UI::ComboBox::ReleaseState(Combo);
            UI::MultiSelect::ReleaseState(Multi);
            UI::TreeSelect::ReleaseState(Tree);
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            const SString custom = SString_Literal(arena, S("Custom"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(8)).Gap(8));

            TextInput::Begin(S("field"), Field, TextInput::Options{}.Width(SizePixels(240)).Clearable());
            TextInput::BeginLeading(Field);
            LeadingClicked |= Button::BuildIcon(S("field_lead"), IconId::Home, Button::Options{}.Ghost()).Activated();
            TextInput::EndLeading(Field);
            TextInput::BeginTrailing(Field);
            Text(S("field_trail"), custom);
            TextInput::EndTrailing(Field);
            TextInput::End(Field);

            NumberField::Begin(S("number"), Number, 2.0);
            NumberField::BeginTrailing(Number);
            Text(S("number_unit"), SString_Literal(arena, S("kg")));
            NumberField::EndTrailing(Number);
            NumberField::End(Number);

            TagInput::Begin(S("tags"), Tags, TagInput::Options{}.Width(SizePixels(300)));
            if (TagInput::Count(Tags) == 2)
            {
                TagInput::BeginItem(Tags, 0);
                Icon(S("tag_icon"), IconId::Home);
                Text(S("tag_text"), custom);
                TagRemoved |= TagInput::EndItem(Tags).Removed;
            }
            for (u32 i = TagInput::Count(Tags) == 2 ? 1 : 0; i < TagInput::Count(Tags); i++) TagInput::BuildItem(Tags, i);
            TagInput::End(Tags);

            const ComboBox::Params cp = { .ItemCount = 3, .LabelAt = LabelAt };
            ComboBox::BeginTrigger(S("combo"), Combo, cp, ComboBox::TriggerOptions{}.Width(SizePixels(200)).Clearable());
            Icon(S("combo_icon"), IconId::Home);
            Text(S("combo_text"), custom);
            ComboBox::EndTrigger(Combo);
            ComboBox::Begin(S("combo_popup"), Combo);
            if (ComboBox::AcceptsContent(Combo))
            {
                for (i64 row = ComboBox::FirstVisibleRow(Combo); row < ComboBox::LastVisibleRow(Combo); ++row)
                    ComboBox::BuildItem(Combo, row, LabelAt(ComboBox::ItemIndex(Combo, row), nullptr));
            }
            ComboBox::End(Combo);

            const MultiSelect::Params mp = { .ItemCount = 3, .LabelAt = LabelAt };
            MultiSelect::BeginTrigger(S("multi"), Multi, mp, MultiSelect::Options{}.Width(SizePixels(240)));
            for (i64 s = 0; s < MultiSelect::SelectionCount(Multi); ++s)
            {
                MultiSelect::BeginSelectedItem(Multi, MultiSelect::SelectedAt(Multi, s));
                Icon(S("chip_icon"), IconId::Home);
                MultiSelect::EndSelectedItem(Multi);
            }
            MultiSelect::EndTrigger(Multi);
            MultiSelect::Begin(S("multi_popup"), Multi);
            if (MultiSelect::AcceptsContent(Multi))
            {
                for (i64 row = MultiSelect::FirstVisibleRow(Multi); row < MultiSelect::LastVisibleRow(Multi); ++row)
                {
                    if (row == 0)
                    {
                        MultiSelect::BeginItem(Multi, row);
                        Text(S("multi_custom"), custom);
                        MultiSelect::EndItem(Multi);
                    }
                    else
                    {
                        MultiSelect::BuildItem(Multi, row, LabelAt(MultiSelect::ItemIndex(Multi, row), nullptr));
                    }
                }
            }
            const MultiSelect::Result multi = MultiSelect::End(Multi);
            if (multi.ToggledIndex >= 0) Toggled = multi.ToggledIndex;

            const TreeSelect::Params tp = { .Nodes = c_nodes, .NodeCount = 3, .LabelAt = LabelAt };
            TreeSelect::BeginTrigger(S("tree"), Tree, tp, TreeSelect::Options{}.Width(SizePixels(240)));
            Text(S("tree_text"), TreeSelect::SelectedLabel(Tree));
            TreeSelect::EndTrigger(Tree);
            TreeSelect::Begin(S("tree_popup"), Tree);
            if (TreeSelect::AcceptsContent(Tree))
            {
                for (i64 row = TreeSelect::FirstVisibleRow(Tree); row < TreeSelect::LastVisibleRow(Tree); ++row)
                {
                    const TreeView::RowInfo info = TreeSelect::Row(Tree, row);
                    if (info.NodeID == 0) break;
                    TreeSelect::BeginItem(Tree, row);
                    Text(S("tree_row"), LabelAt(info.NodeIndex, nullptr));
                    TreeSelect::EndItem(Tree);
                }
            }
            const TreeSelect::Result tree = TreeSelect::End(Tree);
            if (tree.SelectedNodeID) TreeSelected = tree.SelectedNodeID;
            EndContainer();
        }
    };

    void Fields_ComposedParts_ReportOwnerResults()
    {
        using App = FieldsCompositionApp;
        Session* app = OpenFor<App>({ 640, 640 });
        DO(app->Engine, "wait");

        DO(app->Engine, "click field_lead --wait");
        CHECK(App::LeadingClicked);
        DO(app->Engine, "type field abc");
        DO(app->Engine, "assert field value == abc");
        DO(app->Engine, "assert field_trail");
        DO(app->Engine, "assert __text_input_clear_button --in field");
        DO(app->Engine, "assert number_unit");

        DO(app->Engine, "assert tag_text");
        DO(app->Engine, "click __remove --in tag:0 --wait");
        CHECK(App::TagRemoved);
        CHECK(UI::TagInput::Count(App::Tags) == 1);

        DO(app->Engine, "click combo_text --wait");
        DO(app->Engine, "assert combo expanded == true");
        DO(app->Engine, "click __row:3 --in combo_popup --wait");
        DO(app->Engine, "assert combo expanded == false");
        DO(app->Engine, "assert combo selectedIndex == 2");

        DO(app->Engine, "assert chip_icon");
        DO(app->Engine, "click __remove --in multi --wait");
        CHECK(UI::MultiSelect::SelectionCount(App::Multi) == 0);
        DO(app->Engine, "click multi --wait");
        DO(app->Engine, "click multi_custom --wait");
        CHECK(App::Toggled == 0 && UI::MultiSelect::IsSelected(App::Multi, 0));
        DO(app->Engine, "key Escape --wait");

        DO(app->Engine, "click tree --wait");
        DO(app->Engine, "click __row:3 --in tree_popup --wait");
        CHECK(App::TreeSelected == 3);
        DO(app->Engine, "assert tree_text text == Cherry");
        Close(app);
    }

    struct SelectionComposedItemsApp
    {
        static inline i32 Selected = 0;
        static inline i32 Segment = 0;
        static inline u32 Active = 0;
        static inline bool CrumbClicked = false;

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Default"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Gap(8));

            const SegmentedButton::Item segments[] = { { label }, { label } };
            SegmentedButton::Begin(S("segments"), segments, 2, Segment);
            SegmentedButton::BuildItem(0);
            const Element& segment = SegmentedButton::BeginItem(1);
            CHECK(segment.Behavior.Selected == (Segment == 1));
            Text(S("custom_segment"), label);
            SegmentedButton::EndItem();
            const auto result = SegmentedButton::End();
            if (result.ClickedIndex >= 0) Segment = result.ClickedIndex;

            const bool selected[] = { true, true };
            SegmentedButton::BeginMulti(S("multi"), segments, 2, selected);
            SegmentedButton::BuildItem(0);
            const Element& multi = SegmentedButton::BeginItem(1);
            CHECK(multi.Behavior.Selected);
            Icon(S("multi_icon"), IconId::Home);
            SegmentedButton::EndItem();
            SegmentedButton::End();

            const RadioGroup::Item choices[] = { { label }, { label }, { label, true } };
            RadioGroup::Begin(S("choices"), choices, 3, Selected);
            RadioGroup::BuildItem(0);
            RadioGroup::BeginItem(1);
            Text(S("custom_choice"), label);
            RadioGroup::EndItem();
            RadioGroup::BuildItem(2);
            Selected = RadioGroup::End().Selected;

            const Breadcrumb::Item crumbs[] = { { label }, { label }, { label }, { label } };
            Breadcrumb::Begin(S("crumbs"), crumbs, 4, Breadcrumb::Options{}.MaxItems(2));
            CHECK(Breadcrumb::VisibleItemCount() == 2 && Breadcrumb::VisibleItemIndex(1) == 3);
            Breadcrumb::BeginItem(0);
            Text(S("custom_crumb"), label);
            Breadcrumb::EndItem();
            Breadcrumb::BuildItem(3);
            if (Breadcrumb::End().Clicked == 0) CrumbClicked = true;

            const Stepper::Item steps[] = { { label }, { label } };
            Stepper::Begin(S("steps"), steps, 2, Active, Stepper::Options{}.Interactive().AllowFutureNavigation());
            Stepper::BuildItem(0);
            Stepper::BeginItem(1);
            Text(S("custom_step"), label);
            Stepper::EndItem();
            const auto step = Stepper::End();
            if (step.Clicked >= 0) Active = (u32)step.Clicked;

            const auto empty = SegmentedButton::Build(S("empty"), nullptr, 0, -1);
            const auto emptyMulti = SegmentedButton::BuildMulti(S("empty_multi"), nullptr, 0, nullptr);
            CHECK(empty.Box && empty.ClickedIndex == -1);
            CHECK(emptyMulti.Box && emptyMulti.ClickedIndex == -1);
            EndContainer();
        }
    };

    void Selection_ComposedItems_ReportActivatedIndices()
    {
        Session* app = OpenFor<SelectionComposedItemsApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "click custom_segment --wait");
        CHECK(SelectionComposedItemsApp::Segment == 1);
        DO(app->Engine, "click custom_choice --wait");
        CHECK(SelectionComposedItemsApp::Selected == 1);
        DO(app->Engine, "click custom_crumb --wait");
        CHECK(SelectionComposedItemsApp::CrumbClicked);
        DO(app->Engine, "click custom_step --wait");
        CHECK(SelectionComposedItemsApp::Active == 1);
        Close(app);
    }

    struct InsetApp
    {
        static inline UI::TagInput::State* Tags = nullptr;
        static inline UI::ElementID Chip = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Tags = UI::TagInput::MakeState();
            UI::TagInput::Add(Tags, S("one"), 3);
        }

        static void Shutdown() { UI::TagInput::ReleaseState(Tags); }

        static void Build()
        {
            using namespace UI;
            BeginContainer(S("root"), ElementOptions{}.Column().AlignItems(AlignItems::Start).Width(SizeFill()).Height(SizeFill()));
            Checkbox::Build(S("check"), true, {}, Checkbox::Options{}.Framed());
            Alert::Build(S("alert"), SString_Literal(GetArena(), S("Saved")), {}, Alert::Options{}.Dismissible());
            TagInput::Begin(S("tags"), Tags);
            Chip = TagInput::BeginItem(Tags, 0).ID;
            TagInput::EndItem(Tags);
            TagInput::End(Tags);
            EndContainer();
        }
    };

    void Insets_AcrossScales_StayEven()
    {
        using namespace UI;
        Session* app = OpenFor<InsetApp>({ 640, 480 });
        for (const SChar* scale : { S("prefer scale 1"), S("prefer scale 1.25"), S("prefer scale 1.5"), S("prefer scale 1.75") })
            for (const ComponentSize size : { ComponentSize::Small, ComponentSize::Medium, ComponentSize::Large })
            {
                Do(app->Engine, scale, __LINE__);
                Settings::SetDefaultComponentSize(size);
                DO(app->Engine, "step 2");

                const Physical::Rect check = QueryBorderBox(app->Engine, S("check"));
                CHECK(check.Right - check.Left == check.Bottom - check.Top);

                const Physical::Rect title = QueryBorderBox(app->Engine, S("__title --in alert"));
                const Physical::Rect dismiss = QueryBorderBox(app->Engine, S("__dismiss --in alert"));
                CHECK(abs((title.Top + title.Bottom) - (dismiss.Top + dismiss.Bottom)) <= 1);

                const Physical::Rect tags = QueryBorderBox(app->Engine, S("tags"));
                const Physical::Rect chip = ShownRect(InsetApp::Chip);
                CHECK(chip.Left - tags.Left == chip.Top - tags.Top);
            }
        Close(app);
    }

    struct CustomWidgetOptions : UI::OptionsBase<CustomWidgetOptions, UI::OptionCap::Control> {};

    struct ControlGeometryApp
    {
        static inline UI::TextInput::State* Field = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*) { Field = UI::TextInput::MakeState(); }
        static void Shutdown() { UI::TextInput::ReleaseState(Field); }

        static void Build()
        {
            using namespace UI;
            const SString label = SString_Literal(GetArena(), S("Label"));
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()));
            BeginContainer(S("custom"), Chrome::Control().Row().Width(SizeFit()));
            Text(S("first"), label);
            Text(S("second"), label);
            EndContainer();
            Button::Build(S("button"), label);
            TextInput::Build(S("field"), Field, TextInput::Options{}.Bare());
            Checkbox::Build(S("check"), true, label, Checkbox::Options{}.Framed());
            Checkbox::Build(S("plain"), true, label);
            Checkbox::Build(S("sized_check"), true, label, Checkbox::Options{}.Size(EffectiveComponentSize()));
            Toggle::Build(S("toggle"), true, label);
            Toggle::Build(S("sized_toggle"), true, label, Toggle::Options{}.Size(EffectiveComponentSize()));
            const RadioGroup::Item choices[] = { { label } };
            RadioGroup::Build(S("radio"), choices, 1, 0);
            const SegmentedButton::Item segments[] = { { label }, { label } };
            SegmentedButton::Build(S("segments"), segments, 2, 0);
            StatusBar::Begin(S("status"), StatusBar::Options{}.Size(EffectiveComponentSize()));
            StatusBar::BuildItem(S("item"), label);
            StatusBar::End();
            Chip::Build(S("chip"), label);
            Badge::Build(S("badge"), label);
            Button::Build(S("short_button"), label, Button::Options{}.Height(SizePixels(20)).Padding(0).BorderRadius(1));
            Button::Build(S("thick_button"), label, Button::Options{}.Border(Border(3)).Padding(0));
            EndContainer();
        }
    };

    void ControlGeometry_SizeAndRoundness_AlignBuiltInAndCustomControls()
    {
        using namespace UI;
        Session* app = OpenFor<ControlGeometryApp>({ 640, 640 });
        for (auto size : { ComponentSize::Small, ComponentSize::Medium, ComponentSize::Large })
        {
            Settings::SetDefaultComponentSize(size);
            for (u32 percent : { 0u, 100u, 320u })
            {
                CHECK(Settings::SetRoundnessPercent(percent));
                DO(app->Engine, "step 2");
                const auto custom = QueryBox(app->Engine, S("custom"));
                const auto metrics = GetControlMetrics(size);
                CHECK(custom.Height == (i32)metrics.Height.Value);
                CHECK(custom.Radius == metrics.CornerRadius);
                if (percent == 0) CHECK(custom.Radius == 0);
                if (percent == 320) CHECK(custom.Radius == custom.Height / 2);
                const auto first = QueryBox(app->Engine, S("first"));
                const auto second = QueryBox(app->Engine, S("second"));
                CHECK(first.X - custom.X == metrics.Padding.Left);
                CHECK(second.X - first.X - first.Width == metrics.Gap);
                for (auto id : { S("button"), S("field"), S("check"), S("toggle"), S("__item:0 --in radio"), S("segments"), S("item") })
                {
                    const auto box = QueryBox(app->Engine, id);
                    CHECK(box.Height == custom.Height && box.Radius == custom.Radius);
                }
            }
            CHECK(QueryBox(app->Engine, S("plain")).Width == QueryBox(app->Engine, S("sized_check")).Width);
            CHECK(QueryBox(app->Engine, S("toggle")).Width == QueryBox(app->Engine, S("sized_toggle")).Width);
            const auto chip = QueryBox(app->Engine, S("chip"));
            CHECK(chip.Height == (i32)Chip::Height(size).Value && chip.Height < (i32)ControlMinHeight(size).Value);
            CHECK(QueryBox(app->Engine, S("badge")).Height == chip.Height);
            const auto fixed = QueryBox(app->Engine, S("short_button"));
            CHECK(fixed.Height == 20 && fixed.Radius == 1);
            CHECK(QueryBox(app->Engine, S("thick_button")).Height == ControlMinHeight(size, Border(3)).Value);
        }
        Settings::SetDefaultComponentSize(ComponentSize::Large);
        CHECK(Settings::SetTypography(Font::FamilyOf(S("Arial, sans-serif")), 13));
        DO(app->Engine, "step 2");
        CHECK(QueryBox(app->Engine, S("check")).Height == QueryBox(app->Engine, S("custom")).Height);
        Close(app);
    }

    struct ComponentOptionDefaultsApp
    {
        static inline bool Passed = false;

        static void DefaultBg(UI::Element*) {}
        static void DefaultFg(UI::Element*) {}
        static void CallerFg(UI::Element*) {}
        static Physical::Size DefaultMeasure(UI::LayoutNode*, UI::Constraints) { return {}; }
        static Physical::Size CallerMeasure(UI::LayoutNode*, UI::Constraints) { return {}; }

        static void Build()
        {
            UI::ElementOptions defaults = UI::ElementOptions{}
                .Width(UI::SizeFill())
                .Height(UI::SizePixels(120))
                .KeyboardActivatable(true)
                .FontSize(16)
                .RenderBackground(DefaultBg)
                .RenderForeground(DefaultFg);
            defaults.Style.MeasureContent = DefaultMeasure;

            const UI::ElementOptions merged = CustomWidgetOptions{}
                .Height(UI::SizePixels(80))
                .KeyboardFocusable(false)
                .WithDefaults(defaults);
            const bool mergeOk = merged.Layout.Width.Set && merged.Layout.Width.Value.Kind == UI::SizeKind::Fill
                && merged.Layout.Height.Set && merged.Layout.Height.Value.Value == 80.0f
                && merged.Text.FontSize.Set && merged.Text.FontSize.Value == 16
                && merged.Behavior.KeyboardFocusable.Set && !merged.Behavior.KeyboardFocusable.Value
                && merged.Behavior.KeyboardActivatable.Set && !merged.Behavior.KeyboardActivatable.Value
                && merged.Style.RenderBackground == DefaultBg
                && merged.Style.RenderForeground == DefaultFg
                && merged.Style.MeasureContent == DefaultMeasure;

            CustomWidgetOptions callerOverrides = CustomWidgetOptions{}.RenderForeground(CallerFg);
            callerOverrides.Style.MeasureContent = CallerMeasure;
            const UI::ElementOptions overridden = callerOverrides.WithDefaults(defaults);
            const bool overrideOk = overridden.Style.RenderBackground == DefaultBg
                && overridden.Style.RenderForeground == CallerFg
                && overridden.Style.MeasureContent == CallerMeasure;

            const UI::ComponentSize baseSize = UI::EffectiveComponentSize();
            const UI::ControlMetrics baseMetrics = UI::GetControlMetrics();
            const bool defaultsOk = UI::Chip::Height().Value == UI::Chip::Height(baseSize).Value
                && UI::Overlay::SurfaceDefaults()._Size.Or(UI::ComponentSize::Medium) == baseSize
                && baseMetrics.CornerRadius == UI::ControlCornerRadius(baseSize)
                && UI::ControlMinHeight().Value == baseMetrics.Height.Value;

            UI::InheritedStyle inherited = {};
            inherited.Size = UI::ComponentSize::Large;
            UI::PushInheritedStyle(inherited);
            const UI::ComponentSize inheritedSize = UI::EffectiveComponentSize();
            const UI::ComponentSize explicitSize = UI::EffectiveComponentSize(UI::ComponentSize::Small);
            const UI::ControlMetrics largeMetrics = UI::GetControlMetrics();
            const UI::ControlMetrics smallMetrics = UI::GetControlMetrics(UI::ComponentSize::Small);
            const auto field = UI::Chrome::FieldFrame(UI::ComponentSize::Small, UI::FieldStyle::Outlined, UI::ValidationState::Error);
            const auto panel = UI::Chrome::Panel();
            const bool inheritedOk = inheritedSize == UI::ComponentSize::Large
                && explicitSize == UI::ComponentSize::Small
                && largeMetrics.Height.Value > smallMetrics.Height.Value
                && largeMetrics.Gap > smallMetrics.Gap
                && largeMetrics.CornerRadius == UI::ControlCornerRadius(UI::ComponentSize::Large)
                && smallMetrics.CornerRadius == UI::ControlCornerRadius(UI::ComponentSize::Small)
                && largeMetrics.CornerRadius > smallMetrics.CornerRadius
                && panel.Layout.Border->Top == largeMetrics.BorderWidth
                && panel.Style.BorderRadius->TopLeft == UI::PanelCornerRadius(inheritedSize)
                && field.Layout.Border->Top == smallMetrics.BorderWidth
                && field.Style.BorderRadius->TopLeft == smallMetrics.CornerRadius
                && field.Style.BorderColor == UI::Theme::GetColor(UI::Theme::ColorToken::Danger)
                && UI::ControlMinHeight(field._Size, UI::Border(0)).Value == smallMetrics.Height.Value - 2u * smallMetrics.BorderWidth
                && UI::ControlMinHeight().Value == largeMetrics.Height.Value;
            UI::PopInheritedStyle();

            Passed = mergeOk && overrideOk && defaultsOk && inheritedOk;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            UI::EndContainer();
        }
    };

    void ComponentOptions_InheritedDefaults_RespectExplicitOverrides()
    {
        ComponentOptionDefaultsApp::Passed = false;
        Session* app = OpenFor<ComponentOptionDefaultsApp>({ 320, 200 });
        DO(app->Engine, "step 1");
        CHECK(ComponentOptionDefaultsApp::Passed);

        const auto panel = CustomWidgetOptions{}.Padding(0).Border(2).MaxWidth(UI::SizePixels(24))
            .BorderRadius(32).WithDefaults(UI::Chrome::Panel());
        const auto region = UI::Chrome::InsetRegion(panel, UI::SizePixels(40));
        CHECK(region.Insets.Left == 0 && region.MaxWidth == 20);
        CHECK(region.RowRadius(UI::SizePixels(32)) == 10);
        CHECK(UI::Chrome::InsetRegion(panel, UI::SizePixels(16)).RowRadius(UI::SizePixels(32)) == 6);

        const auto safe = UI::Chrome::SafePadding(Logical::Corners(16, 0, 0, 0), UI::Padding(1));
        const i32 dx = 16 - safe.Left, dy = 16 - safe.Top;
        CHECK(dx * dx + dy * dy <= 16 * 16);
        CHECK(safe.Right == 1 && safe.Bottom == 1);
        Close(app);
    }
}
