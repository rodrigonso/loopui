#include "loopui/pch.h"
#include "harness/common.h"
#include "harness/crash.h"
#include "harness/platform.h"
#include "harness/protocol.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/core/types/spool.h"
#include "loopui/host/host_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/text_core.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/controls/alert.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/input/actions.h"
#include <stdio.h>
#include <string.h>
#include <thread>

namespace
{
    using namespace Harness;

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

    S_NOINLINE void FormatNarrowAsWide()
    {
        SChar buffer[32];
        const char* utf8 = "hello";
        SStr_Format(buffer, S("[%s]"), utf8);
    }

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

    S_NOINLINE void ReleaseTwice()
    {
        SArena* arena = SArena_Create({ .Name = "twice" });
        SArena_Release(arena);
        SArena_Release(arena);
    }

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

    S_NOINLINE void LayOutElsewhere()
    {
        UI::TextCore::State* state = UI::TextCore::MakeState();
        UI::TextCore::SetText(state, S("elsewhere"), 9);
        const SArenaTemp scratch = SArena_BeginScratch();
        UI::TextCore::ResolveLayout(state, scratch.Arena, 0.0f, { nullptr, 14 });
        SArena_EndScratch(scratch);
        UI::TextCore::ReleaseState(state);
    }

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

    S_NOINLINE int DieLeakedState(const SChar* directory)
    {
        Host::InitializeProcess({ S("LoopUICrashTests"), nullptr, directory, true });
        static Host::Config config = {};
        config.AppName = S("LoopUICrashTests");
        config.Initialize = [](SArena*, SArena*, const SChar*) { (void)UI::TextInput::MakeState(); };
        config.Build = [] {};
        Host::Offscreen::Desc desc = {};
        desc.App = &config;
        Host::Offscreen::Instance* host = Host::Offscreen::Create(desc);
        Host::Offscreen::Step(host, 16667);
        Host::Offscreen::Destroy(host);
        return 0;
    }

    S_NOINLINE void BuildThenTextElsewhere()
    {
        UI::Text(S("here"), SString_Literal(UI::GetArena(), S("here")));
        if (UI::GetCurrentFrame() >= 2) std::thread(LayOutElsewhere).join();
    }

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

    int DieBuilding(void (*build)(), const SChar* directory)
    {
        Host::InitializeProcess({ S("LoopUICrashTests"), nullptr, directory, true });
        static Host::Config config = {};
        config.AppName = S("LoopUICrashTests");
        config.Initialize = GuardFrameMemory;
        config.Build = build;
        Host::Offscreen::Desc desc = {};
        desc.App = &config;
        Host::Offscreen::Instance* host = Host::Offscreen::Create(desc);
        for (int frame = 0; frame < 3; ++frame) Host::Offscreen::Step(host, 16667);
        return 0;
    }

    int DieInitializing(void (*initialize)(SArena*, SArena*, const SChar*), const SChar* directory)
    {
        Host::InitializeProcess({ S("LoopUICrashTests"), nullptr, directory, true });
        static Host::Config config = {};
        config.AppName = S("LoopUICrashTests");
        config.Initialize = initialize;
        config.Build = [] {};
        Host::Offscreen::Desc desc = {};
        desc.App = &config;
        Host::Offscreen::Create(desc);
        return 0;
    }

    int Die(const char* how, const SChar* directory)
    {
        if (!strcmp(how, "shortcut")) return DieInitializing(RegisterConflicting, directory);
        if (!strcmp(how, "shortcut_builtin")) return DieInitializing(RegisterConflictingBuiltin, directory);
        if (!strcmp(how, "shortcut_locked")) return DieInitializing(ClearLockedBuiltin, directory);
        if (!strcmp(how, "missing_item")) return DieBuilding(BuildMissingItem, directory);
        if (!strcmp(how, "misordered_field")) return DieBuilding(BuildMisorderedField, directory);
        if (!strcmp(how, "misplaced_alert_body")) return DieBuilding(BuildMisplacedAlertBody, directory);
        if (!strcmp(how, "skipped_tag")) return DieBuilding(BuildSkippedTag, directory);
        if (!strcmp(how, "tag_without_state")) return DieBuilding(BuildTagWithoutState, directory);
        if (!strcmp(how, "misordered_affixes")) return DieBuilding(BuildMisorderedAffixes, directory);
        if (!strcmp(how, "unclosed_modal")) return DieBuilding(BuildUnclosedModal, directory);
        if (!strcmp(how, "misnested_modals")) return DieBuilding(BuildMisnestedModals, directory);
        if (!strcmp(how, "extra_end")) return DieBuilding(BuildExtraEnd, directory);
        if (!strcmp(how, "missing_end")) return DieBuilding(BuildMissingEnd, directory);
        if (!strcmp(how, "stale_frame")) return DieBuilding(BuildStale, directory);
        if (!strcmp(how, "leaked_state")) return DieLeakedState(directory);
        if (!strcmp(how, "text_thread")) return DieBuilding(BuildThenTextElsewhere, directory);
        Host::InitializeProcess({ S("LoopUICrashTests"), nullptr, directory, false });
        if (!strcmp(how, "check")) Checked(3);
        else if (!strcmp(how, "bare")) CheckedBare(0);
        else if (!strcmp(how, "null")) WriteThroughNull();
        else if (!strcmp(how, "worker")) std::thread(WriteThroughNull).join();
        else if (!strcmp(how, "overflow")) return Recurse(0);
        else if (!strcmp(how, "notes")) Noted();
        else if (!strcmp(how, "format")) FormatNarrowAsWide();
        else if (!strcmp(how, "arena")) AllocateWrapped();
        else if (!strcmp(how, "push_count")) PushTooMany();
        else if (!strcmp(how, "release_twice")) ReleaseTwice();
        else if (!strcmp(how, "stale_pool")) TouchDecommittedPoolSlot();
        return 0;
    }

    struct Expected
    {
        const char* How;
        const SChar* Kind;
        const SChar* Message = nullptr;
        const SChar* MessageHas = nullptr;
        const SChar* Expression = nullptr;
        const SChar* Detail = nullptr;
        const SChar* MemoryHas = nullptr;
        const SChar* Thread = S("other");
        const SChar* Function = nullptr;
    };

    constexpr Expected c_cases[] = {
        { .How = "check", .Kind = S("fail"), .Message = S("The value must be seven"), .Expression = S("value != 7"), .Function = S("Checked") },
        { .How = "bare", .Kind = S("fail"), .Expression = S("count == 0"), .Function = S("CheckedBare") },
        { .How = "null", .Kind = S("access_violation"), .Detail = S("write of 0x0"), .Function = S("WriteThroughNull") },
        { .How = "worker", .Kind = S("access_violation"), .Detail = S("write of 0x0"), .Function = S("WriteThroughNull") },
        { .How = "overflow", .Kind = S("stack_overflow"), .Function = S("Recurse") },
        { .How = "notes", .Kind = S("fail"), .Message = S("Failed while building"), .Thread = S("ui"), .Function = S("Noted") },
#if defined(_DEBUG)
        { .How = "format", .Kind = S("fail"), .MessageHas = S("SStr_Format argument 1 is a const char*, but its conversion %s takes a const SChar*. Use %hs"),
            .Function = S("FormatNarrowAsWide") },
#endif
        { .How = "arena", .Kind = S("fail"), .MessageHas = S("An arena ran out of space: 18446744073709551612 bytes were asked for"),
            .Function = S("AllocateWrapped") },
        { .How = "push_count", .Kind = S("fail"), .MessageHas = S("Arena 'counted' was asked for 9223372036854775807 items of 8 bytes"),
            .Function = S("PushTooMany") },
#if defined(_DEBUG)
        { .How = "release_twice", .Kind = S("fail"), .MessageHas = S("SArena_Release was given an arena that isn't live"),
            .Function = S("ReleaseTwice") },
        { .How = "text_thread", .Kind = S("fail"), .MessageHas = S("Text was used from a second thread"), .Function = S("LayOutElsewhere") },
#endif
        { .How = "missing_item", .Kind = S("fail"), .MessageHas = S("Missing items before End"), .Thread = S("ui") },
        { .How = "misordered_field", .Kind = S("fail"), .MessageHas = S("FormField: open the message after the control, once"), .Thread = S("ui") },
        { .How = "misplaced_alert_body", .Kind = S("fail"), .MessageHas = S("__body"), .Thread = S("ui") },
        { .How = "skipped_tag", .Kind = S("fail"), .MessageHas = S("emit each tag once in order"), .Thread = S("ui") },
        { .How = "tag_without_state", .Kind = S("fail"), .MessageHas = S("TagInput: BeginItem outside Begin/End"), .Thread = S("ui") },
        { .How = "misordered_affixes", .Kind = S("fail"), .MessageHas = S("open leading then trailing"), .Thread = S("ui") },
        { .How = "unclosed_modal", .Kind = S("fail"), .MessageHas = S("An overlay is still open"), .Thread = S("ui") },
        { .How = "misnested_modals", .Kind = S("fail"), .MessageHas = S("out-of-order End"), .Thread = S("ui") },
        { .How = "extra_end", .Kind = S("fail"), .MessageHas = S("An End call has no matching Begin"), .Thread = S("ui"), .Function = S("BuildExtraEnd") },
        { .How = "stale_frame", .Kind = S("access_violation"), .MemoryHas = S("frame memory that has been reset"), .Thread = S("ui"), .Function = S("BuildStale") },
        { .How = "stale_pool", .Kind = S("access_violation"), .MemoryHas = S("test pool"), .Function = S("TouchDecommittedPoolSlot") },
        { .How = "leaked_state", .Kind = S("fail"), .MessageHas = S("Unreleased UI component state detected at shutdown"), .Thread = S("ui"),
            .Function = S("DieLeakedState") },
        { .How = "missing_end", .Kind = S("fail"), .MessageHas = S("App::Build ended with 1 element still open: 'page'."), .Thread = S("ui") },
        { .How = "shortcut", .Kind = S("fail"),
            .MessageHas = S("RegisterAction 'crash.second': its default shortcut conflicts: primary+k is already bound to 'crash.first'"),
            .Thread = S("ui"), .Function = S("RegisterConflicting") },
        { .How = "shortcut_builtin", .Kind = S("fail"),
            .MessageHas = S("RegisterAction 'crash.close': its default shortcut conflicts: primary+w is already bound to built-in 'tabs.close' (reuse via UI::Input::Use(UI::Input::Builtins::...) or call UI::Input::ClearDefaultBindings(...) first)"),
            .Thread = S("ui"), .Function = S("RegisterConflictingBuiltin") },
        { .How = "shortcut_locked", .Kind = S("fail"),
            .MessageHas = S("ClearDefaultBindings 'edit.copy': locked action defaults cannot be cleared"),
            .Thread = S("ui"), .Function = S("ClearLockedBuiltin") },
    };

    SArena* g_arena = nullptr;
    const char* g_case = "";
    bool g_passed = true;

    void Expect(bool condition, const char* what)
    {
        if (condition) return;
        g_passed = false;
        printf("  %s: %s\n", g_case, what);
    }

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

    const SChar* Wide(const char* text)
    {
        const u32 length = (u32)strlen(text);
        const u32 units = SStr_FromUtf8(text, length, nullptr, 0);
        auto* wide = SArena_PushArrayRaw<SChar>(g_arena, (size_t)units + 1);
        SStr_FromUtf8(text, length, wide, units);
        wide[units] = 0;
        return wide;
    }

    void Run(const Expected& expected, const SChar* self, const SChar* directory, const CrashSources& sources)
    {
        g_case = expected.How;
        g_passed = true;
        SChar output[FileSystem::MaxPathLength], report[FileSystem::MaxPathLength];
        FileSystem::JoinPath(directory, S("output.txt"), output, FileSystem::MaxPathLength);
        FileSystem::JoinPath(directory, S("loopuicrashtests.crash.json"), report, FileSystem::MaxPathLength);

        const SChar* arguments[] = { self, S("--die"), Wide(expected.How), directory };
        Platform::Process process;
        int code = 0;
        const bool launched = Platform::Launch(arguments, 4, output, &process);
        Expect(launched, "the copy did not start");
        if (launched)
        {
            const bool exited = Platform::WaitForExit(process, 60000, &code) == Platform::Result::Success;
            Expect(exited, "the copy did not exit");
            if (!exited) Platform::Terminate(process);
            else Expect(code != 0, "the copy exited cleanly");
            Platform::Release(&process);
        }

        Json::Value crash;
        const bool read = ReadCrash(g_arena, report, sources, &crash);
        Expect(read, "there is no crash report");
        if (read)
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

            if (!strcmp(expected.How, "notes"))
            {
                const auto* frame = Json::Get(&crash, S("frame"));
                Expect(frame && Json::IsNumber(frame) && frame->NumberValue == 12, "frame");
                ExpectMember(crash, S("phase"), S("build"), "phase");
                ExpectMember(crash, S("element"), S("increment"), "element");
                ExpectMember(crash, S("parent"), S("actions"), "parent");
                ExpectMember(crash, S("after"), S("click increment"), "after");
            }
            if (!g_passed)
            {
                u32 length = 0;
                const char* text = Protocol::Encode(g_arena, crash, &length, true);
                printf("%.*s", (int)length, text);
            }
        }
        printf("%s %s\n", g_passed ? "pass" : "FAIL", expected.How);
    }
}

int main(int argc, char** argv)
{
    g_arena = SArena_Create({ .Name = "crash tests" });
    const auto arguments = Platform::ReadArguments(g_arena, argc, argv);
    if (arguments.Count == 4 && Is(arguments.Values[1], S("--die")))
    {
        char how[32] = {};
        SStr_ToUtf8(arguments.Values[2], SStr_Length(arguments.Values[2]), how, sizeof(how) - 1);
        return Die(how, arguments.Values[3]);
    }

    SChar self[FileSystem::MaxPathLength], temp[FileSystem::MaxPathLength], directory[FileSystem::MaxPathLength], name[64];
    SStr_Format(name, S("loopui-crash-tests-%llu"), (unsigned long long)Platform::CurrentProcessID());
    if (!Platform::ExecutablePath(self, FileSystem::MaxPathLength) || !Platform::TempDirectory(temp, FileSystem::MaxPathLength)
        || !FileSystem::JoinPath(temp, name, directory, FileSystem::MaxPathLength) || !FileSystem::MakeDirectory(directory))
    {
        printf("FAIL could not make a directory for the reports\n");
        return 1;
    }

    SChar* sourceDirectory = (SChar*)Wide(__FILE__);
    for (u32 i = SStr_Length(sourceDirectory); i > 0; --i)
    {
        if (sourceDirectory[i - 1] != u'/' && sourceDirectory[i - 1] != u'\\') continue;
        sourceDirectory[i - 1] = 0;
        break;
    }
    CrashSources sources;
    sources.App = sourceDirectory;

    int failed = 0;
    for (const Expected& expected : c_cases)
    {
        Run(expected, self, directory, sources);
        if (!g_passed) ++failed;
    }
    Platform::RemoveTree(directory);
    printf("%d of %d tests failed\n", failed, (int)(sizeof(c_cases) / sizeof(c_cases[0])));
    return failed ? 1 : 0;
}
