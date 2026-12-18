#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "loopui/core/time.h"

namespace Harness::Cli
{
    namespace
    {
        constexpr Automation::OptionInfo c_options[OptionCount] = {
            LaunchOptions::Fields[LaunchOptions::Size], LaunchOptions::Fields[LaunchOptions::Scale],
            LaunchOptions::Fields[LaunchOptions::Theme], LaunchOptions::Fields[LaunchOptions::Clock], LaunchOptions::Fields[LaunchOptions::ReducedMotion],
            { S("--data-dir"), true }, { S("--tail"), true }, { S("--keep-going"), false },
            { S("--script"), true }, { S("--only"), true }, { S("--no-build"), false }, { S("--path"), true },
            { S("--sdk"), true }, { S("--config"), true }, { S("--arch"), true },
            { S("--restart"), false }, { S("--no-hot-reload"), false }, { S("--raw"), false }, { S("--foreground"), false },
        };

        bool TakesValue(const SChar* name)
        {
            for (const auto& option : c_options)
                if (Is(name, option.Name)) return option.TakesValue;
            return Automation::TakesValue(name);
        }

        struct TopCommand
        {
            const SChar* Name;
            int (*Run)(const Platform::Arguments&);
            bool TakesSession;
            const SChar* DefaultSession;
        };
        constexpr TopCommand c_topCommands[] = {
            { S("windows"), Windows, false, nullptr },
            { S("start"), StartCmd, true, S("default") },
            { S("run"), RunScript, true, S("default") },
            { S("test"), Test, true, S("test") },
            { S("view"), View, true, nullptr },
            { S("gallery"), Gallery, false, S("default") },
            { S("build"), BuildCmd, false, S("default") },
            { S("new"), New, false, S("default") },
            { S("sdk"), Sdk, false, S("default") },
            { S("docs"), Docs, false, S("default") },
            { S("doctor"), Doctor, false, S("default") },
            { S("version"), Version, false, S("default") },
            { S("--version"), Version, false, S("default") },
        };
        const TopCommand* FindTopCommand(const SChar* name)
        {
            for (const auto& command : c_topCommands)
                if (Is(name, command.Name)) return &command;
            return nullptr;
        }

        struct Command
        {
            const SChar* Name;
            void (*Run)();
            u32 Options;
            u32 MinPositionals;
            u32 MaxPositionals;
        };
        constexpr Command c_commands[] = {
            { S("start"), StartInScript, Bit(ONoBuild) | Bit(ORestart) | Bit(ODataDir) | c_buildOptions | c_launchOptions, 0, 1 },
            { S("stop"), Stop, 0, 0, 0 },
            { S("attach"), AttachWindow, 0, 1, 1 },
            { S("detach"), Detach, 0, 0, 0 },
            { S("reload"), Reload, 0, 0, 0 },
            { S("status"), Status, 0, 0, 0 },
            { S("logs"), Logs, Bit(OTail), 0, 0 },
        };
        const Command* FindCommand(const SChar* name)
        {
            for (const auto& command : c_commands)
                if (Is(name, command.Name)) return &command;
            return nullptr;
        }

        constexpr const char* c_helpHint = "Run 'loopui --help' for usage.\n";

        bool IsHelpFlag(const SChar* word) { return Is(word, S("--help")) || Is(word, S("-h")); }

        bool ExtractSession(SArena* arena, const Platform::Arguments& input, Platform::Arguments* stripped,
            const SChar** sessionOut, bool* hasSessionOut)
        {
            auto** values = SArena_PushArrayRaw<const SChar*>(arena, input.Count ? input.Count : 1);
            u32 count = 0;
            if (input.Count) values[count++] = input.Values[0];
            bool seen = false;
            const SChar* session = nullptr;
            bool literal = false;
            for (u32 i = 1; i < input.Count; ++i)
            {
                const SChar* word = input.Values[i];
                if (!literal && Is(word, S("--")))
                {
                    literal = true;
                    values[count++] = word;
                    continue;
                }
                if (!literal && Is(word, S("--session")))
                {
                    if (seen)
                    {
                        Detail(S("option"), Text(word));
                        return Invalid(S("An option was given twice."));
                    }
                    if (++i == input.Count || !input.Values[i][0])
                    {
                        Detail(S("option"), Text(word));
                        return Invalid(S("The option needs a value."));
                    }
                    if (!ValidSessionName(input.Values[i]))
                    {
                        Detail(S("option"), Text(word));
                        return Invalid(S("A session name has up to 32 letters, digits, '-' or '_'."));
                    }
                    seen = true;
                    session = input.Values[i];
                    continue;
                }
                values[count++] = word;
                if (!literal && TakesValue(word) && i + 1 < input.Count)
                    values[count++] = input.Values[++i];
            }
            stripped->Count = count;
            stripped->Values = values;
            *sessionOut = session;
            *hasSessionOut = seen;
            return true;
        }
    }

    SArena* g_arena = nullptr;
    SArena* g_scriptArena = nullptr;

    const SChar* g_error = nullptr;
    bool g_transport = false;
    Json::Value g_details = {};
    Json::Value g_hint = {};
    Json::Value g_result = {};
    u32 g_frame = 0;

    const SChar* g_values[OptionCount] = {};
    const SChar* g_positionals[c_maxPositionals] = {};
    u32 g_positionalCount = 0;

    bool Fail(const SChar* code)
    {
        if (!g_transport) g_error = code;
        return false;
    }
    bool FailTransport(const SChar* code)
    {
        if (!g_transport) g_error = code;
        g_transport = true;
        return false;
    }
    void Detail(const SChar* name, const Json::Value& value)
    {
        if (Json::IsNull(&g_details)) g_details = Json::MakeObject(g_arena, 4);
        Json::ObjectSet(g_arena, &g_details, name, value);
    }

    Json::Value Text(const SChar* text) { return Json::MakeString(g_arena, text); }
    Json::Value Text(const char* bytes, u32 length)
    {
        const u32 units = SStr_FromUtf8(bytes, length, nullptr, 0);
        auto* text = SArena_PushArrayRaw<SChar>(g_arena, (size_t)units + 1);
        SStr_FromUtf8(bytes, length, text, units);
        text[units] = 0;
        return Text(text);
    }
    Json::Value Object() { return Json::MakeObject(g_arena, 4); }
    void Set(Json::Value* object, const SChar* name, const Json::Value& value) { Json::ObjectSet(g_arena, object, name, value); }

    char* Utf8(SArena* arena, const SChar* text, u32* length)
    {
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        auto* output = SArena_PushArrayRaw<char>(arena, (size_t)bytes + 2);
        SStr_ToUtf8(text, units, output, bytes);
        output[bytes] = 0;
        *length = bytes;
        return output;
    }

    SChar* Copy(SArena* arena, const SChar* text, u32 length)
    {
        auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
        SStr_CopyCounted(copy, length + 1, text, length);
        return copy;
    }

    bool StartsWith(const SChar* text, const SChar* part)
    {
        for (; *part; ++text, ++part)
            if (SChar_ToLowerAscii(*text) != SChar_ToLowerAscii(*part)) return false;
        return true;
    }
    bool EndsWith(const SChar* text, const SChar* part)
    {
        const u32 length = SStr_Length(text), partLength = SStr_Length(part);
        return length > partLength && !SStr_CompareIgnoreCaseAscii(text + length - partLength, part);
    }

    Json::Value Shorten(const SChar* text, u32 max)
    {
        u32 length = SStr_Length(text);
        if (length <= max) return Text(text);
        length = max;
        if (SChar_IsHighSurrogate(text[length - 1])) --length;
        auto* cut = SArena_PushArrayRaw<SChar>(g_arena, (size_t)length + 4);
        SStr_CopyCounted(cut, length + 1, text, length);
        SStr_Append(cut, length + 4, S("..."));
        return Text(cut);
    }

    const SChar* LastComponent(const SChar* path)
    {
        const SChar* last = path;
        for (const SChar* c = path; *c; ++c)
            if (*c == u'\\' || *c == u'/') last = c + 1;
        return last;
    }

    void ParentDirectory(const SChar* path, SChar* directory)
    {
        const u32 length = (u32)(LastComponent(path) - path);
        SStr_CopyCounted(directory, c_maxPath, path, length ? length - 1 : 0);
    }

    bool FullDirectoryPath(const SChar* path, SChar* full)
    {
        if (!Platform::FullPath(path, full, c_maxPath)) return false;
        u32 length = SStr_Length(full);
        while (length > 3 && (full[length - 1] == u'\\' || full[length - 1] == u'/')) full[--length] = 0;
        return true;
    }

    const SChar* StringField(const Json::Value* object, const SChar* name)
    {
        const auto* value = Field(object, name);
        return value && Json::IsString(value) ? Json::AsString(value) : S("");
    }

    bool Has(Option option) { return g_values[option] != nullptr; }
    bool Invalid(const SChar* message)
    {
        Detail(S("message"), Text(message));
        return FailTransport(S("invalid_arguments"));
    }

    bool OptionInteger(Option option, i64 low, i64 high, i64 fallback, i64* result, const SChar* message)
    {
        *result = fallback;
        return !Has(option) || Automation::ParseInteger(g_values[option], low, high, result) || Invalid(message);
    }

    u64 Random()
    {
        static u64 s_state = Time::GetHighResTicks() ^ (SCurrentProcessId() << 32);
        u64 z = (s_state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    bool TempPath(const SChar* stem, const SChar* extension, SChar* path)
    {
        SChar name[64];
        SStr_Format(name, S("loopui-%s-%08x%s"), stem, (u32)Random(), extension);
        const SArenaTemp scratch = SArena_BeginScratch();
        const SChar* temp = FileSystem::GetDirectory(scratch.Arena, FileSystem::Directory::Temporary);
        const bool joined = temp && FileSystem::JoinPath(temp, name, path, c_maxPath);
        SArena_EndScratch(scratch);
        return joined;
    }

    bool Standalone(const SChar* name) { return Is(name, S("attach")) || Is(name, S("detach")) || (!Is(name, S("start")) && FindTopCommand(name) != nullptr); }
    bool IsSessionCommand(const SChar* name) { return FindCommand(name) != nullptr; }

    int ExitCode() { return g_error ? (g_transport ? 2 : 1) : 0; }

    Json::Value ErrorObject()
    {
        auto error = Object();
        Set(&error, S("code"), Text(g_error));
        for (u32 i = 0; Json::IsObject(&g_details) && i < g_details.ObjectValue.Count; ++i)
            Set(&error, g_details.ObjectValue.Members[i].Key, g_details.ObjectValue.Members[i].Value);
        return error;
    }

    int Emit(u32 line)
    {
        auto output = Object();
        if (line) Set(&output, S("line"), Json::MakeNumber(line));
        Set(&output, S("ok"), Json::MakeBool(!g_error));
        if (g_frame) Set(&output, S("frame"), Json::MakeNumber(g_frame));
        if (g_error) Set(&output, S("error"), ErrorObject());
        else
        {
            Set(&output, S("result"), g_result);
            if (!Json::IsNull(&g_hint)) Set(&output, S("hint"), g_hint);
        }
        u32 length = 0;
        const char* text = Json::ToUtf8(g_arena, output, &length, false);
        Platform::WriteOutput(text, length);
        return ExitCode();
    }

    int Usage()
    {
        const int code = Emit(0);
        Platform::WriteError(c_helpHint);
        return code;
    }

    void Reset()
    {
        SArena_Reset(g_arena);
        g_error = nullptr;
        g_transport = false;
        g_details = Json::MakeNull();
        g_hint = Json::MakeNull();
        g_result = Json::MakeNull();
        g_positionalCount = 0;
        for (auto& value : g_values) value = nullptr;
        const SChar* name = g_session.Name;
        g_session = Session();
        g_session.Name = name;
        if (!g_connected) g_frame = 0;
    }

    bool Parse(const Platform::Arguments& arguments, u32 options, u32 minPositionals, u32 maxPositionals)
    {
        Automation::ArgumentSlots slots = { g_values, g_positionals, c_maxPositionals };
        const bool read = Automation::ReadArguments(arguments.Values + 2, arguments.Count - 2, c_options, OptionCount, options,
            minPositionals, maxPositionals, &slots);
        g_positionalCount = slots.PositionalCount;
        if (read) return true;
        if (slots.Option) Detail(S("option"), Text(slots.Option));
        return Invalid(slots.Problem);
    }

    void Perform(const Platform::Arguments& arguments, bool script, bool prepared)
    {
        Reset();
        const SChar* name = arguments.Count > 1 ? arguments.Values[1] : S("");
        const Command* command = FindCommand(name);
        if (script && Standalone(name)) Invalid(c_standaloneMessage);
        else if (arguments.Count < 2) Invalid(S("No command given."));
        else if (!command) Forward(arguments, prepared);
        else if (Parse(arguments, command->Options, command->MinPositionals, command->MaxPositionals))
            command->Run();
        if (!g_session.Attached() && (!Is(name, S("stop")) || g_error)) Record(arguments, g_session.Name);
    }

    int Execute(const Platform::Arguments& arguments, u32 line)
    {
        Perform(arguments, line != 0);
        return Emit(line);
    }

    int RelaunchDetached(const Platform::Arguments& arguments, bool includeSession)
    {
        SChar exe[c_maxPath] = {};
        if (!Module::ExecutablePath(exe, c_maxPath))
        {
            FailTransport(S("launch_failed"));
            return Emit(0);
        }
        const bool hasSession = includeSession && g_session.Name && g_session.Name[0];
        const u32 capacity = (arguments.Count ? arguments.Count : 1u) + (hasSession ? 2u : 0u) + 1u;
        auto** child = SArena_PushArrayRaw<const SChar*>(g_arena, capacity);
        u32 count = 0;
        child[count++] = exe;
        if (hasSession)
        {
            child[count++] = S("--session");
            child[count++] = g_session.Name;
        }
        for (u32 i = 1; i < arguments.Count; ++i) child[count++] = arguments.Values[i];
        child[count++] = S("--foreground");
        if (!Platform::LaunchDetached(child, count))
        {
            FailTransport(S("launch_failed"));
            return Emit(0);
        }
        return 0;
    }

    bool CheckProtocol(const Json::Value* version)
    {
        const u32 app = Json::AsUInt(version);
        if (version && (!app || app != Json::AsNumber(version)))
        {
            Detail(S("message"), Text(S("Expected a positive integer protocolVersion.")));
            return FailTransport(S("protocol_error"));
        }
        if (app == LOOPUI_AUTOMATION_PROTOCOL) return true;

        Detail(S("cliVersion"), Json::MakeNumber(LOOPUI_AUTOMATION_PROTOCOL));
        Detail(S("appVersion"), version ? Json::MakeNumber(app) : Json::MakeNull());
        if (!version)
            Detail(S("message"), Text(S("No protocolVersion in loopui-apps.json. Rebuild with a current SDK or use the CLI shipped with the SDK.")));
        else if (app < LOOPUI_AUTOMATION_PROTOCOL)
            Detail(S("message"), Text(S("The app uses an older automation protocol. Upgrade the SDK and rebuild, or use the CLI shipped with the SDK.")));
        else
            Detail(S("message"), Text(S("The app uses a newer automation protocol. Update the loopui CLI to match the app's SDK.")));
        return FailTransport(S("protocol_mismatch"));
    }

    int Version(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, 0, 0, 0)) return Usage();
        g_result = Object();
        Set(&g_result, S("version"), Text(c_version));
        Set(&g_result, S("protocolVersion"), Json::MakeNumber(LOOPUI_AUTOMATION_PROTOCOL));
        SChar home[c_maxPath] = {};
        if (Platform::HomeDirectory(home, c_maxPath)) Set(&g_result, S("home"), Text(home));
        Project project;
        if (FindProject(&project))
        {
            auto sdk = Object();
            if (project.SdkVersion[0]) Set(&sdk, S("version"), Text(project.SdkVersion));
            if (project.SdkPath[0]) Set(&sdk, S("path"), Text(project.SdkPath));
            Set(&g_result, S("sdk"), sdk);
        }
        return Emit(0);
    }

    int Dispatch(SArena* input, const Platform::Arguments& arguments)
    {
        Reset();
        Platform::Arguments stripped;
        const SChar* session = nullptr;
        bool hasSession = false;
        if (!ExtractSession(input, arguments, &stripped, &session, &hasSession)) return Usage();
        const SChar* name = stripped.Count > 1 ? stripped.Values[1] : S("");
        const SChar* argument = stripped.Count == 3 ? stripped.Values[2] : nullptr;
        if (Is(name, S("help")) || IsHelpFlag(name))
        {
            if (stripped.Count > 3)
            {
                Invalid(S("Use loopui help [command]."));
                return Usage();
            }
            return ShowHelp(IsHelpFlag(argument) || Is(argument, S("help")) ? nullptr : argument);
        }
        if (IsHelpFlag(argument)) return ShowHelp(name);
        if (const TopCommand* top = FindTopCommand(name))
        {
            if (hasSession && !top->TakesSession)
            {
                Detail(S("option"), Text(S("--session")));
                Invalid(S("This command does not take that option."));
                return Usage();
            }
            g_session.Name = hasSession ? session : top->DefaultSession;
            return top->Run(stripped);
        }
        g_session.Name = hasSession ? session : S("default");
        const int code = Execute(stripped, 0);
        Disconnect();
        if (Is(g_error, S("invalid_arguments"))) Platform::WriteError(c_helpHint);
        return code;
    }
}

int main(int argc, char** argv)
{
    using namespace Harness;
    using namespace Harness::Cli;
    g_arena = SArena_Create();
    g_scriptArena = SArena_Create();
    SArena* input = SArena_Create();
    const auto arguments = Platform::ReadArguments(input, argc, argv);
    return Harness::Cli::Dispatch(input, arguments);
}
