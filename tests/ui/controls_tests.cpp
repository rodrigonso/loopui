#include "tests/ui/support.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/ui/components/controls/avatar.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    void AvatarAndTagInput_UserText_NormalizeInitialsAndTags()
    {
        const SArenaTemp arena = SArena_BeginScratch();
        auto initials = [&](const SChar* name, const SChar* expected)
        {
            SChar out[5];
            const u32 count = UI::Avatar::Initials(SString_FromCStr(arena.Arena, name), out);
            return count == SStr_Length(expected) && !SStr_Compare(out, expected);
        };
        CHECK(initials(S("Ada Lovelace"), S("AL")));
        CHECK(initials(S("  grace   brewster hopper "), S("GH")));
        CHECK(initials(S("linus"), S("L")));
        CHECK(initials(S("   "), S("")));
        CHECK(initials(S("\u00e9mile zola"), S("\u00c9Z")));
        CHECK(initials(S("\U0001F600 smile"), S("\U0001F600S")));
        SArena_EndScratch(arena);

        auto add = [](UI::TagInput::State* state, const SChar* text) { return UI::TagInput::Add(state, text, SStr_Length(text)); };
        auto is = [](UI::TagInput::State* state, u32 index, const SChar* text) { return !SStr_Compare(SString_Cstr(UI::TagInput::Get(state, index)), text); };
        UI::TagInput::State* tags = UI::TagInput::MakeState(3, 5);
        CHECK(add(tags, S("  ui ")) && is(tags, 0, S("ui")));
        CHECK(!add(tags, S("UI")) && !add(tags, S("   ")));
        CHECK(UI::TagInput::Add(tags, S("UI"), 2, true));
        CHECK(add(tags, S("motion")) && is(tags, 2, S("motio")));
        CHECK(!add(tags, S("full")) && UI::TagInput::Count(tags) == 3);
        UI::TagInput::Remove(tags, 0);
        CHECK(UI::TagInput::Count(tags) == 2 && is(tags, 0, S("UI")) && is(tags, 1, S("motio")));
        CHECK(add(tags, S("again")) && is(tags, 2, S("again")));
        UI::TagInput::Clear(tags);
        CHECK(UI::TagInput::Count(tags) == 0 && add(tags, S("ui")));
        UI::TagInput::ReleaseState(tags);
    }

    struct ControlsValidationApp
    {
        static inline UI::Checkbox::CheckState Check = UI::Checkbox::CheckState::Indeterminate;
        static inline bool Toggled = false;
        static inline u32 LoadingClicks = 0;
        static inline bool ClearedFired = false;
        static inline UI::TextInput::State* Text = nullptr;
        static inline UI::NumberField::State* Number = nullptr;
        static inline f64 NumValue = 10.0;
        static inline UI::TagInput::State* Tags = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Check = UI::Checkbox::CheckState::Indeterminate;
            Toggled = false;
            LoadingClicks = 0;
            ClearedFired = false;
            Text = UI::TextInput::MakeState(64);
            Number = UI::NumberField::MakeState();
            NumValue = 10.0;
            Tags = UI::TagInput::MakeState(0, 16);
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Text);
            UI::NumberField::ReleaseState(Number);
            UI::TagInput::ReleaseState(Tags);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8).Padding(UI::Padding(12)));
            {
                UI::BeginContainer(S("row1"), UI::ElementOptions{}.Row().Gap(8).AlignItems(UI::AlignItems::Center));
                {
                    const UI::Checkbox::Result cb = UI::Checkbox::Build(S("cb_ind"), Check, SString_Literal(frame, S("Select all")));
                    if (cb.Toggled) Check = (Check == UI::Checkbox::CheckState::Checked) ? UI::Checkbox::CheckState::Unchecked : UI::Checkbox::CheckState::Checked;

                    UI::Checkbox::Build(S("cb_framed"), false, SString_Literal(frame, S("Starred")), UI::Checkbox::Options{}.Framed());
                    UI::Checkbox::Build(S("cb_framed_left"), false, SString_Literal(frame, S("Pinned")),
                        UI::Checkbox::Options{}.Framed().LabelSide(UI::Checkbox::LabelSide::Left));

                    if (UI::Button::Build(S("btn_load"), SString_Literal(frame, S("Saving")), UI::Button::Options{}.Primary().Loading()).Activated())
                        ++LoadingClicks;
                    if (UI::Button::Build(S("btn_tog"), SString_Literal(frame, S("Bold")), UI::Button::Options{}.Toggled(Toggled)).Activated())
                        Toggled = !Toggled;

                    UI::Badge::Build(S("bd_ok"), SString_Literal(frame, S("OK")), UI::Badge::Options{}.Success());
                    UI::Badge::Build(S("bd_warn"), SString_Literal(frame, S("Warn")), UI::Badge::Options{}.Warning());
                    UI::Badge::Build(S("bd_info"), SString_Literal(frame, S("Info")), UI::Badge::Options{}.Info());
                    UI::Badge::Build(S("bd_dot"), SString{}, UI::Badge::Options{}.Danger().Dot());
                    UI::Badge::BuildCount(S("bd_cnt"), 120, 99, UI::Badge::Options{}.Accent());
                }
                UI::EndContainer();

                UI::BeginContainer(S("row2"), UI::ElementOptions{}.Row().Gap(8).AlignItems(UI::AlignItems::Center));
                {
                    const UI::TextInput::Result ti = UI::TextInput::Build(S("ti"), Text,
                        UI::TextInput::Options{}.Width(UI::SizePixels(220)).Status(UI::ValidationState::Error).Clearable().Prefix(S("$")).Suffix(S("USD")));
                    if (ti.Cleared) ClearedFired = true;

                    const UI::NumberField::Result nf = UI::NumberField::Build(S("nf"), Number, NumValue,
                        UI::NumberField::Options{}.Range(0.0, 100.0).Step(2.0).Status(UI::ValidationState::Warning).Prefix(S("$")).Suffix(S("kg")));
                    if (nf.Changed) NumValue = nf.Value;
                }
                UI::EndContainer();

                UI::TagInput::Build(S("tags"), Tags,
                    UI::TagInput::Options{}.Width(UI::SizePixels(360)).Status(UI::ValidationState::Success).Delimiters(S(",;")));
            }
            UI::EndContainer();
        }
    };

    static void CheckCheckboxStates(Automation::Engine* engine)
    {
        DO(engine, "assert cb_ind.indeterminate == true");
        DO(engine, "assert cb_ind.checkState == indeterminate");
        DO(engine, "assert cb_ind.checked == false");
        DO(engine, "click cb_ind --wait");
        DO(engine, "assert cb_ind.indeterminate == false");
        DO(engine, "assert cb_ind.checkState == checked");
        DO(engine, "assert cb_ind.checked == true");

        {
            const u64 gap = QueryNumber(engine, S("query cb_ind --fields layout.columnGap"), { S("layout"), S("columnGap") });
            const u64 indBX = QueryBorderDim(engine, S("cb_ind"), S("x"));
            const u64 indCX = QueryNumber(engine, S("query cb_ind --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            const u64 box = (indCX - indBX) - gap;

            const u64 bX = QueryBorderDim(engine, S("cb_framed"), S("x"));
            const u64 bH = QueryBorderDim(engine, S("cb_framed"), S("height"));
            const u64 cX = QueryNumber(engine, S("query cb_framed --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            const u64 innerH = bH - 2;
            const u64 topInset = (innerH - box) / 2;
            const u64 bottomInset = innerH - box - topInset;
            const u64 leftInset = (cX - bX - 1) - box - gap;
            CHECK(topInset == bottomInset);
            CHECK(leftInset == topInset);

            const u64 lbX = QueryBorderDim(engine, S("cb_framed_left"), S("x"));
            const u64 lbW = QueryBorderDim(engine, S("cb_framed_left"), S("width"));
            const u64 lcX = QueryNumber(engine, S("query cb_framed_left --fields geometry.content"), { S("geometry"), S("content"), S("x") });
            const u64 lcW = QueryNumber(engine, S("query cb_framed_left --fields geometry.content"), { S("geometry"), S("content"), S("width") });
            const u64 rightInset = (lbX + lbW - 1) - (lcX + lcW) - gap - box;
            CHECK(rightInset == topInset);
        }
    }

    static void CheckButtonAndBadgeStates(Automation::Engine* engine)
    {
        DO(engine, "assert btn_load.loading == true");
        FAILS(engine, "click btn_load", "disabled_target");
        CHECK(ControlsValidationApp::LoadingClicks == 0);
        DO(engine, "assert btn_tog.toggled == false");
        DO(engine, "click btn_tog --wait");
        DO(engine, "assert btn_tog.toggled == true");

        DO(engine, "assert bd_ok.variant == success");
        DO(engine, "assert bd_warn.variant == warning");
        DO(engine, "assert bd_info.variant == info");
        DO(engine, "assert bd_dot.dot == true");
        DO(engine, "assert bd_cnt.label == 99+");
    }

    static void CheckTextInputValidation(Automation::Engine* engine)
    {
        DO(engine, "assert ti.status == error");
        DO(engine, "assert --in ti __prefix");
        DO(engine, "assert --in ti __suffix");
        DO(engine, "type ti 42 --wait");
        DO(engine, "assert ti.value == 42");
        DO(engine, "click --in ti __text_input_clear_button --wait");
        DO(engine, "assert ti.value == ''");
        CHECK(ControlsValidationApp::ClearedFired);
    }

    static void CheckNumberFieldStepping(Automation::Engine* engine, EventQueue::Queue* queue)
    {
        DO(engine, "assert nf.status == warning");
        DO(engine, "assert --in nf __prefix");
        DO(engine, "assert --in nf __suffix");
        FAILS(engine, "scroll nf --by 0,-3", "unsupported_target");
        DO(engine, "click --in nf __field --wait");
        DO(engine, "scroll nf --by 0,-3 --wait");
        DO(engine, "assert nf.value == 12");
        DO(engine, "scroll nf --by 0,3 --wait");
        DO(engine, "assert nf.value == 10");

        for (int i = 0; i < 5; ++i) DO(engine, "key arrow-down --wait");
        DO(engine, "assert nf.value == 0");
        EventQueue::PostKey(queue, Input::Keys::ArrowDown, Input::KeyPhase::Press, 0);
        EventQueue::PostKey(queue, Input::Keys::ArrowUp, Input::KeyPhase::Press, 0);
        DO(engine, "wait --frames 1");
        DO(engine, "assert nf.value == 2");
    }

    static void CheckTagDelimitersAndCapacity(Automation::Engine* engine, EventQueue::Queue* queue)
    {
        DO(engine, "assert tags.status == success");
        DO(engine, "type --in tags __tag_input_field 'alpha;beta,' --wait");
        DO(engine, "assert tags.count == 2");
        EventQueue::PostText(queue, u'x');
        EventQueue::PostKey(queue, Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        DO(engine, "wait --frames 1");
        DO(engine, "assert tags.count == 2");
        DO(engine, "key backspace --wait");
        DO(engine, "assert tags.count == 1");
        DO(engine, "type --in tags __tag_input_field 'beta,' --wait");
        for (u32 i = 0; i < 20; ++i)
        {
            SChar buf[16];
            const u32 len = SStr_Format(buf, S("t%u"), i);
            CHECK(UI::TagInput::Add(ControlsValidationApp::Tags, buf, len));
        }
        CHECK(UI::TagInput::Count(ControlsValidationApp::Tags) == 22);
    }

    void Controls_ValidationAndStateChanges_ReflectValuesAndStatus()
    {
        Session* app = OpenFor<ControlsValidationApp>({ 720, 420 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");

        CheckCheckboxStates(engine);
        CheckButtonAndBadgeStates(engine);
        CheckTextInputValidation(engine);
        auto* queue = Host::Offscreen::GetEvents(app->Host);
        CheckNumberFieldStepping(engine, queue);
        CheckTagDelimitersAndCapacity(engine, queue);

        Close(app);
    }
}
