#include "tests/ui/interaction_app.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    void TextInput_CopyPaste_PreservesQuotedText()
    {
        Session* app = Open<0>();
        const auto& inactive = FAILS(app->Engine, "type text", "not_text_target");
        CHECK(ErrorDetail(inactive, S("keyboardFocus")));
        CHECK(Contains(Json::AsString(ErrorDetail(inactive, S("message"))), S("Primary+a")));
        DO(app->Engine, "type name \"Hello, World!\" --wait");
        DO(app->Engine, "assert name value == \"Hello, World!\"");
        DO(app->Engine, "key Primary+a --wait");
        const auto* input = SingleResult(DO(app->Engine, "query name --interactive --depth 0"));
        CHECK(IsText(Json::Get(input, S("keyboardFocus")), S("active")));
        CHECK(Json::AsUInt(Json::Get(input, S("selectionStart")), UINT32_MAX) == 0);
        CHECK(Json::AsUInt(Json::Get(input, S("selectionEnd"))) == 13);
        CHECK(!Json::Get(input, S("path")));
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click copy --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert copy value == \"Hello, World!\"");
        FAILS(app->Engine, "type increment text", "not_text_target");
        Close(app);
    }

    void TextInput_QueuedKeys_PreservesEventOrder()
    {
        Session* app = Open<0>();
        DO(app->Engine, "type name abc");
        DO(app->Engine, "step 1");
        EventQueue::Queue* queue = Host::GetEvents(app->Host);
        for (u32 i = 0; i < 3; i++) EventQueue::Sink(queue).Key(Input::Keys::ArrowLeft, Input::KeyPhase::Press, 0);
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert name caret == 0");

        DO(app->Engine, "key end --wait");
        EventQueue::Sink(queue).Text(u'x');
        EventQueue::Sink(queue).Key(Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Text(u'y');
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert name value == abcy");

        for (u32 i = 0; i < 2; i++) EventQueue::Sink(queue).Key(Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert name value == ab");
        DO(app->Engine, "assert name state.keyboardFocus == active");

        EventQueue::Sink(queue).Key(Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Key(Input::Keys::Backspace, Input::KeyPhase::Press, 0);
        for (u32 i = 0; i < 300; ++i) EventQueue::Sink(queue).Key(Input::Keys::Character(u'z'), Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Text(u'q');
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert name value == q");
        EventQueue::Sink(queue).Text(0x1f600);
        EventQueue::Sink(queue).Key(Input::Keys::ArrowLeft, Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Text(u'x');
        EventQueue::Sink(queue).Key(Input::Keys::Delete, Input::KeyPhase::Press, 0);
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert name value == qx");
        DO(app->Engine, "key backspace --wait");
        CHECK(Input::IsTextKey(Input::Keys::Space, Input::Modifier::Shift));
        CHECK(!Input::IsTextKey(Input::Keys::Space, Input::Modifier::Control));
        CHECK(!Input::IsTextKey(Input::Key::FromCode(Input::KeyCode::NumpadEnter), 0));
        DO(app->Engine, "key numpad-7 --wait");
        DO(app->Engine, "key numpad-equals --wait");
        DO(app->Engine, "assert name value == q7=");

        DO(app->Engine, "step 130");
        EventQueue::Sink(queue).Text(u'h');
        EventQueue::Sink(queue).Key(Input::Keys::Space, Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Text(u' ');
        EventQueue::Sink(queue).Text(u'i');
        DO(app->Engine, "step 1");
        DO(app->Engine, "assert name value == \"q7=h i\"");
        DO(app->Engine, "key --action edit.undo --wait");
        DO(app->Engine, "assert name value == q7=");

        EventQueue::Sink(queue).Text(u'a');
        EventQueue::Sink(queue).Text(u'b');
        EventQueue::Sink(queue).Key(Input::Keys::Tab, Input::KeyPhase::Press, 0);
        EventQueue::Sink(queue).Text(u'c');
        DO(app->Engine, "wait");
        DO(app->Engine, "assert name value == q7=ab");
        DO(app->Engine, "assert copy value == c");
        Close(app);
    }

    void TextInput_SpaceBursts_KeepFrameStorageBounded()
    {
        Session* app = Open<0>();
        DO(app->Engine, "type name a");
        auto* queue = Host::GetEvents(app->Host);
        auto burst = [&](u32 count)
        {
            for (u32 i = 0; i < count; ++i)
            {
                EventQueue::Sink(queue).Key(Input::Keys::Space, Input::KeyPhase::Press, 0);
                EventQueue::Sink(queue).Text(u' ');
            }
            DO(app->Engine, "step 1");
            return UI::GetArena()->Used;
        };
        const size_t small = burst(1024);
        const size_t large = burst(2048);
        CHECK(large < 3 * small);
        Close(app);
    }

    struct TextInputPasswordApp
    {
        static inline UI::TextInput::State* Secret = nullptr;
        static inline UI::TextInput::State* Plain = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Secret = UI::TextInput::MakeState(64);
            Plain = UI::TextInput::MakeState(64);
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Secret);
            UI::TextInput::ReleaseState(Plain);
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            UI::TextInput::Build(S("secret"), Secret, UI::TextInput::Options{}.Password().Revealable().Width(UI::SizePixels(240)));
            UI::TextInput::Build(S("plain"), Plain, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
            UI::EndContainer();
        }
    };

    void TextInput_PasswordMask_PreventsClipboardAndQueryDisclosure()
    {
        Session* app = OpenFor<TextInputPasswordApp>();
        UI::TextInput::State* secret = TextInputPasswordApp::Secret;

        DO(app->Engine, "type secret \"hunter2 x\" --wait");
        DO(app->Engine, "assert secret value == \"\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\"");
        DO(app->Engine, "assert secret masked == true");
        if (const Json::Value* tree = Automation::Result(DO(app->Engine, "query")))
        {
            const SArenaTemp arena = SArena_BeginScratch();
            CHECK(!Contains(Json::Serialize(arena.Arena, *tree, false), S("hunter2")));
            SArena_EndScratch(arena);
        }
        DO(app->Engine, "key Primary+arrow-left --wait");
        DO(app->Engine, "assert secret caret == 0");
        DO(app->Engine, "key Primary+arrow-right --wait");
        DO(app->Engine, "assert secret caret == 9");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "key Primary+x --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::Text(secret)), S("hunter2 x")));
        DO(app->Engine, "click plain --wait");
        DO(app->Engine, "key Primary+v --wait");
        DO(app->Engine, "assert plain value == \"\"");
        DO(app->Engine, "type plain pasted --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+c --wait");
        DO(app->Engine, "click secret --wait");
        DO(app->Engine, "key Primary+a --wait");
        DO(app->Engine, "key Primary+v --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::Text(secret)), S("pasted")));
        DO(app->Engine, "click __text_input_trailing_button --wait");
        DO(app->Engine, "assert secret value == pasted");
        Close(app);
    }

    struct TextInputMutationApp
    {
        static inline UI::TextInput::State* Field = nullptr;
        static inline UI::TextInput::State* Secret = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Field = UI::TextInput::MakeState();
            Secret = UI::TextInput::MakeState();
            UI::TextInput::SetText(Field, S("initial"), 7);
            UI::TextInput::SetText(Secret, S("secret"), 6);
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Field);
            UI::TextInput::ReleaseState(Secret);
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8));
            UI::TextInput::Begin(S("field"), Field, UI::TextInput::Options{}.Width(UI::SizePixels(200)));
            if (UI::Button::Build(S("clear_field"), SString_Literal(UI::GetArena(), S("Clear"))).Activated()) UI::TextInput::Clear(Field);
            UI::TextInput::End(Field);
            UI::TextInput::Begin(S("secret"), Secret, UI::TextInput::Options{}.Password().Width(UI::SizePixels(200)));
            if (UI::Button::Build(S("replace_secret"), SString_Literal(UI::GetArena(), S("Replace"))).Activated()) UI::TextInput::SetText(Secret, S("ab"), 2);
            UI::TextInput::End(Secret);
            UI::EndContainer();
        }
    };

    void TextInput_MutationBetweenBeginAndEnd_UpdatesPlainAndMaskedValues()
    {
        Session* app = OpenFor<TextInputMutationApp>();
        DO(app->Engine, "assert field value == initial");
        DO(app->Engine, "assert secret value == \"\u2022\u2022\u2022\u2022\u2022\u2022\"");
        DO(app->Engine, "click clear_field --wait");
        DO(app->Engine, "assert field value == \"\"");
        DO(app->Engine, "click replace_secret --wait");
        DO(app->Engine, "assert secret value == \"\u2022\u2022\"");
        Close(app);
    }

    struct TextInputMultilineApp
    {
        static inline UI::TextInput::State* Notes = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Notes = UI::TextInput::MakeState();
            const SChar* text = S("one\ntwo\nthree\nfour\nfive\nsix\nseven\neight\nnine\nten");
            UI::TextInput::SetText(Notes, text, (u32)SStr_Length(text));
        }
        static void Shutdown() { UI::TextInput::ReleaseState(Notes); }
        static void Build() { UI::TextInput::Build(S("notes"), Notes, UI::TextInput::Options{}.Multiline().MaxLines(3).Width(UI::SizePixels(200))); }
    };

    void TextInput_MultilineScroll_ClampsToDocumentBounds()
    {
        Session* app = OpenFor<TextInputMultilineApp>({ 640, 400 }, true);
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait");
        const SChar* scroll = S("query __text_input_scrollbar --fields data.scrollPixels,data.contentExtent,data.viewportExtent");
        CHECK(QueryNumber(engine, scroll, { S("data"), S("scrollPixels") }) == 0);

        DO(engine, "scroll notes --by 0,40 --wait");
        DO(engine, "step 5");
        const u64 wheeled = QueryNumber(engine, scroll, { S("data"), S("scrollPixels") });
        CHECK(wheeled > 0 && wheeled != UINT64_MAX);

        DO(engine, "click notes");
        DO(engine, "key --action edit.moveDocumentEnd --wait");
        const u64 content = QueryNumber(engine, scroll, { S("data"), S("contentExtent") });
        const u64 viewport = QueryNumber(engine, scroll, { S("data"), S("viewportExtent") });
        CHECK(QueryNumber(engine, scroll, { S("data"), S("scrollPixels") }) == content - viewport);

        DO(engine, "key --action edit.moveDocumentStart --wait");
        CHECK(QueryNumber(engine, scroll, { S("data"), S("scrollPixels") }) == 0);
        Close(app);
    }

    void TextInput_ScaleChange_KeepsCaretColumn()
    {
        Session* app = OpenFor<TextInputMultilineApp>();
        UI::TextInput::SetText(TextInputMultilineApp::Notes, S("aaaaaaaa\na\naaaaaaaa"), 19);
        DO(app->Engine, "click notes");
        DO(app->Engine, "key --action edit.moveDocumentStart --wait");
        for (u32 i = 0; i < 4; ++i) DO(app->Engine, "key arrow-right");
        DO(app->Engine, "key arrow-down --wait");
        DO(app->Engine, "prefer scale 2 --wait");
        DO(app->Engine, "key arrow-down --wait");
        DO(app->Engine, "type X --wait");
        DO(app->Engine, "assert notes value == \"aaaaaaaa\\na\\naaaaXaaaa\"");
        Close(app);
    }
}
