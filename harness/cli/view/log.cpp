#include "loopui/pch.h"
#include "harness/cli/view/state.h"
#include <string.h>

namespace Harness::Cli::ViewApp
{
    namespace
    {
        void CopyUpper(SChar* dst, u32 capacity, const SChar* src)
        {
            if (!capacity) return;
            u32 i = 0;
            for (; src && src[i] && i < capacity - 1; ++i)
            {
                const SChar c = src[i];
                dst[i] = (c >= u'a' && c <= u'z') ? (SChar)(c - u'a' + u'A') : c;
            }
            dst[i] = 0;
        }

        LogCategory CategoryOfVerb(const SChar* verb)
        {
            struct Entry { const SChar* Verb; LogCategory Category; };
            static constexpr Entry kTable[] = {
                { S("start"), LogCategory::Lifecycle },   { S("stop"), LogCategory::Lifecycle },
                { S("reload"), LogCategory::Lifecycle },  { S("click"), LogCategory::Input },
                { S("hover"), LogCategory::Input },       { S("drag"), LogCategory::Input },
                { S("drop"), LogCategory::Input },        { S("type"), LogCategory::Input },
                { S("key"), LogCategory::Input },         { S("scroll"), LogCategory::Input },
                { S("magnify"), LogCategory::Input },     { S("pointer"), LogCategory::Input },
                { S("touch"), LogCategory::Input },       { S("resize"), LogCategory::State },
                { S("prefer"), LogCategory::State },      { S("clock"), LogCategory::State },
                { S("assert"), LogCategory::Assert },     { S("query"), LogCategory::Probe },
                { S("wait"), LogCategory::Probe },        { S("status"), LogCategory::Probe },
                { S("logs"), LogCategory::Probe },        { S("screenshot"), LogCategory::Probe },
                { S("ink"), LogCategory::Probe },         { S("perf"), LogCategory::Probe },
            };
            for (const Entry& e : kTable)
                if (Is(verb, e.Verb)) return e.Category;
            return LogCategory::Other;
        }

        u32 TokenizeCommand(SArena* arena, const SChar* command, const SChar** tokens, u32 maxTokens)
        {
            u32 count = 0;
            const SChar* p = command;
            while (p && *p && count < maxTokens)
            {
                while (*p == u' ' || *p == u'\t') ++p;
                if (!*p) break;
                const u32 remain = SStr_Length(p) + 1;
                auto* buf = SArena_PushArrayRaw<SChar>(arena, remain);
                u32 len = 0;
                if (*p == u'"' || *p == u'\'')
                {
                    const SChar quote = *p++;
                    while (*p && *p != quote)
                    {
                        if (quote == u'"' && *p == u'\\' && p[1])
                        {
                            ++p;
                            buf[len++] = *p == u'n' ? u'\n' : *p == u't' ? u'\t' : *p;
                            ++p;
                        }
                        else buf[len++] = *p++;
                    }
                    if (*p == quote) ++p;
                }
                else
                {
                    while (*p && *p != u' ' && *p != u'\t') buf[len++] = *p++;
                }
                buf[len] = 0;
                tokens[count++] = buf;
            }
            return count;
        }

        bool FormatHumanEntry(SArena* arena, LogEntry& dst, const SChar* rawCommand,
            const Json::Value& detailJson, bool hasJson)
        {
            const SChar* rawTokens[24] = {};
            const u32 rawCount = TokenizeCommand(arena, rawCommand, rawTokens, 24);
            if (!rawCount)
            {
                SStr_Copy(dst.Verb, S("CMD"));
                SStr_Copy(dst.Headline, rawCommand);
                return false;
            }

            const SChar* verb = rawTokens[0];
            CopyUpper(dst.Verb, 24, Is(verb, S("screenshot")) ? S("shot") : verb);
            dst.Category = CategoryOfVerb(verb);

            const SChar* args[24] = {};
            u32 argCount = 0;
            const SChar* framesArg = nullptr;
            const SChar* actionArg = nullptr;
            for (u32 i = 1; i < rawCount; ++i)
            {
                const SChar* t = rawTokens[i];
                if (Is(t, S("--session")) && i + 1 < rawCount) { ++i; continue; }
                if (Is(t, S("--wait")) || Is(t, S("--raw"))) continue;
                if (Is(t, S("--frames")) && i + 1 < rawCount) { framesArg = rawTokens[++i]; continue; }
                if (Is(t, S("--action")) && i + 1 < rawCount) { actionArg = rawTokens[++i]; continue; }
                args[argCount++] = t;
            }

            const bool hasObj = hasJson && Json::IsObject(&detailJson);
            auto joinArgs = [&](u32 from)
            {
                for (u32 i = from; i < argCount; ++i)
                {
                    if (i > from) SStr_Append(dst.Headline, S(" "));
                    SStr_Append(dst.Headline, args[i]);
                }
            };

            if (Is(verb, S("start")))
            {
                const SChar* app = hasObj ? StringField(&detailJson, S("app")) : nullptr;
                if (app && app[0]) SStr_Copy(dst.Headline, app);
                else if (argCount && args[0][0] != u'-') SStr_Copy(dst.Headline, args[0]);
                else SStr_Copy(dst.Headline, S("Start app"));

                bool isReloaded = false;
                if (hasObj)
                {
                    const auto* reloaded = Field(&detailJson, S("reloaded"));
                    const auto* modReloaded = Field(&detailJson, S("moduleReloaded"));
                    const auto* buildMs = Field(&detailJson, S("buildMs"));
                    if (reloaded && Json::AsBool(reloaded))
                    {
                        isReloaded = true;
                        const SChar* kind = (modReloaded && Json::AsBool(modReloaded)) ? S("hot-reloaded") : S("reloaded");
                        if (buildMs && Json::IsNumber(buildMs))
                            SStr_Format(dst.Subtitle, 160, S("%s in %u ms"), kind, Json::AsUInt(buildMs));
                        else
                            SStr_Copy(dst.Subtitle, kind);
                    }
                    else if (buildMs && Json::IsNumber(buildMs))
                    {
                        SStr_Format(dst.Subtitle, 160, S("built in %u ms"), Json::AsUInt(buildMs));
                    }
                    else
                    {
                        SStr_Copy(dst.Subtitle, S("launched"));
                    }
                }
                if (dst.Exit == 0 && !isReloaded) return true;
            }
            else if (Is(verb, S("stop")))
            {
                const auto* forced = hasObj ? Field(&detailJson, S("forced")) : nullptr;
                SStr_Copy(dst.Headline, forced && Json::AsBool(forced) ? S("Force-stopped app") : S("Stopped app"));
            }
            else if (Is(verb, S("reload")))
            {
                const auto* modReloaded = hasObj ? Field(&detailJson, S("moduleReloaded")) : nullptr;
                SStr_Copy(dst.Headline,
                    modReloaded && Json::AsBool(modReloaded) ? S("Hot-reloaded module") : S("Reloaded app in place"));
            }
            else if (Is(verb, S("type")))
            {
                if (argCount >= 2) SStr_Format(dst.Headline, 160, S("%s \"%s\""), args[0], args[1]);
                else joinArgs(0);
            }
            else if (Is(verb, S("key")))
            {
                if (actionArg) SStr_Copy(dst.Headline, actionArg);
                else joinArgs(0);
            }
            else if (Is(verb, S("resize")))
            {
                if (hasObj && Field(&detailJson, S("width")) && Field(&detailJson, S("height")))
                    SStr_Format(dst.Headline, 160, S("%u x %u"),
                        Json::AsUInt(Field(&detailJson, S("width"))), Json::AsUInt(Field(&detailJson, S("height"))));
                else joinArgs(0);
            }
            else if (Is(verb, S("prefer")))
            {
                if (argCount >= 2) SStr_Format(dst.Headline, 160, S("%s = %s"), args[0], args[1]);
                else if (hasObj)
                {
                    const SChar* th = StringField(&detailJson, S("effectiveTheme"));
                    const auto* sc = Field(&detailJson, S("scale"));
                    if (th && sc && Json::IsNumber(sc))
                        SStr_Format(dst.Headline, 160, S("%s, %.2gx"), th, Json::AsNumber(sc));
                    else SStr_Copy(dst.Headline, S("Query preferences"));
                }
                else joinArgs(0);
            }
            else if (Is(verb, S("wait")))
            {
                if (framesArg) SStr_Format(dst.Headline, 160, S("%s frames"), framesArg);
                else if (argCount) joinArgs(0);
                else if (hasObj && Field(&detailJson, S("frames")))
                    SStr_Format(dst.Headline, 160, S("%u frames"), Json::AsUInt(Field(&detailJson, S("frames"))));
                else SStr_Copy(dst.Headline, S("Settle"));
            }
            else if (Is(verb, S("query")))
            {
                if (argCount) joinArgs(0);
                else SStr_Copy(dst.Headline, S("UI snapshot"));
                if (hasJson && Json::IsArray(&detailJson))
                    SStr_Format(dst.Subtitle, 160, S("%u %s"), detailJson.ArrayValue.Count,
                        detailJson.ArrayValue.Count == 1 ? S("match") : S("matches"));
            }
            else if (Is(verb, S("status")))
            {
                const auto* running = hasObj ? Field(&detailJson, S("running")) : nullptr;
                const SChar* app = hasObj ? StringField(&detailJson, S("app")) : nullptr;
                if (running && Json::AsBool(running) && app && app[0])
                    SStr_Format(dst.Headline, 160, S("%s (running)"), app);
                else if (running && !Json::AsBool(running))
                    SStr_Copy(dst.Headline, S("Not running"));
                else
                    SStr_Copy(dst.Headline, S("Session status"));
            }
            else if (Is(verb, S("screenshot")))
            {
                if (argCount) joinArgs(0);
                else SStr_Copy(dst.Headline, S("Viewport capture"));
            }
            else
            {
                if (argCount) joinArgs(0);
                else SStr_Copy(dst.Headline, verb);
            }
            return false;
        }

        void FreeOwnedText(SChar** text)
        {
            if (text && *text)
            {
                free(*text);
                *text = nullptr;
            }
        }

        void SetOwnedText(SChar** dst, const SChar* src)
        {
            FreeOwnedText(dst);
            if (!src || !src[0]) return;
            const u32 len = SStr_Length(src);
            auto* copy = (SChar*)malloc(((size_t)len + 1) * sizeof(SChar));
            if (!copy) return;
            memcpy(copy, src, ((size_t)len + 1) * sizeof(SChar));
            *dst = copy;
        }

        void FormatDetailText(SArena* arena, SChar** dst, const SChar* errorCode, const SChar* detailText,
            const Json::Value& parsedDetail, bool parsedOk)
        {
            if (errorCode && errorCode[0])
            {
                const u32 extra = parsedOk && Json::IsObject(&parsedDetail) ? parsedDetail.ObjectValue.Count : 1u;
                Json::Value errObj = Json::MakeObject(arena, extra + 1u);
                Json::ObjectSet(arena, &errObj, S("code"), Json::MakeString(arena, errorCode));
                if (parsedOk && Json::IsObject(&parsedDetail))
                {
                    for (u32 i = 0; i < parsedDetail.ObjectValue.Count; ++i)
                        Json::ObjectSet(arena, &errObj,
                            parsedDetail.ObjectValue.Members[i].Key,
                            parsedDetail.ObjectValue.Members[i].Value);
                }
                else if (parsedOk)
                {
                    Json::ObjectSet(arena, &errObj, S("details"), parsedDetail);
                }
                else if (detailText[0])
                {
                    Json::ObjectSet(arena, &errObj, S("details"), Json::MakeString(arena, detailText));
                }
                SetOwnedText(dst, Json::Serialize(arena, errObj, true));
            }
            else if (detailText[0])
            {
                SetOwnedText(dst, parsedOk ? Json::Serialize(arena, parsedDetail, true) : detailText);
            }
        }

        void PushLogLine(ViewerState* state, const char* bytes, u32 length)
        {
            if (!length) return;
            Json::Value entry;
            if (!Automation::Protocol::Decode(state->ScratchArena, bytes, length, &entry) || !Json::IsObject(&entry)) return;
            const auto* command = Field(&entry, S("command"));
            if (!String(command)) return;

            const u32 idx = (state->EntryHead + state->EntryCount) % c_maxLogEntries;
            if (state->EntryCount < c_maxLogEntries) ++state->EntryCount;
            else state->EntryHead = (state->EntryHead + 1) % c_maxLogEntries;

            LogEntry& dst = state->Entries[idx];
            FreeOwnedText(&dst.RawDetail);
            dst = {};
            dst.Id = state->NextEntryId++;
            SStr_Copy(dst.Time, StringField(&entry, S("time")));
            const SChar* cmdText = Json::AsString(command);
            SStr_Copy(dst.RawCommand, cmdText);
            const auto* exit = Field(&entry, S("exit"));
            dst.Exit = exit && Json::IsNumber(exit) ? Json::AsUInt(exit) : 0;
            const auto* frame = Field(&entry, S("frame"));
            dst.Frame = frame && Json::IsNumber(frame) ? Json::AsUInt(frame) : 0;
            const auto* error = Field(&entry, S("error"));
            const SChar* errorCode = String(error) ? Json::AsString(error) : nullptr;
            const auto* detail = Field(&entry, errorCode ? S("details") : S("result"));
            const SChar* detailText = String(detail) ? Json::AsString(detail) : S("");
            Json::Value parsedDetail = Json::MakeNull();
            bool parsedOk = false;
            if (detailText[0])
                parsedDetail = Json::Parse(state->ScratchArena, detailText, SStr_Length(detailText), &parsedOk);

            FormatDetailText(state->ScratchArena, &dst.RawDetail, errorCode, detailText, parsedDetail, parsedOk);

            const bool startsRun = FormatHumanEntry(state->ScratchArena, dst, cmdText, parsedDetail, parsedOk);
            const bool frameReset = dst.Frame > 0 && state->LastLoggedFrame > 0 && dst.Frame < state->LastLoggedFrame;
            if ((startsRun || frameReset) && state->EntryCount > 1)
            {
                RunMeta& prevMeta = state->Runs[state->CurrentRun % c_maxLogEntries];
                const bool scrolledDown = state->ActivityList && UI::ListView::ScrollPixels(state->ActivityList) > 0.5f;
                if (prevMeta.RunIndex == state->CurrentRun && !prevMeta.UserToggled && !scrolledDown)
                    prevMeta.Expanded = false;
                ++state->CurrentRun;
            }
            dst.RunIndex = state->CurrentRun;
            RunMeta& curMeta = state->Runs[dst.RunIndex % c_maxLogEntries];
            if (curMeta.RunIndex != dst.RunIndex)
            {
                curMeta = {};
                curMeta.RunIndex = dst.RunIndex;
                curMeta.Expanded = true;
            }
            if (dst.Frame > 0) state->LastLoggedFrame = dst.Frame;
        }

        void PushLogLineCb(const char* bytes, u32 length, void* user)
        {
            PushLogLine(static_cast<ViewerState*>(user), bytes, length);
        }
    }

    void FreeAllEntryDetails(ViewerState* state)
    {
        for (u32 i = 0; i < c_maxLogEntries; ++i) FreeOwnedText(&state->Entries[i].RawDetail);
    }

    void LoadInitialLog(ViewerState* state)
    {
        if (!state->LogPath[0]) return;
        SArena_Reset(state->ScratchArena);
        ReadActivityTail(state->LogPath, g_launch.InitialTail, state->ScratchArena, &state->LogOffset, PushLogLineCb, state);
    }

    void PollLog(ViewerState* state)
    {
        if (!state->LogPath[0]) return;
        SArena_Reset(state->ScratchArena);
        PollActivityLog(state->LogPath, state->ScratchArena, &state->LogOffset, PushLogLineCb, state);
    }

    void ClearLog(ViewerState* state, bool resetOffset)
    {
        FreeAllEntryDetails(state);
        state->EntryHead = 0;
        state->EntryCount = 0;
        memset(state->Runs, 0, sizeof(state->Runs));
        if (state->ActivityList) UI::ListView::ReleaseState(state->ActivityList);
        state->ActivityList = UI::ListView::MakeState();
        state->CurrentRun = 1;
        state->LastLoggedFrame = 0;
        if (resetOffset) state->LogOffset = 0;
    }

    bool MatchesFilter(const LogEntry& e, LogFilter filter)
    {
        if (filter == LogFilter::Errors) return e.Exit != 0;
        if (filter == LogFilter::Actions) return e.Category != LogCategory::Probe || e.Exit != 0;
        return true;
    }
}
