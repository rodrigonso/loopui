#include "loopui/pch.h"
#include "harness/cli/view/activity.h"
#include "harness/common.h"
#include "loopui/automation/command_internal.h"

namespace Harness::Cli::ViewApp
{
    namespace
    {
        LogAction ActionForVerb(const SChar* verb)
        {
            using Id = Icons::Id;
            struct Entry { const SChar* Verb; LogAction Action; };
            static constexpr Entry actions[] = {
                { S("start"),      { Id::Play, LogCategory::Start } },
                { S("stop"),       { Id::Stop, LogCategory::Stop } },
                { S("reload"),     { Id::Refresh } },
                { S("click"),      { Id::Pointer } },
                { S("hover"),      { Id::View } },
                { S("drag"),       { Id::Move } },
                { S("drop"),       { Id::Import } },
                { S("type"),       { Id::Rename } },
                { S("key"),        { Id::Keyboard } },
                { S("scroll"),     { Id::Sort } },
                { S("magnify"),    { Id::ZoomIn } },
                { S("pointer"),    { Id::Mouse } },
                { S("touch"),      { Id::TouchPointer } },
                { S("resize"),     { Id::FullScreen } },
                { S("prefer"),     { Id::Settings } },
                { S("clock"),      { Id::History } },
                { S("assert"),     { Id::Trackers } },
                { S("query"),      { Id::Search, LogCategory::Probe } },
                { S("wait"),       { Id::Clock, LogCategory::Probe } },
                { S("status"),     { Id::Info, LogCategory::Probe } },
                { S("logs"),       { Id::Page, LogCategory::Probe } },
                { S("screenshot"), { Id::Camera, LogCategory::Probe } },
                { S("ink"),        { Id::Ruler, LogCategory::Probe } },
                { S("perf"),       { Id::Speed, LogCategory::Probe } },
            };
            for (const auto& entry : actions)
                if (SStr_CompareIgnoreCaseAscii(verb, entry.Verb) == 0) return entry.Action;
            return {};
        }

        void FormatEntry(SArena* arena, LogEntry& dst, const SChar* command, const Json::Value* detail)
        {
            const SChar** tokens = nullptr;
            u32 count = 0;
            if (!Automation::Split(arena, command, SStr_Length(command), &tokens, &count) || !count || !tokens[0][0])
            {
                SStr_Copy(dst.Verb, S("Command"));
                SStr_Copy(dst.Details, command);
                return;
            }

            const SChar* verb = tokens[0];
            SStr_Copy(dst.Verb, verb);
            dst.Verb[0] = SChar_ToUpperAscii(dst.Verb[0]);
            dst.Action = ActionForVerb(verb);

            // Compact the arguments in place, keeping the original command for the expanded row.
            const SChar** args = tokens + 1;
            u32 argCount = 0;
            const SChar* framesArg = nullptr;
            const SChar* actionArg = nullptr;
            for (u32 i = 1; i < count; ++i)
            {
                const SChar* t = tokens[i];
                if (Is(t, S("--session")) && i + 1 < count) { ++i; continue; }
                if (Is(t, S("--wait")) || Is(t, S("--raw"))) continue;
                if (Is(t, S("--frames")) && i + 1 < count) { framesArg = tokens[++i]; continue; }
                if (Is(t, S("--action")) && i + 1 < count) { actionArg = tokens[++i]; continue; }
                args[argCount++] = t;
            }

            const auto joinArgs = [&] {
                for (u32 i = 0; i < argCount; ++i)
                {
                    if (i) SStr_Append(dst.Details, S(" "));
                    SStr_Append(dst.Details, args[i]);
                }
            };

            if (Is(verb, S("start")))
            {
                const SChar* app = Json::AsString(Field(detail, S("app")));
                if (app[0]) SStr_Copy(dst.Details, app);
                else if (argCount && args[0][0] != u'-') SStr_Copy(dst.Details, args[0]);
                else SStr_Copy(dst.Details, S("App"));

                if (!Json::IsObject(detail)) return;
                const auto* buildMs = Field(detail, S("buildMs"));
                if (Json::AsBool(Field(detail, S("reloaded"))))
                {
                    dst.Action = ActionForVerb(S("reload"));
                    const SChar* kind = Json::AsBool(Field(detail, S("moduleReloaded"))) ? S("hot-reloaded") : S("reloaded");
                    if (Json::IsNumber(buildMs)) SStr_Format(dst.ResultSummary, S("%s in %u ms"), kind, Json::AsUInt(buildMs));
                    else SStr_Copy(dst.ResultSummary, kind);
                }
                else if (Json::IsNumber(buildMs)) SStr_Format(dst.ResultSummary, S("built in %u ms"), Json::AsUInt(buildMs));
                else SStr_Copy(dst.ResultSummary, S("launched"));
            }
            else if (Is(verb, S("stop")))
                SStr_Copy(dst.Details, Json::AsBool(Field(detail, S("forced"))) ? S("Force-stopped app") : S("Stopped app"));
            else if (Is(verb, S("reload")))
                SStr_Copy(dst.Details, Json::AsBool(Field(detail, S("moduleReloaded"))) ? S("Hot-reloaded module") : S("Reloaded app in place"));
            else if (Is(verb, S("type")))
            {
                if (argCount >= 2) SStr_Format(dst.Details, S("%s \"%s\""), args[0], args[1]);
                else joinArgs();
            }
            else if (Is(verb, S("key")))
            {
                if (actionArg) SStr_Copy(dst.Details, actionArg);
                else joinArgs();
            }
            else if (Is(verb, S("resize")))
            {
                const auto* width = Field(detail, S("width"));
                const auto* height = Field(detail, S("height"));
                if (width && height) SStr_Format(dst.Details, S("%u x %u"), Json::AsUInt(width), Json::AsUInt(height));
                else joinArgs();
            }
            else if (Is(verb, S("prefer")))
            {
                const auto* scale = Field(detail, S("scale"));
                if (argCount >= 2) SStr_Format(dst.Details, S("%s = %s"), args[0], args[1]);
                else if (Json::IsNumber(scale))
                    SStr_Format(dst.Details, S("%s, %.2gx"), Json::AsString(Field(detail, S("effectiveTheme"))), Json::AsNumber(scale));
                else if (Json::IsObject(detail)) SStr_Copy(dst.Details, S("Query preferences"));
                else joinArgs();
            }
            else if (Is(verb, S("wait")))
            {
                const auto* frames = Field(detail, S("frames"));
                if (framesArg) SStr_Format(dst.Details, S("%s frames"), framesArg);
                else if (argCount) joinArgs();
                else if (frames) SStr_Format(dst.Details, S("%u frames"), Json::AsUInt(frames));
                else SStr_Copy(dst.Details, S("Settle"));
            }
            else if (Is(verb, S("query")))
            {
                if (argCount) joinArgs();
                else SStr_Copy(dst.Details, S("UI snapshot"));
                if (Json::IsArray(detail))
                    SStr_Format(dst.ResultSummary, S("%u %s"), detail->ArrayValue.Count, detail->ArrayValue.Count == 1 ? S("match") : S("matches"));
            }
            else if (Is(verb, S("status")))
            {
                const auto* running = Field(detail, S("running"));
                const SChar* app = Json::AsString(Field(detail, S("app")));
                if (Json::AsBool(running) && app[0]) SStr_Format(dst.Details, S("%s (running)"), app);
                else if (running && !Json::AsBool(running)) SStr_Copy(dst.Details, S("Not running"));
                else SStr_Copy(dst.Details, S("Session status"));
            }
            else if (argCount) joinArgs();
            else if (Is(verb, S("screenshot"))) SStr_Copy(dst.Details, S("Viewport capture"));
            else SStr_Copy(dst.Details, S("No arguments"));
        }

        const SChar* FormatDetail(SArena* arena, const SChar* error, const SChar* text, const Json::Value* detail)
        {
            if (!error[0]) return detail ? Json::Serialize(arena, *detail, true) : text;

            const bool object = Json::IsObject(detail);
            Json::Value result = Json::MakeObject(arena, object ? detail->ObjectValue.Count + 1 : 2);
            Json::ObjectSet(arena, &result, S("code"), Json::MakeString(arena, error));
            if (object)
            {
                for (u32 i = 0; i < detail->ObjectValue.Count; ++i)
                {
                    const auto& member = detail->ObjectValue.Members[i];
                    Json::ObjectSet(arena, &result, member.Key, member.Value);
                }
            }
            else if (detail) Json::ObjectSet(arena, &result, S("details"), *detail);
            else if (text[0]) Json::ObjectSet(arena, &result, S("details"), Json::MakeString(arena, text));
            return Json::Serialize(arena, result, true);
        }
    }

    void ActivityLog::AppendLine(SArena* scratch, const char* bytes, u32 length)
    {
        Json::Value entry;
        if (!length || !Json::FromUtf8(scratch, bytes, length, &entry)) return;
        const SChar* command = Json::AsString(Field(&entry, S("command")), nullptr);
        if (!command) return;

        LogEntry& dst = EntryAt(EntryCount);
        if (EntryCount < c_maxLogEntries) ++EntryCount;
        else EntryHead = (EntryHead + 1) % c_maxLogEntries;
        free(dst.RawDetail);
        dst = {};
        dst.Id = NextEntryId++;
        SStr_Copy(dst.Time, Json::AsString(Field(&entry, S("time"))));
        SStr_Copy(dst.RawCommand, command);
        dst.Failed = Json::AsUInt(Field(&entry, S("exit"))) != 0;
        dst.Frame = Json::AsUInt(Field(&entry, S("frame")));

        const SChar* error = Json::AsString(Field(&entry, S("error")));
        const SChar* text = Json::AsString(Field(&entry, error[0] ? S("details") : S("result")));
        bool parsed = false;
        const Json::Value value = Json::Parse(scratch, text, SStr_Length(text), &parsed);
        const Json::Value* detail = parsed ? &value : nullptr;
        FormatEntry(scratch, dst, command, detail);
        const SChar* formatted = FormatDetail(scratch, error, text, detail);
        if (formatted[0])
        {
            const size_t size = ((size_t)SStr_Length(formatted) + 1) * sizeof(SChar);
            dst.RawDetail = (SChar*)malloc(size);
            S_FAIL_IF(!dst.RawDetail, S("Cannot allocate View timeline details"));
            memcpy(dst.RawDetail, formatted, size);
        }

        const bool startsRun = !dst.Failed && dst.Action.Category == LogCategory::Start;
        const bool frameReset = dst.Frame && dst.Frame < LastLoggedFrame;
        if ((startsRun || frameReset) && EntryCount > 1)
        {
            RunMeta& previous = Runs[CurrentRun % c_maxLogEntries];
            if (!previous.UserToggled && UI::ListView::ScrollPixels(List) <= 0.5f) previous.Expanded = false;
            ++CurrentRun;
        }
        dst.RunIndex = CurrentRun;
        RunMeta& run = Runs[CurrentRun % c_maxLogEntries];
        if (run.RunIndex != CurrentRun) run = { .RunIndex = CurrentRun, .Expanded = true };
        if (dst.Frame) LastLoggedFrame = dst.Frame;
    }
}
