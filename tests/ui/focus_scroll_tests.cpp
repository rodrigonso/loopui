#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/fields/markdown.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    struct FocusRevealApp
    {
        static constexpr const SChar* c_outer[6] = { S("o0"), S("o1"), S("o2"), S("o3"), S("o4"), S("o5") };
        static constexpr const SChar* c_inner[6] = { S("i0"), S("i1"), S("i2"), S("i3"), S("i4"), S("i5") };

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("outer"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Column().Gap(UI::Sp(40)).Overflow(UI::Overflow::Auto));
            for (u32 i = 0; i < 6; ++i) UI::Button::Build(c_outer[i], SString_Literal(frame, S("Outer")));
            UI::BeginContainer(S("inner"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(90)).FlexShrink(0).Column().Gap(UI::Sp(30)).Overflow(UI::Overflow::Auto));
            for (u32 i = 0; i < 6; ++i) UI::Button::Build(c_inner[i], SString_Literal(frame, S("Inner")));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Focus_TabTraversal_RevealsNestedTargets()
    {
        using App = FocusRevealApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "step 2");

        auto Box = [&](const SChar* line, i64* top, i64* bottom)
        {
            const Json::Value* found = Automation::Result(Automation::Run(app->Engine, line));
            const Json::Value* border = found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::Get(Json::Get(&found->ArrayValue.Items[0], S("geometry")), S("border")) : nullptr;
            const Json::Value* y = Json::Get(border, S("y"));
            const Json::Value* h = Json::Get(border, S("height"));
            *top = (i64)Json::AsNumber(y, -1);
            *bottom = *top + (i64)Json::AsNumber(h);
        };
        i64 outerTop = 0, outerBottom = 0, innerTop = 0, innerBottom = 0;
        Box(S("query outer --fields geometry.border"), &outerTop, &outerBottom);

        u32 hidden = 0, inside = 0;
        bool reachedLast = false;
        for (u32 step = 0; step < 14 && !reachedLast; ++step)
        {
            DO(app->Engine, "key tab --wait");
            const Json::Value* root = Automation::Result(Automation::Run(app->Engine, S("query --depth 0 --fields focus")));
            const Json::Value* focus = Json::Get(root, S("focus"));
            SChar line[96];
            SStr_Format(line, S("query --element %s --fields id,geometry.border"), Json::IsString(focus) ? Json::AsString(focus) : S("0x0"));
            const Json::Value* found = Automation::Result(Automation::Run(app->Engine, line));
            SChar id[32] = {};
            SStr_Copy(id, found && Json::IsArray(found) && found->ArrayValue.Count == 1 ? Json::AsString(Json::Get(&found->ArrayValue.Items[0], S("id"))) : S(""));
            i64 top = 0, bottom = 0;
            Box(line, &top, &bottom);
            if (top < outerTop || bottom > outerBottom) hidden++;
            if (id[0] == u'i')
            {
                inside++;
                Box(S("query inner --fields geometry.border"), &innerTop, &innerBottom);
                if (top < innerTop || bottom > innerBottom) hidden++;
            }
            reachedLast = !SStr_Compare(id, S("i5"));
        }
        CHECK(reachedLast && inside == 6 && hidden == 0);
        CHECK(QueryNumber(app->Engine, S("query outer --fields scroll"), { S("scroll"), S("y") }) > 0);
        CHECK(QueryNumber(app->Engine, S("query inner --fields scroll"), { S("scroll"), S("y") }) > 0);
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        DO(app->Engine, "key shift+tab --wait");
        CHECK(QueryNumber(app->Engine, S("query inner --fields scroll"), { S("scroll"), S("y") }) == 0);
        Close(app);
    }

    struct FocusQueuedKeysApp
    {
        static inline int First;
        static inline int Second;

        static void Initialize(SArena*, SArena*, const SChar*) { First = Second = 0; }

        static void Build()
        {
            using namespace UI;
            if (Button::Build(S("first"), SString_Literal(GetArena(), S("First"))).Activated()) ++First;
            if (Button::Build(S("second"), SString_Literal(GetArena(), S("Second"))).Activated()) ++Second;
            Button::Build(S("third"), SString_Literal(GetArena(), S("Third")));
        }
    };

    void Focus_QueuedKeys_ActivateInTraversalOrder()
    {
        using App = FocusQueuedKeysApp;
        Session* app = OpenFor<App>();
        auto* queue = Host::GetEvents(app->Host);
        auto press = [&](Input::Key key, u16 mods = 0) { EventQueue::Sink(queue).Key(key, Input::KeyPhase::Press, mods); };

        press(Input::Keys::Tab);
        press(Input::Keys::Enter);
        press(Input::Keys::Tab);
        DO(app->Engine, "wait");
        CHECK(App::First == 1 && App::Second == 0);
        DO(app->Engine, "assert second state.keyboardFocus == hot");

        press(Input::Keys::Space);
        EventQueue::Sink(queue).Text(u' ');
        press(Input::Keys::Tab);
        press(Input::Keys::Tab);
        DO(app->Engine, "wait");
        CHECK(App::First == 1 && App::Second == 1);
        DO(app->Engine, "assert first state.keyboardFocus == hot");

        press(Input::Keys::Enter);
        press(Input::Keys::Tab, Input::Modifier::Shift);
        DO(app->Engine, "wait");
        CHECK(App::First == 2 && App::Second == 1);
        DO(app->Engine, "assert third state.keyboardFocus == hot");
        Close(app);
    }

    struct FocusCaptureApp
    {
        static inline UI::TextInput::State* Input = nullptr;
        static inline bool Disabled = false;
        static inline bool Captured = false;
        static inline i8 TabDirection = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Input = UI::TextInput::MakeState(32);
            Disabled = false;
            TabDirection = 0;
        }

        static void Shutdown() { UI::TextInput::ReleaseState(Input); }

        static void Build()
        {
            using namespace UI;
            BeginContainer(S("group"), ElementOptions{}.Disabled(Disabled));
            const auto result = TextInput::Build(S("capture"), Input, TextInput::Options{}.CaptureTab());
            if (Disabled) CHECK(!SetKeyboardFocus(result.Box->ID));
            ConsumeKeys(result, [](const KeyboardOp& op) {
                if (op.Kind != KeyboardOpKind::Tab) return false;
                TabDirection = op.TabDirection;
                return true;
            });
            Captured = GetKeyboardFocus().TabCaptured;
            EndContainer();
            Button::Build(S("after"), SString_Literal(GetArena(), S("After")));
        }
    };

    void Focus_CaptureRelease_PreservesTypingUntilTabOrDisable()
    {
        using App = FocusCaptureApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        DO(engine, "key shift+tab --wait");
        DO(engine, "assert after state.keyboardFocus == hot");
        DO(engine, "key tab --wait");
        DO(engine, "assert capture state.keyboardFocus == active");
        DO(engine, "key shift+tab --wait");
        CHECK(App::Captured && App::TabDirection == -1);
        DO(engine, "key escape --wait");
        CHECK(!App::Captured);
        DO(engine, "key a --wait");
        DO(engine, "assert capture value == a");
        DO(engine, "key tab --wait");
        DO(engine, "assert after state.keyboardFocus == hot");
        DO(engine, "key shift+tab --wait");
        CHECK(App::Captured);
        DO(engine, "key --action nav.releaseKeyboardCapture --wait");
        CHECK(!App::Captured);
        DO(engine, "assert capture state.keyboardFocus == active");
        App::Disabled = true;
        DO(engine, "key b --wait");
        DO(engine, "assert capture value == a");
        DO(engine, "assert capture state.keyboardFocus == none");
        Close(app);
    }

    struct FocusCompositeFieldsApp
    {
        static inline UI::NumberField::State* Number;
        static inline UI::TagInput::State* Tags;
        static inline int Activations;
        static inline bool Focusable;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Number = UI::NumberField::MakeState();
            Tags = UI::TagInput::MakeState();
            UI::TagInput::Add(Tags, S("one"), 3);
            Activations = 0;
            Focusable = true;
        }

        static void Shutdown()
        {
            UI::NumberField::ReleaseState(Number);
            UI::TagInput::ReleaseState(Tags);
        }

        static void Build()
        {
            using namespace UI;
            BeginContainer(S("fields"), ElementOptions{}.Column().Width(SizeFill()));
            Button::Build(S("before"), SString_Literal(GetArena(), S("Before")));
            NumberField::Build(S("number"), Number, 3, NumberField::Options{}.SkipTabOrder(Focusable).KeyboardFocusable(Focusable));
            TagInput::Build(S("tags"), Tags, TagInput::Options{}.SkipTabOrder(Focusable).KeyboardFocusable(Focusable));
            if (Button::Build(S("capture"), SString_Literal(GetArena(), S("Capture")), Button::Options{}.CaptureTab()).Activated())
                ++Activations;
            EndContainer();
        }
    };

    void Focus_CompositeFields_ForwardFocusOptionsToChildren()
    {
        using App = FocusCompositeFieldsApp;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        DO(engine, "click before");
        DO(engine, "key tab");
        DO(engine, "assert capture state.keyboardFocus == hot");
        DO(engine, "key tab");
        DO(engine, "key enter");
        DO(engine, "key escape");
        DO(engine, "key space");
        CHECK(App::Activations == 2);
        DO(engine, "key shift+tab");
        DO(engine, "assert before state.keyboardFocus == hot");
        DO(engine, "click __field --wait");
        DO(engine, "assert __field state.keyboardFocus == active");
        DO(engine, "click __tag_input_field --wait");
        DO(engine, "assert __tag_input_field state.keyboardFocus == active");
        App::Focusable = false;
        DO(engine, "step 2");
        DO(engine, "click before");
        DO(engine, "key tab");
        DO(engine, "assert capture state.keyboardFocus == hot");
        DO(engine, "click __field --wait");
        DO(engine, "assert __field state.keyboardFocus == none");
        DO(engine, "click __tag_input_field --wait");
        DO(engine, "assert __tag_input_field state.keyboardFocus == none");
        Close(app);
    }

    struct FocusEmptyScopeApp
    {
        static inline UI::Modal::State* Modal = nullptr;
        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Modal = UI::Modal::MakeState();
            UI::Modal::Open(Modal);
        }
        static void Shutdown()
        {
            UI::Modal::ReleaseState(Modal);
            Modal = nullptr;
        }
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::Button::Build(S("bg_btn"), SString_Literal(frame, S("Background")));
            UI::Modal::Begin(S("empty_modal"), Modal, UI::Modal::Options{}.Dismissable(false));
            if (UI::Modal::AcceptsContent(Modal))
            {
                UI::Text(S("line_a"), SString_Literal(frame, S("One")));
                UI::Text(S("line_b"), SString_Literal(frame, S("Two")));
            }
            UI::Modal::End(Modal);
            CHECK(!UI::Modal::AcceptsContent(Modal));
        }
    };

    void Focus_EmptyModalScope_StopsTabWithoutEscaping()
    {
        Session* app = OpenFor<FocusEmptyScopeApp>();
        DO(app->Engine, "step 2");
        DO(app->Engine, "key tab --wait");
        DO(app->Engine, "key Shift+tab --wait");
        DO(app->Engine, "assert bg_btn state.keyboardFocus == none");
        Close(app);
    }

    struct FocusNestedScopesApp
    {
        static inline bool ShowTarget, ShowParent, ShowChild;
        static inline UI::ElementID ParentTarget, LogicalTarget;

        static void Build()
        {
            using namespace UI;
            if (ShowTarget) Button::Build(S("origin"), SString_Literal(GetArena(), S("Origin")));
            auto panel = [](const SChar* id, const SChar* item, FocusScopeMode mode, bool& shown)
            {
                if (!shown) return;
                Element& scope = BeginContainer(id, ElementOptions{}.FocusScope());
                shown = !WasFocusScopeCancelled(scope.ID);
                if (shown)
                {
                    PushFocusScope(scope.ID, { .Mode = mode });
                    Button::Build(S("skip"), SString_Literal(GetArena(), S("Skip")), Button::Options{}.SkipTabOrder());
                    const auto button = Button::Build(item, SString_Literal(GetArena(), S("Item")));
                    if (mode == FocusScopeMode::Independent) ParentTarget = button.Box->ID;
                }
                EndContainer();
            };
            panel(S("parent"), S("first"), FocusScopeMode::Independent, ShowParent);
            panel(S("child"), S("second"), FocusScopeMode::Transient, ShowChild);
            LogicalTarget = GetLogicalFocus().TargetID;
        }
    };

    void Focus_NestedScopes_RestoreOnlySurvivingTargets()
    {
        using App = FocusNestedScopesApp;
        App::ShowTarget = true;
        App::ShowParent = App::ShowChild = false;
        Session* app = OpenFor<App>();
        auto* engine = app->Engine;
        DO(engine, "click origin --wait");
        App::ShowParent = true;
        DO(engine, "step 3");
        DO(engine, "assert first state.keyboardFocus == hot");
        App::ShowChild = true;
        DO(engine, "step 3");
        DO(engine, "assert second state.keyboardFocus == hot");
        CHECK(App::LogicalTarget == App::ParentTarget);
        App::ShowParent = false;
        DO(engine, "step 3");
        DO(engine, "assert second state.keyboardFocus == hot");
        DO(engine, "key escape --wait");
        DO(engine, "assert origin state.keyboardFocus == hot");

        App::ShowParent = true;
        DO(engine, "step 3");
        App::ShowTarget = false;
        DO(engine, "step 3");
        DO(engine, "key escape --wait");
        App::ShowTarget = true;
        DO(engine, "step 3");
        DO(engine, "assert origin state.keyboardFocus == none");
        Close(app);
    }

    struct ScrollRoutingApp
    {
        static void Lines(const SChar* id, u32 count)
        {
            static constexpr const SChar* c_ids[12] = { S("l0"), S("l1"), S("l2"), S("l3"), S("l4"), S("l5"), S("l6"), S("l7"), S("l8"), S("l9"), S("l10"), S("l11") };
            UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(12)).FlexShrink(0));
            for (u32 i = 0; i < count; ++i) UI::Text(c_ids[i], SString_Literal(UI::GetArena(), S("Line of text")));
            UI::EndContainer();
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(20)));
            UI::BeginContainer(S("outer"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(240)).Column().Gap(UI::Sp(10)).Overflow(UI::Overflow::Auto));
            Lines(S("above"), 4);
            UI::BeginContainer(S("inner"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(100)).FlexShrink(0).Column().Overflow(UI::Overflow::Auto));
            Lines(S("inside"), 12);
            UI::EndContainer();
            Lines(S("below"), 12);
            UI::EndContainer();
            UI::BeginContainer(S("wide"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(150)).Column().Overflow(UI::Overflow::Auto));
            UI::BeginContainer(S("sheet"), UI::ElementOptions{}.Width(UI::SizePixels(500)).Height(UI::SizePixels(400)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();
            UI::BeginContainer(S("strip"), UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(150)).Row().Overflow(UI::Overflow::Auto));
            UI::BeginContainer(S("tile"), UI::ElementOptions{}.Width(UI::SizePixels(500)).Height(UI::SizePixels(400)).FlexShrink(0));
            UI::EndContainer();
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Automation_NativeScrollDuringAiming_StopsProbingUntilMomentumEnds()
    {
        struct Probe
        {
            bool Armed = false;
            bool Posted = false;
            u32 FramesAfterInput = 0;
        } probe;
        auto* app = OpenAttachedFor<ScrollRoutingApp>([](void* user) {
            auto& state = *static_cast<Probe*>(user);
            if (state.Posted) ++state.FramesAfterInput;
            else if (state.Armed && UI::GetMousePosition().X < 10)
            {
                EventQueue::Sink(EventQueue::Current()).Scroll({ .Y = 1, .Phase = Input::GesturePhase::Momentum }, 0);
                state.Posted = true;
            }
        }, &probe);
        DO(app->Engine, "scroll outer --by 0,60 --wait");
        probe.Armed = true;
        FAILS(app->Engine, "scroll outer --by 0,10", "interrupted");
        CHECK(probe.FramesAfterInput == 1);
        Host::Step(app->Host, 600000);
        FAILS(app->Engine, "wait --user-idle --timeout-ms 1", "user_active");
        EventQueue::Sink(Host::GetEvents(app->Host)).Scroll({ .Phase = Input::GesturePhase::Ended }, 0);
        DO(app->Engine, "wait --user-idle");
        Close(app);
    }

    struct ScrollContainmentApp
    {
        static void Build()
        {
            using namespace UI;
            BeginContainer(S("parent"), ElementOptions{}.Width(SizePixels(200)).Height(SizePixels(200)).Column().Overflow(Overflow::Auto));
            const auto nested = ElementOptions{}.Width(SizePixels(300)).Height(SizePixels(90)).FlexShrink(0).Column()
                .Overflow(Overflow::Scroll).ScrollChaining(false);
            BeginContainer(S("contained"), nested);
            MakeElement(S("long"), ElementOptions{}.Height(SizePixels(300)).FlexShrink(0));
            EndContainer();
            BeginContainer(S("fitting"), nested);
            MakeElement(S("short"), ElementOptions{}.Height(SizePixels(40)));
            EndContainer();
            MakeElement(S("tail"), ElementOptions{}.Height(SizePixels(100)).FlexShrink(0));
            EndContainer();
        }
    };

    void Scroll_ChainingDisabled_ContainsOnlyOverflowingAxes()
    {
        Session* app = OpenFor<ScrollContainmentApp>();
        auto* engine = app->Engine;
        DO(engine, "assert parent behavior.scrollChaining == true");
        DO(engine, "assert contained behavior.scrollChaining == false");
        DO(engine, "scroll contained --by 0,2000 --wait");
        DO(engine, "assert contained scroll.y == 210");
        DO(engine, "scroll contained --unit line --by 0,1 --wait");
        DO(engine, "assert parent scroll.y == 0");

        DO(engine, "scroll contained --phase began --by 0,60");
        DO(engine, "scroll contained --phase ended --by 0,0");
        DO(engine, "scroll contained --phase momentum --by 0,60");
        DO(engine, "scroll contained --phase ended --by 0,0");
        DO(engine, "assert parent scroll.y == 0");

        DO(engine, "scroll contained --by 20,0 --wait");
        DO(engine, "assert parent scroll.x == 20");
        DO(engine, "scroll fitting --by 0,20 --wait");
        DO(engine, "assert parent scroll.y == 20");
        DO(engine, "scroll contained --by 0,-2000 --wait");
        DO(engine, "assert contained scroll.y == 0");
        DO(engine, "scroll contained --by 0,-20 --wait");
        DO(engine, "assert parent scroll.y == 20");
        Close(app);
    }

    struct ReadOnlyTextScrollApp
    {
        static inline UI::Markdown::State* Plain = nullptr;
        static inline UI::Markdown::State* Linked = nullptr;
        static inline u32 RichLinks = 2;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            RichLinks = 2;
            Plain = UI::Markdown::MakeState();
            Linked = UI::Markdown::MakeState();
            UI::Markdown::SetText(Plain, S("plain"), 5);
            UI::Markdown::SetText(Linked, S("[one](a) [two](b)"), 17);
        }
        static void Shutdown()
        {
            UI::Markdown::ReleaseState(Plain);
            UI::Markdown::ReleaseState(Linked);
        }
        static void Build()
        {
            using namespace UI;
            SArena* frame = GetArena();
            BeginContainer(S("page"), ElementOptions{}.Width(SizePixels(300)).Height(SizePixels(200)).Column().Overflow(Overflow::Auto));
            Text(S("text"), SString_Literal(frame, S("text")), TextOptions{}.Selectable());
            RichText::Build(S("rich"), SString_Literal(frame, S("rich")), nullptr, 0, RichText::Options{}.Selectable());
            const RichText::Span links[] = { { .Start = 0, .Length = 3, .LinkId = 1u }, { .Start = 4, .Length = 3, .LinkId = 2u } };
            RichText::Build(S("rich_links"), SString_Literal(frame, S("one two")), links, RichLinks);
            Markdown::Build(S("markdown"), Plain, Markdown::Options{}.Mode(Markdown::Mode::ReadOnly));
            Markdown::Build(S("markdown_links"), Linked, Markdown::Options{}.Mode(Markdown::Mode::ReadOnly));
            MakeElement(S("rest"), ElementOptions{}.Height(SizePixels(2000)).FlexShrink(0));
            EndContainer();
        }
        static bool AtTop(Automation::Engine* engine)
        {
            return QueryNumber(engine, S("query page --fields scroll"), { S("scroll"), S("y") }) == 0;
        }
    };

    void Scroll_KeysInReadOnlyText_ScrollUnlessTheyMoveBetweenLinks()
    {
        using App = ReadOnlyTextScrollApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        const SChar* ids[] = { S("text"), S("rich"), S("markdown"), S("rich_links"), S("markdown_links") };
        for (u32 i = 0; i < LoopUI::ArrayCount(ids); ++i)
        {
            const bool links = i >= 3;
            SChar line[64];
            SStr_Format(line, S("click %s --offset 60,8"), ids[i]);
            Do(engine, line, __LINE__);
            DO(engine, "key page-down --wait");
            DO(engine, "assert page scroll.y == 175");
            DO(engine, "key --action edit.moveDocumentEnd --wait");
            DO(engine, "assert page scroll.y > 1000");
            DO(engine, "key --action edit.moveDocumentStart --wait");
            DO(engine, "assert page scroll.y == 0");
            DO(engine, "key arrow-down --wait");
            CHECK(App::AtTop(engine) == links);
            DO(engine, "key --action edit.moveDocumentStart --wait");
            DO(engine, "key space --wait");
            CHECK(App::AtTop(engine) == links);
            DO(engine, "key --action edit.moveDocumentStart --wait");
        }
        Close(app);
    }

    void Scroll_ArrowKeysInMarkdown_FollowLinksAsTextChanges()
    {
        using App = ReadOnlyTextScrollApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        const auto arrowScrolls = [&](const SChar* text)
        {
            UI::Markdown::SetText(App::Plain, text, (u32)SStr_Length(text));
            DO(engine, "step 1");
            DO(engine, "key arrow-down --wait");
            const bool scrolled = !App::AtTop(engine);
            DO(engine, "key --action edit.moveDocumentStart --wait");
            return scrolled;
        };
        DO(engine, "step 2");
        DO(engine, "click markdown");
        CHECK(arrowScrolls(S("[one]\n\ntwo")));
        CHECK(!arrowScrolls(S("[one]\n\ntwo\n\n[one]: a")));
        CHECK(arrowScrolls(S("[one]\n\ntwo")));
        CHECK(!arrowScrolls(S("[one]\n\ntwo [three](b)")));
        Close(app);
    }

    void Scroll_ArrowKeysOnTheOnlyLink_ScrollThePage()
    {
        using App = ReadOnlyTextScrollApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        const auto secondArrowScrolls = [&](const SChar* click)
        {
            DO(engine, "step 2");
            Do(engine, click, __LINE__);
            DO(engine, "key arrow-down --wait");
            DO(engine, "key --action edit.moveDocumentStart --wait");
            DO(engine, "key arrow-down --wait");
            const bool scrolled = !App::AtTop(engine);
            DO(engine, "key --action edit.moveDocumentStart --wait");
            return scrolled;
        };
        CHECK(!secondArrowScrolls(S("click rich_links --offset 60,8")));
        CHECK(!secondArrowScrolls(S("click markdown_links --offset 60,8")));
        App::RichLinks = 1;
        UI::Markdown::SetText(App::Linked, S("[one](a)"), 8);
        CHECK(secondArrowScrolls(S("click rich_links --offset 60,8")));
        CHECK(secondArrowScrolls(S("click markdown_links --offset 60,8")));
        Close(app);
    }

    struct ConsumeKeysApp
    {
        static inline u32 Taken[2] = {};

        static void Initialize(SArena*, SArena*, const SChar*) { Taken[0] = Taken[1] = 0; }
        static void Shutdown() {}
        static void Build()
        {
            using namespace UI;
            const ElementOptions box = ElementOptions{}.Width(SizePixels(100)).Height(SizePixels(40)).Clickable();
            BeginContainer(S("page"), ElementOptions{}.Width(SizePixels(300)).Height(SizePixels(200)).Column().Overflow(Overflow::Auto));
            BeginContainer(S("row"), ElementOptions{}.Row().ArrowNav(ArrowNav::Both));
            Count(MakeElement(S("trigger"), ElementOptions(box).KeyboardFocusable()), 0);
            ResultFromElement(&MakeElement(S("next"), ElementOptions(box).KeyboardFocusable()));
            EndContainer();
            Count(MakeElement(S("editor"), ElementOptions(box).KeyboardActivatable()), 1);
            MakeElement(S("rest"), ElementOptions{}.Height(SizePixels(2000)).FlexShrink(0));
            EndContainer();
        }

    private:
        static void Count(UI::Element& element, u32 index)
        {
            UI::ConsumeKeys(UI::ResultFromElement(&element), [&](const UI::KeyboardOp& op) {
                if (op.Kind != UI::KeyboardOpKind::Navigate || !(index ? op.Navigate.DeltaX : op.Navigate.DeltaY)) return false;
                Taken[index]++;
                return true;
            });
        }
    };

    void Focus_ConsumeKeys_LeavesTheRestToFocusAndScrolling()
    {
        using App = ConsumeKeysApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "click trigger");
        DO(engine, "key arrow-down --wait");
        CHECK(App::Taken[0] == 1);
        DO(engine, "assert page scroll.y == 0");
        DO(engine, "key arrow-right --wait");
        CHECK(App::Taken[0] == 1);
        DO(engine, "assert next state.keyboardFocus == hot");
        DO(engine, "key arrow-down --wait");
        DO(engine, "assert next state.keyboardFocus == hot");
        DO(engine, "assert page scroll.y > 0");
        DO(engine, "key --action edit.moveDocumentStart --wait");

        DO(engine, "click editor");
        DO(engine, "key arrow-right --wait");
        CHECK(App::Taken[1] == 1);
        DO(engine, "assert page scroll.y == 0");
        DO(engine, "key arrow-down --wait");
        CHECK(App::Taken[1] == 1);
        DO(engine, "assert page scroll.y > 0");
        Close(app);
    }

    struct FieldScrollApp
    {
        static inline UI::TextInput::State* Line = nullptr;
        static inline UI::TextInput::State* Lines = nullptr;
        static inline UI::NumberField::State* Number = nullptr;
        static inline f64 Value = 50.0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Line = UI::TextInput::MakeState();
            Lines = UI::TextInput::MakeState();
            Number = UI::NumberField::MakeState();
            Value = 50.0;
        }
        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Line);
            UI::TextInput::ReleaseState(Lines);
            UI::NumberField::ReleaseState(Number);
        }
        static void Build()
        {
            using namespace UI;
            BeginContainer(S("page"), ElementOptions{}.Width(SizePixels(300)).Height(SizePixels(400)).Column().Overflow(Overflow::Auto));
            TextInput::Build(S("line"), Line, TextInput::Options{}.FlexShrink(0));
            TextInput::Build(S("lines"), Lines, TextInput::Options{}.Multiline().Height(SizePixels(60)).FlexShrink(0));
            Value = NumberField::Build(S("number"), Number, Value, NumberField::Options{}.PageStep(10).FlexShrink(0)).Value;
            MakeElement(S("rest"), ElementOptions{}.Height(SizePixels(2000)).FlexShrink(0));
            EndContainer();
        }
    };

    void Scroll_PageKeysInFields_ScrollUnlessTheFieldUsesThem()
    {
        using App = FieldScrollApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        DO(engine, "type line one");
        DO(engine, "key space --wait");
        DO(engine, "key arrow-down --wait");
        DO(engine, "key home --wait");
        DO(engine, "assert page scroll.y == 0");
        DO(engine, "key page-down --wait");
        DO(engine, "assert page scroll.y > 0");
        DO(engine, "key page-up --wait");
        DO(engine, "assert page scroll.y == 0");
        DO(engine, "assert line value == \"one \"");

        DO(engine, "click lines --wait");
        DO(engine, "key page-down --wait");
        DO(engine, "assert page scroll.y == 0");

        DO(engine, "click number --wait");
        DO(engine, "key page-down --wait");
        DO(engine, "assert page scroll.y == 0");
        CHECK(App::Value == 40.0);
        Close(app);
    }

    void Scroll_NestedOverflow_RoutesDeltasByAxisAndBoundary()
    {
        using App = ScrollRoutingApp;
        Session* app = OpenFor<App>({ 900, 480 });
        DO(app->Engine, "step 2");
        auto Scroll = [&](const SChar* id, const SChar* axis)
        {
            SChar line[64];
            SStr_Format(line, S("query %s --fields scroll"), id);
            return QueryNumber(app->Engine, line, { S("scroll"), axis });
        };

        DO(app->Engine, "pointer move 100,20");
        DO(app->Engine, "key page-down --wait");
        CHECK(Scroll(S("outer"), S("y")) > 100);
        DO(app->Engine, "key end --wait");
        CHECK(Scroll(S("outer"), S("y")) == QueryNumber(app->Engine, S("query outer --fields scroll"), { S("scroll"), S("overflowHeight") }));
        DO(app->Engine, "key home --wait");
        CHECK(Scroll(S("outer"), S("y")) == 0);

        DO(app->Engine, "scroll inner --by 0,2000 --wait");
        const u64 innerEnd = Scroll(S("inner"), S("y"));
        CHECK(innerEnd > 0 && Scroll(S("outer"), S("y")) == 0);
        DO(app->Engine, "scroll inner --by 0,120 --wait");
        CHECK(Scroll(S("inner"), S("y")) == innerEnd && Scroll(S("outer"), S("y")) > 0);

        CHECK(QueryCount(app->Engine, S("query --type scrollbar --in wide")) == 2);
        SChar horizontalBar[32] = {};
        u32 horizontalBars = 0;
        const Json::Value* bars = Automation::Result(Automation::Run(app->Engine, S("query --type scrollbar --in wide --fields data.horizontal")));
        for (u32 i = 0; bars && Json::IsArray(bars) && i < bars->ArrayValue.Count; ++i)
        {
            const Json::Value* bar = &bars->ArrayValue.Items[i];
            if (!Json::AsBool(Json::Get(Json::Get(bar, S("data")), S("horizontal")))) continue;
            horizontalBars++;
            SStr_Copy(horizontalBar, Json::AsString(Json::Get(bar, S("elementId"))));
        }
        CHECK(horizontalBars == 1);
        SChar drag[96];
        SStr_Format(drag, S("drag --element %s --offset 20,4 --by 60,0 --wait"), horizontalBar);
        Do(app->Engine, drag, __LINE__);
        CHECK(Scroll(S("wide"), S("x")) > 0);

        DO(app->Engine, "scroll strip --by 0,120 --wait");
        CHECK(Scroll(S("strip"), S("y")) > 0 && Scroll(S("strip"), S("x")) == 0);
        Close(app);
    }

    struct ScrollbarDragApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(8)));
            UI::Element& log = UI::BeginContainer(S("log"),
                UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Column().Overflow(UI::Overflow::Scroll).HideScrollbar());
            UI::BeginContainer(S("entries"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().FlexShrink(0));
            for (u32 i = 0; i < 20; i++) UI::Text(UI::KeyedID(S("entry"), i), SString_Literal(UI::GetArena(), S("Entry")));
            UI::EndContainer();
            UI::EndContainer();
            UI::BeginContainer(S("rail"), UI::ElementOptions{}.Width(UI::SizePixels(12)).Height(UI::SizePixels(100)));
            UI::Scrollbar(&log);
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Scrollbar_DragThumb_ScrollsContent()
    {
        Session* app = OpenFor<ScrollbarDragApp>();
        DO(app->Engine, "step 2");
        DO(app->Engine, "drag --type scrollbar --in rail --offset 4,4 --by 0,40 --wait");
        DO(app->Engine, "assert log scroll.y > 0");
        Close(app);
    }

    struct ScrollbarPaddingApp
    {
        static inline u16 Inset = 0;

        static void Build()
        {
            Inset = UI::Sp(UI::ScrollbarOverlayInsetDesign);
            UI::BeginContainer(S("padded"),
                UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(100)).Column().Padding(UI::Padding(20)).Overflow(UI::Overflow::Scroll));
            for (u32 i = 0; i < 20; i++) UI::Text(UI::KeyedID(S("entry"), i), SString_Literal(UI::GetArena(), S("Entry")));
            UI::EndContainer();
        }
    };

    void Scrollbar_PaddedContainer_AlignsToBorder()
    {
        Session* app = OpenFor<ScrollbarPaddingApp>();
        DO(app->Engine, "step 2");
        auto Border = [&](const SChar* selector, const SChar* field) { return QueryBorderDim(app->Engine, selector, field); };
        const SChar* box = S("padded");
        const SChar* bar = S("--type scrollbar --in padded");
        CHECK(Border(bar, S("y")) == Border(box, S("y")));
        CHECK(Border(bar, S("height")) == Border(box, S("height")));
        CHECK(Border(bar, S("x")) + Border(bar, S("width")) + ScrollbarPaddingApp::Inset == Border(box, S("x")) + Border(box, S("width")));
        Close(app);
    }
}
