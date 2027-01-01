#include "tests/test_common.h"
#include "harness/common.h"
#include "harness/crash.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/spool.h"
#include "loopui/host/host_internal.h"
#include "loopui/host/settings.h"
#include "loopui/runtime/tasks.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/composites/collections/grid_view.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/controls/alert.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/input/actions.h"
#include <thread>

namespace
{
    using namespace Harness;
    using LoopTest::Expect;

    S_NOINLINE void Checked(int value) { S_FAIL_IF(value != 7, S("The value must be seven")); }

    S_NOINLINE void CheckedBare(u32 count) { S_FAIL_IF(count == 0); }

    S_NOINLINE void WriteThroughNull()
    {
        int* volatile nowhere = nullptr;
        *nowhere = 1;
    }

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Winfinite-recursion"
    S_NOINLINE int Recurse(int depth)
    {
        volatile char room[4096];
        room[0] = (char)depth;
        return Recurse(depth + 1) + room[0];
    }
#pragma clang diagnostic pop

    S_NOINLINE void Noted()
    {
        const SChar* words[] = { S("click"), S("increment") };
        Crash::NoteCommand(words, 2);
        Crash::NoteFrame(SCurrentThreadId(), 12);
        Crash::NotePhase(Crash::Phase::Build);
        Crash::NoteElement(S("increment"), S("actions"));
        S_FAIL(S("Failed while building"));
    }

#if defined(_DEBUG)
    S_NOINLINE void FormatNarrowAsWide()
    {
        SChar buffer[32];
        const char* utf8 = "hello";
        SStr_Format(buffer, S("[%s]"), utf8);
    }
#endif

    S_NOINLINE void AllocateWrapped()
    {
        SArena* arena = SArena_Create({});
        volatile i32 count = -1;
        SArena_AllocRaw(arena, (size_t)count * sizeof(u32), alignof(u32));
        SArena_Release(arena);
    }

    S_NOINLINE void PushTooMany()
    {
        SArena* arena = SArena_Create({ .Name = "counted" });
        volatile size_t count = SIZE_MAX / 2;
        SArena_PushArray<u64>(arena, count);
    }

#if defined(_DEBUG)
    S_NOINLINE void ReleaseTwice()
    {
        SArena* arena = SArena_Create({ .Name = "twice" });
        SArena_Release(arena);
        SArena_Release(arena);
    }
#endif

    S_NOINLINE void BuildMissingItem()
    {
        const UI::SegmentedButton::Item items[2] = {};
        UI::SegmentedButton::Begin(S("segments"), items, 2, 0);
        UI::SegmentedButton::BuildItem(0);
        UI::SegmentedButton::End();
    }

    S_NOINLINE void BuildMisorderedField()
    {
        UI::FormField::Begin(S("field"));
        UI::FormField::BeginMessage();
        UI::FormField::EndMessage();
        UI::FormField::BeginMessage();
    }

    S_NOINLINE void BuildMisplacedAlertBody()
    {
        UI::Alert::Begin(S("alert"));
        UI::BeginContainer(S("other"));
        UI::Alert::EndBody();
    }

    S_NOINLINE void BuildUnclosedGridItem()
    {
        auto* grid = UI::GridView::MakeState();
        UI::GridView::Begin(S("grid"), grid, { .ItemCount = 1, .ItemHeight = UI::SizePixels(64) });
        UI::GridView::BeginItem(grid, 0);
        UI::GridView::End(grid);
    }

    u64 ChatKeyAt(i64 row, void*) { return (u64)row + 1; }

    S_NOINLINE void BuildUnclosedChatRow()
    {
        auto* chat = UI::ChatView::MakeState();
        UI::ChatView::Begin(S("chat"), chat, { .Count = 1, .KeyAt = ChatKeyAt });
        i64 row = 0;
        if (UI::ChatView::NextRow(chat, &row)) UI::ChatView::BeginRow(chat, row);
        UI::ChatView::End(chat);
    }

    S_NOINLINE void BuildUnrequestedChatRow()
    {
        auto* chat = UI::ChatView::MakeState();
        UI::ChatView::Begin(S("chat"), chat, { .Count = 1, .KeyAt = ChatKeyAt });
        UI::ChatView::BeginRow(chat, 0);
    }

    S_NOINLINE void BuildSkippedTag()
    {
        UI::TagInput::State* tags = UI::TagInput::MakeState(4, 8);
        UI::TagInput::Add(tags, S("a"), 1);
        UI::TagInput::Add(tags, S("b"), 1);
        UI::TagInput::Begin(S("tags"), tags);
        UI::TagInput::BuildItem(tags, 1);
    }

    S_NOINLINE void BuildTagWithoutState()
    {
        UI::TagInput::BuildItem(nullptr, 0);
    }

    S_NOINLINE void BuildMisorderedAffixes()
    {
        UI::TextInput::State* field = UI::TextInput::MakeState();
        UI::TextInput::Begin(S("field"), field);
        UI::TextInput::BeginTrailing(field);
        UI::TextInput::EndTrailing(field);
        UI::TextInput::BeginLeading(field);
    }

    S_NOINLINE void BuildUnclosedModal()
    {
        UI::Modal::Begin(S("closed"), UI::Modal::MakeState());
    }

    S_NOINLINE void BuildMisnestedModals()
    {
        auto* outer = UI::Modal::MakeState();
        UI::Modal::Begin(S("outer"), outer);
        UI::Modal::Begin(S("inner"), UI::Modal::MakeState());
        UI::Modal::End(outer);
    }

    S_NOINLINE void BuildDuplicateModals()
    {
        UI::BeginContainer(S("page"));
        for (u32 i = 0; i < 2; ++i)
        {
            auto* modal = UI::Modal::MakeState();
            UI::Modal::Open(modal);
            UI::Modal::Begin(S("confirm"), modal);
            UI::Modal::End(modal);
        }
        UI::EndContainer();
    }

    S_NOINLINE void BuildMisnestedTabs()
    {
        auto* outer = UI::Tabs::MakeState();
        UI::Tabs::Begin(S("outer"), outer);
        UI::Tabs::Begin(S("inner"), UI::Tabs::MakeState());
        UI::Tabs::End(outer);
    }

    S_NOINLINE void BuildMisnestedTabContent()
    {
        auto* state = UI::Tabs::MakeState();
        UI::Tabs::Begin(S("tabs"), state);
        UI::Tabs::BeginContent(state, S("page"));
        UI::BeginContainer(S("child"));
        UI::Tabs::EndContent(state);
    }

    S_NOINLINE void BuildOuterBarInInnerTabs()
    {
        auto* outer = UI::Tabs::MakeState();
        UI::Tabs::Begin(S("outer"), outer);
        UI::Tabs::Begin(S("inner"), UI::Tabs::MakeState());
        UI::BeginContainer(S("row"));
        UI::Tabs::BeginBar(outer, nullptr, 0, -1);
    }

    S_NOINLINE void BuildBarInTabContent()
    {
        auto* state = UI::Tabs::MakeState();
        UI::Tabs::Begin(S("tabs"), state);
        UI::Tabs::BeginContent(state, S("page"));
        UI::Tabs::BeginBar(state, nullptr, 0, -1);
    }

    S_NOINLINE void BuildExtraEnd()
    {
        UI::BeginContainer(S("page"));
        UI::EndContainer();
        UI::EndContainer();
    }

    S_NOINLINE void BuildMissingEnd()
    {
        UI::BeginContainer(S("page"));
        UI::BeginContainer(S("actions"));
        UI::EndContainer();
    }

#if defined(_DEBUG)
    S_NOINLINE void LayOutElsewhere()
    {
        UI::TextCore::State* state = UI::TextCore::MakeState();
        UI::TextCore::SetText(state, S("elsewhere"), 9);
        const SArenaTemp scratch = SArena_BeginScratch();
        UI::TextCore::ResolveLayout(state, scratch.Arena, 0.0f, { nullptr, 14 });
        SArena_EndScratch(scratch);
        UI::TextCore::ReleaseState(state);
    }
#endif

    S_NOINLINE void BuildStale()
    {
        static SString kept = {};
        if (!kept.Data) kept = SString_Literal(UI::GetArena(), S("kept"));
        UI::Text(S("kept"), kept);
    }

    S_NOINLINE void TouchDecommittedPoolSlot()
    {
        SPool* pool = SPool_Create({ .Name = "test pool", .SlotSize = 4096, .SlotAlignment = 8 });
        void* firstSlab[16] = {};
        for (u32 i = 0; i < 16; ++i) firstSlab[i] = SPool_Alloc(pool);
        void* secondSlab = SPool_Alloc(pool);
        for (u32 i = 0; i < 16; ++i) SPool_Free(pool, firstSlab[i]);
        SPool_Free(pool, secondSlab);
        *(volatile u8*)secondSlab = 1;
    }

    Host::Instance* OpenHost(const SChar* directory, Host::Config& config)
    {
        Host::InitializeProcess({ S("LoopUICrashTests"), nullptr, directory, true });
        config.AppName = S("LoopUICrashTests");
        return Host::CreateOffscreen({ .App = &config });
    }

    S_NOINLINE int DieLeakedState(const SChar* directory)
    {
        Host::Config config = { .Initialize = [](SArena*, SArena*, const SChar*) { (void)UI::TextInput::MakeState(); }, .Build = [] {} };
        auto* host = OpenHost(directory, config);
        Host::Step(host, 16667);
        Host::Destroy(host);
        return 0;
    }

#if defined(_DEBUG)
    S_NOINLINE void BuildThenTextElsewhere()
    {
        UI::Text(S("here"), SString_Literal(UI::GetArena(), S("here")));
        if (UI::GetCurrentFrame() >= 2) std::thread(LayOutElsewhere).join();
    }
#endif

    S_NOINLINE void RegisterConflicting(SArena*, SArena*, const SChar*)
    {
        const Input::KeyChord chord = Input::PrimaryChord(Input::Keys::Character(u'k'));
        UI::Input::RegisterAction(S("crash.first"), UI::Input::ActionOptions{}.Label(S("First")).Default(chord));
        UI::Input::RegisterAction(S("crash.second"), UI::Input::ActionOptions{}.Label(S("Second")).Default(chord));
    }

    S_NOINLINE void RegisterConflictingBuiltin(SArena*, SArena*, const SChar*)
    {
        UI::Input::RegisterAction(S("crash.close"), UI::Input::ActionOptions{}.Label(S("Close")).Default(Input::PrimaryChord(Input::Keys::Character(u'w'))));
    }

    S_NOINLINE void ClearLockedBuiltin(SArena*, SArena*, const SChar*)
    {
        UI::Input::ClearDefaultBindings(UI::Input::Builtins::Copy);
    }

    void GuardFrameMemory(SArena*, SArena* frameArena, const SChar*)
    {
        if (!frameArena->GuardBase) SArena_GuardResets(frameArena, Host::Internal::c_frameMemory);
    }

    template <void (*build)()>
    int DieBuilding(const SChar* directory)
    {
        Host::Config config = { .Initialize = GuardFrameMemory, .Build = build };
        auto* host = OpenHost(directory, config);
        for (int frame = 0; frame < 3; ++frame) Host::Step(host, 16667);
        return 0;
    }

    template <void (*initialize)(SArena*, SArena*, const SChar*)>
    int DieInitializing(const SChar* directory)
    {
        Host::Config config = { .Initialize = initialize, .Build = [] {} };
        OpenHost(directory, config);
        return 0;
    }

    template <auto trigger>
    int DieFromWorker(const SChar* directory)
    {
        Host::Config config = {};
        config.AppName = S("LoopUICrashTests");
        config.AppDataDirectory = directory;
        config.Initialize = [](SArena*, SArena*, const SChar*)
        {
            std::thread(trigger).join();
            Host::RequestShutdown();
        };
        return Host::RunHeadless(config);
    }

    template <auto trigger>
    int Die(const SChar* directory)
    {
        Host::InitializeProcess({ S("LoopUICrashTests"), nullptr, directory, false });
        trigger();
        return 0;
    }

    struct Expected
    {
        const char* Name;
        const char* How;
        int (*Trigger)(const SChar* directory);
        const SChar* Kind;
        const SChar* Message = nullptr;
        const SChar* MessageHas = nullptr;
        const SChar* Expression = nullptr;
        const SChar* Detail = nullptr;
        const SChar* MemoryHas = nullptr;
        const SChar* Thread = S("other");
        const SChar* Function = nullptr;
        bool CheckNotes = false;
    };

    constexpr Expected c_cases[] = {
        { .Name = "Check_ConditionFails_ReportsMessageAndExpression", .How = "check", .Trigger = Die<[] { Checked(3); }>,
            .Kind = S("fail"), .Message = S("The value must be seven"), .Expression = S("value != 7"), .Function = S("Checked") },
        { .Name = "Check_NoMessage_ReportsExpression", .How = "bare", .Trigger = Die<[] { CheckedBare(0); }>,
            .Kind = S("fail"), .Expression = S("count == 0"), .Function = S("CheckedBare") },
        { .Name = "Crash_NullWrite_ReportsFaultAddress", .How = "null", .Trigger = Die<WriteThroughNull>,
            .Kind = S("access_violation"), .Detail = S("write of 0x0"), .Function = S("WriteThroughNull") },
        { .Name = "Crash_WorkerFault_ReportsFailingThread", .How = "worker", .Trigger = Die<[] { std::thread(WriteThroughNull).join(); }>,
            .Kind = S("access_violation"), .Detail = S("write of 0x0"), .Function = S("WriteThroughNull") },
        { .Name = "Tasks_WorkerSubmission_RequiresFrameThread", .How = "task_thread",
            .Trigger = DieFromWorker<[] { Tasks::Submit(nullptr, nullptr, nullptr); }>,
            .Kind = S("fail"), .MessageHas = S("Tasks are submitted from a context's frame thread") },
        { .Name = "Http_WorkerSubmission_RequiresFrameThread", .How = "http_thread",
            .Trigger = DieFromWorker<[] { Http::Start({ .Url = S("http://127.0.0.1/") }); }>,
            .Kind = S("fail"), .MessageHas = S("Requests are started from a context's frame thread") },
        { .Name = "Host_WorkerAppData_RequiresFrameThread", .How = "host_thread",
            .Trigger = DieFromWorker<[] { Host::GetAppData(); }>,
            .Kind = S("fail"), .MessageHas = S("No host context is current") },
        { .Name = "Settings_WorkerSave_RequiresFrameThread", .How = "settings_thread",
            .Trigger = DieFromWorker<Host::Settings::Save>,
            .Kind = S("fail"), .MessageHas = S("Settings require a context's frame thread") },
        { .Name = "Crash_StackOverflow_NamesRecursiveFunction", .How = "overflow", .Trigger = Die<[] { Recurse(0); }>,
            .Kind = S("stack_overflow"), .Function = S("Recurse") },
        { .Name = "Crash_BuildFailure_ReportsFrameAndLastCommand", .How = "notes", .Trigger = Die<Noted>,
            .Kind = S("fail"), .Message = S("Failed while building"), .Thread = S("ui"), .Function = S("Noted"), .CheckNotes = true },
#if defined(_DEBUG)
        { .Name = "Format_NarrowString_ReportsCorrectSpecifier", .How = "format", .Trigger = Die<FormatNarrowAsWide>,
            .Kind = S("fail"), .MessageHas = S("SStr_Format argument 1 is a const char*, but its conversion %s takes a const SChar*. Use %hs"),
            .Function = S("FormatNarrowAsWide") },
#endif
        { .Name = "Arena_WrappedAllocation_ReportsByteCount", .How = "arena", .Trigger = Die<AllocateWrapped>,
            .Kind = S("fail"), .MessageHas = S("An arena ran out of space: 18446744073709551612 bytes were asked for"),
            .Function = S("AllocateWrapped") },
        { .Name = "Arena_ArrayTooLarge_ReportsItemCount", .How = "push_count", .Trigger = Die<PushTooMany>,
            .Kind = S("fail"), .MessageHas = S("Arena 'counted' was asked for 9223372036854775807 items of 8 bytes"),
            .Function = S("PushTooMany") },
#if defined(_DEBUG)
        { .Name = "Arena_DoubleRelease_RejectsDeadArena", .How = "release_twice", .Trigger = Die<ReleaseTwice>,
            .Kind = S("fail"), .MessageHas = S("SArena_Release was given an arena that isn't live"),
            .Function = S("ReleaseTwice") },
        { .Name = "Text_LayoutOnSecondThread_ReportsThreadViolation", .How = "text_thread", .Trigger = DieBuilding<BuildThenTextElsewhere>,
            .Kind = S("fail"), .MessageHas = S("Text was used from a second thread"), .Function = S("LayOutElsewhere") },
#endif
        { .Name = "SegmentedButton_IncompleteBuild_ReportsMissingItem", .How = "missing_item", .Trigger = DieBuilding<BuildMissingItem>,
            .Kind = S("fail"), .MessageHas = S("Missing items before End"), .Thread = S("ui") },
        { .Name = "FormField_RepeatedMessage_ReportsOrderingRule", .How = "misordered_field", .Trigger = DieBuilding<BuildMisorderedField>,
            .Kind = S("fail"), .MessageHas = S("FormField: open the message after the control, once"), .Thread = S("ui") },
        { .Name = "Alert_MisplacedEndBody_NamesBody", .How = "misplaced_alert_body", .Trigger = DieBuilding<BuildMisplacedAlertBody>,
            .Kind = S("fail"), .MessageHas = S("__body"), .Thread = S("ui") },
        { .Name = "GridView_UnclosedItem_ReportsMissingEndItem", .How = "unclosed_grid_item", .Trigger = DieBuilding<BuildUnclosedGridItem>,
            .Kind = S("fail"), .MessageHas = S("missing EndItem"), .Thread = S("ui") },
        { .Name = "ChatView_UnclosedRow_ReportsMissingEndRow", .How = "unclosed_chat_row", .Trigger = DieBuilding<BuildUnclosedChatRow>,
            .Kind = S("fail"), .MessageHas = S("ChatView: missing EndRow"), .Thread = S("ui") },
        { .Name = "ChatView_RowWithoutNextRow_ReportsIteration", .How = "unrequested_chat_row", .Trigger = DieBuilding<BuildUnrequestedChatRow>,
            .Kind = S("fail"), .MessageHas = S("BeginRow takes the row from NextRow"), .Thread = S("ui") },
        { .Name = "TagInput_SkippedItem_ReportsRequiredOrder", .How = "skipped_tag", .Trigger = DieBuilding<BuildSkippedTag>,
            .Kind = S("fail"), .MessageHas = S("emit each tag once in order"), .Thread = S("ui") },
        { .Name = "TagInput_ItemWithoutState_ReportsMissingBegin", .How = "tag_without_state", .Trigger = DieBuilding<BuildTagWithoutState>,
            .Kind = S("fail"), .MessageHas = S("TagInput: BeginItem outside Begin/End"), .Thread = S("ui") },
        { .Name = "TextInput_ReversedAffixes_ReportsRequiredOrder", .How = "misordered_affixes", .Trigger = DieBuilding<BuildMisorderedAffixes>,
            .Kind = S("fail"), .MessageHas = S("open leading then trailing"), .Thread = S("ui") },
        { .Name = "Modal_MissingEnd_ReportsOpenOverlay", .How = "unclosed_modal", .Trigger = DieBuilding<BuildUnclosedModal>,
            .Kind = S("fail"), .MessageHas = S("An overlay is still open"), .Thread = S("ui") },
        { .Name = "Modal_OuterClosedFirst_ReportsOutOfOrderEnd", .How = "misnested_modals", .Trigger = DieBuilding<BuildMisnestedModals>,
            .Kind = S("fail"), .MessageHas = S("out-of-order End"), .Thread = S("ui") },
        { .Name = "Modal_DuplicateIDUnderSameParent_ReportsReuse", .How = "duplicate_modals", .Trigger = DieBuilding<BuildDuplicateModals>,
            .Kind = S("fail"), .MessageHas = S("element id 'confirm:0' was used twice in one frame"), .Thread = S("ui") },
        { .Name = "Tabs_OuterClosedFirst_ReportsOutOfOrderEnd", .How = "misnested_tabs", .Trigger = DieBuilding<BuildMisnestedTabs>,
            .Kind = S("fail"), .MessageHas = S("Tabs: out-of-order End"), .Thread = S("ui") },
        { .Name = "Tabs_UnclosedContentChild_ReportsInvalidEndContent", .How = "misnested_tab_content", .Trigger = DieBuilding<BuildMisnestedTabContent>,
            .Kind = S("fail"), .MessageHas = S("Tabs: unclosed or out-of-order content"), .Thread = S("ui") },
        { .Name = "Tabs_OuterBarInInnerGroup_RejectsWrongOwner", .How = "outer_tab_bar", .Trigger = DieBuilding<BuildOuterBarInInnerTabs>,
            .Kind = S("fail"), .MessageHas = S("Tabs: BeginBar requires an open tab group"), .Thread = S("ui") },
        { .Name = "Tabs_BarInsideOpenContent_RejectsOverlappingScopes", .How = "bar_in_content", .Trigger = DieBuilding<BuildBarInTabContent>,
            .Kind = S("fail"), .MessageHas = S("Tabs: BeginBar requires an open tab group"), .Thread = S("ui") },
        { .Name = "Container_ExtraEnd_ReportsMissingBegin", .How = "extra_end", .Trigger = DieBuilding<BuildExtraEnd>,
            .Kind = S("fail"), .MessageHas = S("An End call has no matching Begin"), .Thread = S("ui"), .Function = S("BuildExtraEnd") },
        { .Name = "FrameMemory_AccessAfterReset_IdentifiesStaleAllocation", .How = "stale_frame", .Trigger = DieBuilding<BuildStale>,
            .Kind = S("access_violation"), .MemoryHas = S("frame memory that has been reset"), .Thread = S("ui"), .Function = S("BuildStale") },
        { .Name = "Pool_DecommittedSlotAccess_ReportsPoolName", .How = "stale_pool", .Trigger = Die<TouchDecommittedPoolSlot>,
            .Kind = S("access_violation"), .MemoryHas = S("test pool"), .Function = S("TouchDecommittedPoolSlot") },
        { .Name = "Host_ShutdownWithLiveState_ReportsComponentLeak", .How = "leaked_state", .Trigger = DieLeakedState,
            .Kind = S("fail"), .MessageHas = S("Unreleased UI component state detected at shutdown"), .Thread = S("ui"),
            .Function = S("DieLeakedState") },
        { .Name = "Container_MissingEnd_NamesOpenElement", .How = "missing_end", .Trigger = DieBuilding<BuildMissingEnd>,
            .Kind = S("fail"), .MessageHas = S("App::Build ended with 1 element still open: 'page'."), .Thread = S("ui") },
        { .Name = "Shortcut_DuplicateDefault_NamesBothActions", .How = "shortcut", .Trigger = DieInitializing<RegisterConflicting>,
            .Kind = S("fail"),
            .MessageHas = S("RegisterAction 'crash.second': its default shortcut conflicts: primary+k is already bound to 'crash.first'"),
            .Thread = S("ui"), .Function = S("RegisterConflicting") },
        { .Name = "Shortcut_BuiltinConflict_SuggestsReuse", .How = "shortcut_builtin", .Trigger = DieInitializing<RegisterConflictingBuiltin>,
            .Kind = S("fail"),
            .MessageHas = S("RegisterAction 'crash.close': its default shortcut conflicts: primary+w is already bound to built-in 'tabs.close' (reuse via UI::Input::Use(UI::Input::Builtins::...) or call UI::Input::ClearDefaultBindings(...) first)"),
            .Thread = S("ui"), .Function = S("RegisterConflictingBuiltin") },
        { .Name = "Shortcut_ClearLockedDefault_RejectsChange", .How = "shortcut_locked", .Trigger = DieInitializing<ClearLockedBuiltin>,
            .Kind = S("fail"),
            .MessageHas = S("ClearDefaultBindings 'edit.copy': locked action defaults cannot be cleared"),
            .Thread = S("ui"), .Function = S("ClearLockedBuiltin") },
    };

    SArena* g_arena = nullptr;

    const SChar* Member(const Json::Value& crash, const SChar* name)
    {
        const auto* value = Json::Get(&crash, name);
        return String(value) ? Json::AsString(value) : nullptr;
    }

    void ExpectMember(const Json::Value& crash, const SChar* name, const SChar* expected, const char* what)
    {
        const SChar* actual = Member(crash, name);
        Expect(expected ? Is(actual, expected) : !actual, what);
    }

    void Run(const Expected& expected, const SChar* self, const CrashSources& sources)
    {
        LoopTest::TempDir dir(S("crash"));
        SChar output[FileSystem::MaxPathLength], report[FileSystem::MaxPathLength];
        const bool ready = dir.Ready && dir.Join(S("output.txt"), output, FileSystem::MaxPathLength)
            && dir.Join(S("loopuicrashtests.crash.json"), report, FileSystem::MaxPathLength);
        if (!Expect(ready, "create crash report paths")) return;

        const SChar* arguments[] = { self, S("--die"), LoopTest::Wide(g_arena, expected.How), dir.Path };
        const u32 before = LoopTest::g_failures;
        int code = 0;
        if (!LoopTest::RunChild(arguments, output, &code)) return;
        Expect(code != 0, "the copy exited cleanly");

        Json::Value crash;
        if (Expect(ReadCrash(g_arena, report, sources, &crash), "there is no crash report"))
        {
            ExpectMember(crash, S("kind"), expected.Kind, "kind");
            if (expected.MessageHas) Expect(Member(crash, S("message")) && Contains(Member(crash, S("message")), expected.MessageHas, true), "message");
            else ExpectMember(crash, S("message"), expected.Message, "message");
            if (!expected.MessageHas) ExpectMember(crash, S("expression"), expected.Expression, "expression");
            if (expected.MemoryHas) Expect(Member(crash, S("memory")) && Contains(Member(crash, S("memory")), expected.MemoryHas, true), "memory");
            else
            {
                ExpectMember(crash, S("detail"), expected.Detail, "detail");
                ExpectMember(crash, S("memory"), nullptr, "memory");
            }
            ExpectMember(crash, S("thread"), expected.Thread, "thread");

            const bool failed = Is(expected.Kind, S("fail"));
            const SChar* check = Member(crash, S("check"));
            Expect(failed ? check != nullptr : !check, "check");
            const SChar* at = Member(crash, S("at"));
            if (expected.Function) Expect(at && Contains(at, S("crash_tests.cpp:")), "at");

            const auto* stack = Json::Get(&crash, S("stack"));
            bool named = false;
            for (u32 i = 0; stack && Json::IsArray(stack) && i < stack->ArrayValue.Count; ++i)
            {
                const SChar* entry = Json::AsString(&stack->ArrayValue.Items[i]);
                named = named || (expected.Function && Contains(entry, expected.Function, true) && Contains(entry, S("crash_tests.cpp:")));
            }
            if (expected.Function) Expect(named, "the stack does not name the function and its file");
            const SChar* innermost = stack && Json::IsArray(stack) && stack->ArrayValue.Count ? Json::AsString(&stack->ArrayValue.Items[0]) : S("");
            Expect(!Contains(innermost, S("Crash::"), true), "the stack starts in the crash code");

            if (expected.CheckNotes)
            {
                const auto* frame = Json::Get(&crash, S("frame"));
                Expect(frame && Json::IsNumber(frame) && frame->NumberValue == 12, "frame");
                ExpectMember(crash, S("phase"), S("build"), "phase");
                ExpectMember(crash, S("element"), S("increment"), "element");
                ExpectMember(crash, S("parent"), S("actions"), "parent");
                ExpectMember(crash, S("after"), S("click increment"), "after");
            }
            if (LoopTest::g_failures != before)
            {
                u32 length = 0;
                const char* text = Json::ToUtf8(g_arena, crash, &length, true);
                printf("%.*s", (int)length, text);
            }
        }
    }
}

int main(int argc, char** argv)
{
    const char* only = nullptr;
    if (!LoopTest::ReadOption(argc, argv, "--only", only)) return 1;
    g_arena = SArena_Create({ .Name = "crash tests" });
    const auto arguments = Platform::ReadArguments(g_arena, argc, argv);
    if (argc == 4 && arguments.Count == 4 && Is(arguments.Values[1], S("--die")))
    {
        for (const Expected& test : c_cases)
            if (!strcmp(argv[2], test.How)) return test.Trigger(arguments.Values[3]);
        fprintf(stderr, "Unknown crash scenario: %s\n", argv[2]);
        return 1;
    }

    SChar self[FileSystem::MaxPathLength];
    if (!Module::ExecutablePath(self, FileSystem::MaxPathLength))
    {
        fprintf(stderr, "Could not locate the crash test executable\n");
        return 1;
    }

    const CrashSources sources{ .App = FileSystem::GetParent(g_arena, LoopTest::Wide(g_arena, __FILE__)) };

    LoopTest::Runner runner{ only };
    for (const Expected& test : c_cases)
        runner.Run(test.Name, [&] { Run(test, self, sources); }, test.How);
    SArena_Release(g_arena);
    return runner.Result();
}
