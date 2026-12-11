#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "harness/live_frame.h"
#include "loopui/core/time.h"
#include "loopui/host/host.h"
#include "loopui/platform/event_queue/event_queue.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/ui.h"
#include <atomic>
#include <mutex>
#include <string.h>
#include <thread>

namespace Harness::Cli
{
    namespace
    {
        constexpr u32 c_maxLogEntries = 200;
        constexpr u32 c_maxSessions = 32;

        enum class LogCategory : u8
        {
            Lifecycle,
            Input,
            State,
            Assert,
            Probe,
            Other,
        };

        enum class LogFilter : u8
        {
            All,
            Actions,
            Errors,
        };

        struct LogEntry
        {
            u64 Id = 0;
            SChar Time[16] = {};
            SChar Verb[24] = {};
            SChar Headline[160] = {};
            SChar Subtitle[160] = {};
            SChar RawCommand[200] = {};
            SChar* RawDetail = nullptr;
            LogCategory Category = LogCategory::Other;
            u32 Frame = 0;
            u32 Exit = 0;
            u32 RunIndex = 0;
            bool Expanded = false;
        };

        struct RunMeta
        {
            u32 RunIndex = 0;
            bool UserToggled = false;
        };

        struct LaunchContext
        {
            SChar SessionName[64] = {};
            SChar LivePrefix[c_maxPath] = {};
            u32 InitialTail = 50;
        };

        LaunchContext g_launch = {};

        struct ViewerState
        {
            std::mutex Lock;
            LiveFrame::Subscriber Subscriber = {};
            u32 SwitchGeneration = 0;
            SArena* PixelArena = nullptr;
            SArena* ScratchArena = nullptr;

            bool Attached = false;
            SChar SessionName[64] = {};
            SChar LivePrefix[c_maxPath] = {};
            SChar LogPath[c_maxPath] = {};
            SChar SessionFilePath[c_maxPath] = {};

            ActiveSession Sessions[c_maxSessions] = {};
            u32 SessionCount = 0;
            u64 LastSessionScanUs = 0;
            UI::DropdownMenu::State* SessionMenu = nullptr;

            Image::Handle FrameImage = {};
            u32 FrameNumber = 0;
            u32 Width = 0;
            u32 Height = 0;
            f32 Scale = 1.0f;
            bool AppDark = true;
            u64 AppPid = 0;
            bool AppAlive = false;
            SChar AppName[128] = {};

            bool FitToWindow = true;
            Size32 CanvasSize = {};
            LogFilter Filter = LogFilter::All;

            LogEntry Entries[c_maxLogEntries] = {};
            RunMeta Runs[c_maxLogEntries] = {};
            UI::Accordion::State* RunsAccordion = nullptr;
            u32 EntryHead = 0;
            u32 EntryCount = 0;
            u32 CurrentRun = 1;
            u32 LastLoggedFrame = 0;
            u64 NextEntryId = 1;
            u64 LogOffset = 0;

            EventQueue::Queue* Queue = nullptr;
            std::thread Watcher;
            std::atomic<bool> Stop{ false };
            std::atomic<bool> Dirty{ true };
        };

        ViewerState* g_view = nullptr;

        SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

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

            if (Is(verb, S("start")) || Is(verb, S("stop")) || Is(verb, S("reload")))
                dst.Category = LogCategory::Lifecycle;
            else if (Is(verb, S("click")) || Is(verb, S("hover")) || Is(verb, S("drag")) || Is(verb, S("drop"))
                || Is(verb, S("type")) || Is(verb, S("key")) || Is(verb, S("scroll")) || Is(verb, S("magnify"))
                || Is(verb, S("pointer")) || Is(verb, S("touch")))
                dst.Category = LogCategory::Input;
            else if (Is(verb, S("resize")) || Is(verb, S("prefer")) || Is(verb, S("clock")))
                dst.Category = LogCategory::State;
            else if (Is(verb, S("assert")))
                dst.Category = LogCategory::Assert;
            else if (Is(verb, S("query")) || Is(verb, S("wait")) || Is(verb, S("status")) || Is(verb, S("logs"))
                || Is(verb, S("screenshot")) || Is(verb, S("ink")) || Is(verb, S("perf")))
                dst.Category = LogCategory::Probe;
            else
                dst.Category = LogCategory::Other;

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
                const SChar* app = hasJson ? StringField(&detailJson, S("app")) : nullptr;
                if (app && app[0]) SStr_Copy(dst.Headline, app);
                else if (argCount && args[0][0] != u'-') SStr_Copy(dst.Headline, args[0]);
                else SStr_Copy(dst.Headline, S("Start app"));

                bool isReloaded = false;
                if (hasJson && Json::IsObject(&detailJson))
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
                const auto* forced = hasJson ? Field(&detailJson, S("forced")) : nullptr;
                SStr_Copy(dst.Headline, forced && Json::AsBool(forced) ? S("Force-stopped app") : S("Stopped app"));
            }
            else if (Is(verb, S("reload")))
            {
                const auto* modReloaded = hasJson ? Field(&detailJson, S("moduleReloaded")) : nullptr;
                SStr_Copy(dst.Headline,
                    modReloaded && Json::AsBool(modReloaded) ? S("Hot-reloaded module") : S("Reloaded app in place"));
            }
            else if (Is(verb, S("type")))
            {
                if (argCount >= 2)
                    SStr_Format(dst.Headline, 160, S("%s \"%s\""), args[0], args[1]);
                else joinArgs(0);
            }
            else if (Is(verb, S("key")))
            {
                if (actionArg) SStr_Copy(dst.Headline, actionArg);
                else joinArgs(0);
            }
            else if (Is(verb, S("resize")))
            {
                if (hasJson && Field(&detailJson, S("width")) && Field(&detailJson, S("height")))
                    SStr_Format(dst.Headline, 160, S("%u x %u"),
                        Json::AsUInt(Field(&detailJson, S("width"))), Json::AsUInt(Field(&detailJson, S("height"))));
                else joinArgs(0);
            }
            else if (Is(verb, S("prefer")))
            {
                if (argCount >= 2) SStr_Format(dst.Headline, 160, S("%s = %s"), args[0], args[1]);
                else if (hasJson && Json::IsObject(&detailJson))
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
                else if (hasJson && Field(&detailJson, S("frames")))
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
                const auto* running = hasJson ? Field(&detailJson, S("running")) : nullptr;
                const SChar* app = hasJson ? StringField(&detailJson, S("app")) : nullptr;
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

        void FreeAllEntryDetails(ViewerState* state)
        {
            for (u32 i = 0; i < c_maxLogEntries; ++i) FreeOwnedText(&state->Entries[i].RawDetail);
        }

        void PushLogLine(ViewerState* state, const char* bytes, u32 length)
        {
            if (!length) return;
            Json::Value entry;
            if (!Protocol::Decode(state->ScratchArena, bytes, length, &entry) || !Json::IsObject(&entry)) return;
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

            if (errorCode && errorCode[0])
            {
                const u32 extra = parsedOk && Json::IsObject(&parsedDetail) ? parsedDetail.ObjectValue.Count : 1u;
                Json::Value errObj = Json::MakeObject(state->ScratchArena, extra + 1u);
                Json::ObjectSet(state->ScratchArena, &errObj, S("code"),
                    Json::MakeString(state->ScratchArena, errorCode));
                if (parsedOk && Json::IsObject(&parsedDetail))
                {
                    for (u32 i = 0; i < parsedDetail.ObjectValue.Count; ++i)
                        Json::ObjectSet(state->ScratchArena, &errObj,
                            parsedDetail.ObjectValue.Members[i].Key,
                            parsedDetail.ObjectValue.Members[i].Value);
                }
                else if (parsedOk)
                {
                    Json::ObjectSet(state->ScratchArena, &errObj, S("details"), parsedDetail);
                }
                else if (detailText[0])
                {
                    Json::ObjectSet(state->ScratchArena, &errObj, S("details"),
                        Json::MakeString(state->ScratchArena, detailText));
                }
                SetOwnedText(&dst.RawDetail, Json::Serialize(state->ScratchArena, errObj, true));
            }
            else if (detailText[0])
            {
                if (parsedOk)
                    SetOwnedText(&dst.RawDetail, Json::Serialize(state->ScratchArena, parsedDetail, true));
                else
                    SetOwnedText(&dst.RawDetail, detailText);
            }
            const bool startsRun = FormatHumanEntry(state->ScratchArena, dst, cmdText, parsedDetail, parsedOk);
            const bool frameReset = dst.Frame > 0 && state->LastLoggedFrame > 0 && dst.Frame < state->LastLoggedFrame;
            if ((startsRun || frameReset) && state->EntryCount > 1)
            {
                RunMeta& prevMeta = state->Runs[state->CurrentRun % c_maxLogEntries];
                if (prevMeta.RunIndex == state->CurrentRun && !prevMeta.UserToggled)
                    UI::Accordion::SetExpanded(state->RunsAccordion, state->CurrentRun, false);
                ++state->CurrentRun;
            }
            dst.RunIndex = state->CurrentRun;
            RunMeta& curMeta = state->Runs[dst.RunIndex % c_maxLogEntries];
            if (curMeta.RunIndex != dst.RunIndex)
            {
                curMeta = {};
                curMeta.RunIndex = dst.RunIndex;
                UI::Accordion::SetExpanded(state->RunsAccordion, dst.RunIndex, true);
            }
            if (dst.Frame > 0) state->LastLoggedFrame = dst.Frame;
        }

        void PushLogLineCb(const char* bytes, u32 length, void* user)
        {
            PushLogLine(static_cast<ViewerState*>(user), bytes, length);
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
            if (state->RunsAccordion) UI::Accordion::ReleaseState(state->RunsAccordion);
            state->RunsAccordion = UI::Accordion::MakeState();
            state->CurrentRun = 1;
            state->LastLoggedFrame = 0;
            if (resetOffset) state->LogOffset = 0;
        }

        void FormatShortScope(const SChar* scope, SChar* out, u32 capacity)
        {
            if (!capacity) return;
            out[0] = 0;
            if (!scope || !scope[0]) return;
            u32 end = SStr_Length(scope);
            while (end > 1 && (scope[end - 1] == u'/' || scope[end - 1] == u'\\')) --end;
            u32 slashes = 0;
            u32 start = end;
            while (start > 0)
            {
                const SChar c = scope[start - 1];
                if ((c == u'/' || c == u'\\') && ++slashes == 2) break;
                --start;
            }
            const u32 len = end - start;
            SStr_CopyCounted(out, capacity, scope + start, len < capacity ? len : capacity - 1);
            for (SChar* c = out; *c; ++c)
                if (*c == u'\\') *c = u'/';
        }

        void RefreshSessions(ViewerState* state)
        {
            SArena_Reset(state->ScratchArena);
            state->SessionCount = ListActiveSessions(state->ScratchArena, state->Sessions, c_maxSessions);
            state->LastSessionScanUs = Time::GetTickCountUs();
        }

        void RefreshSessionMetadata(ViewerState* state)
        {
            if (!state->SessionFilePath[0])
            {
                state->AppAlive = false;
                return;
            }
            SArena_Reset(state->ScratchArena);
            byte* data = nullptr;
            u64 size = 0;
            if (FileSystem::ReadEntireFile(state->SessionFilePath, state->ScratchArena, &data, &size, 1 << 20))
            {
                Json::Value value;
                if (Protocol::Decode(state->ScratchArena, (const char*)data, (u32)size, &value) && Json::IsObject(&value))
                {
                    const SChar* app = StringField(&value, S("app"));
                    if (app && app[0]) SStr_Copy(state->AppName, app);
                    const auto* pid = Field(&value, S("pid"));
                    state->AppPid = pid && Json::IsNumber(pid) ? (u64)Json::AsNumber(pid) : 0;
                }
            }
            state->AppAlive = state->AppPid != 0 && ProcessAlive(state->AppPid);
        }

        void AttachSession(ViewerState* state, const ActiveSession& session)
        {
            if (!session.Prefix[0]) return;
            if (state->Attached && !SStr_CompareIgnoreCaseAscii(state->LivePrefix, session.Prefix)) return;

            if (Image::IsValid(state->FrameImage)) Image::Release(&state->FrameImage);
            state->FrameNumber = 0;
            state->Width = 0;
            state->Height = 0;
            state->Scale = 1.0f;
            state->AppDark = true;
            state->AppPid = session.Pid;
            SStr_Copy(state->SessionName, session.Name);
            SStr_Copy(state->AppName, session.App);
            ClearLog(state, true);

            {
                std::lock_guard<std::mutex> guard(state->Lock);
                SStr_Copy(state->LivePrefix, session.Prefix);
                SStr_Format(state->LogPath, S("%s.log"), session.Prefix);
                SStr_Format(state->SessionFilePath, S("%s.json"), session.Prefix);
                state->Subscriber.Open(state->LivePrefix);
                state->Attached = true;
                ++state->SwitchGeneration;
            }

            LoadInitialLog(state);
            RefreshSessionMetadata(state);
            state->Dirty.store(true, std::memory_order_release);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void OnWake(void*)
        {
            if (!g_view || g_view->Stop.load(std::memory_order_acquire)) return;
            g_view->Dirty.store(true, std::memory_order_release);
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void WatcherLoop(ViewerState* state)
        {
            u32 seenGeneration = 0;
            u32 lastSeq = 0;
            u64 lastLogSize = 0;
            u64 lastHeartbeatUs = 0;
            u64 lastAliveCheckUs = 0;

            while (!state->Stop.load(std::memory_order_acquire))
            {
                const u64 nowUs = Time::GetTickCountUs();
                bool changed = false;

                {
                    std::lock_guard<std::mutex> guard(state->Lock);
                    if (state->SwitchGeneration != seenGeneration)
                    {
                        seenGeneration = state->SwitchGeneration;
                        lastSeq = 0;
                        lastLogSize = state->LogPath[0] ? FileSystem::GetSize(state->LogPath) : 0;
                        lastHeartbeatUs = 0;
                        changed = true;
                    }
                    if (state->Attached)
                    {
                        if (!lastHeartbeatUs || nowUs - lastHeartbeatUs >= 250000ull)
                        {
                            state->Subscriber.TouchHeartbeat(nowUs);
                            lastHeartbeatUs = nowUs;
                        }
                        const u32 seq = state->Subscriber.LatestSeq();
                        if (seq != lastSeq)
                        {
                            lastSeq = seq;
                            changed = true;
                        }
                        const u64 logSize = FileSystem::GetSize(state->LogPath);
                        if (logSize != lastLogSize)
                        {
                            lastLogSize = logSize;
                            changed = true;
                        }
                    }
                }

                if (!lastAliveCheckUs || nowUs - lastAliveCheckUs >= 1000000ull)
                {
                    lastAliveCheckUs = nowUs;
                    changed = true;
                }

                if (changed && state->Queue && !state->Stop.load(std::memory_order_acquire))
                {
                    EventQueue::Call(state->Queue, OnWake, nullptr);
                }

                Platform::Pause(8);
            }
        }

        void ViewInitialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g_view = new (SArena_AllocRaw(permanentArena, sizeof(ViewerState), alignof(ViewerState))) ViewerState();
            g_view->PixelArena = SArena_Create({ .Name = "viewer_pixels" });
            g_view->ScratchArena = SArena_Create({ .Name = "viewer_scratch" });
            g_view->RunsAccordion = UI::Accordion::MakeState();
            g_view->SessionMenu = UI::DropdownMenu::MakeState();
            g_view->Queue = EventQueue::Current();

            RefreshSessions(g_view);
            if (g_launch.LivePrefix[0])
            {
                ActiveSession target = {};
                SStr_Copy(target.Name, g_launch.SessionName);
                SStr_Copy(target.Prefix, g_launch.LivePrefix);
                AttachSession(g_view, target);
            }
            else if (g_view->SessionCount == 1)
            {
                AttachSession(g_view, g_view->Sessions[0]);
            }

            g_view->Watcher = std::thread(WatcherLoop, g_view);
        }

        void ViewBegin()
        {
            if (!g_view || !g_view->Dirty.exchange(false, std::memory_order_acq_rel)) return;

            if (g_view->Attached)
            {
                SArena_Reset(g_view->PixelArena);
                LiveFrame::Frame frame = {};
                bool gotFrame = false;
                {
                    std::lock_guard<std::mutex> guard(g_view->Lock);
                    gotFrame = g_view->Subscriber.Read(&frame, g_view->PixelArena);
                }
                if (gotFrame)
                {
                    Image::LoadOptions opts = {};
                    opts.ApplyOrientation = false;
                    opts.ManageColor = false;
                    opts.GenerateMipmaps = false;
                    opts.DiscardPixels = true;
                    const Image::LoadResult loaded = Image::LoadFromPixels(
                        frame.Width, frame.Height, frame.Stride, frame.Pixels, Image::PixelFormat::BGRA8Premultiplied, opts);
                    if (loaded.Succeeded())
                    {
                        if (Image::IsValid(g_view->FrameImage)) Image::Release(&g_view->FrameImage);
                        g_view->FrameImage = loaded.Image;
                        g_view->FrameNumber = frame.FrameNumber;
                        g_view->Width = frame.Width;
                        g_view->Height = frame.Height;
                        g_view->Scale = frame.Scale;
                        g_view->AppDark = frame.Dark;
                        g_view->AppPid = frame.Pid;
                    }
                }

                PollLog(g_view);
                RefreshSessionMetadata(g_view);
            }

            const u64 nowUs = Time::GetTickCountUs();
            if (!g_view->LastSessionScanUs || nowUs - g_view->LastSessionScanUs >= 1000000ull)
                RefreshSessions(g_view);
        }

        struct ViewerPalette
        {
            Color Surface;
            Color SurfaceRaised;
            Color Background;
            Color Border;
            Color BorderStrong;
            Color Accent;
            Color AccentSubtle;
            Color TextMuted;
            Color TextSecondary;
            Color Success;
            Color Danger;
            Color Warning;
            Color Info;
            Color DangerTint;
            Color SuccessTint;
            Color WarningTint;
            Color InfoTint;
        };

        ViewerPalette ReadPalette()
        {
            const Color danger = UI::Theme::GetColor(UI::Theme::ColorToken::Danger);
            const Color success = UI::Theme::GetColor(UI::Theme::ColorToken::Success);
            const Color warning = UI::Theme::GetColor(UI::Theme::ColorToken::Warning);
            const Color info = UI::Theme::GetColor(UI::Theme::ColorToken::Info);
            return {
                .Surface = UI::Theme::GetColor(UI::Theme::ColorToken::Surface),
                .SurfaceRaised = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised),
                .Background = UI::Theme::GetColor(UI::Theme::ColorToken::Background),
                .Border = UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle),
                .BorderStrong = UI::Theme::GetColor(UI::Theme::ColorToken::BorderStrong),
                .Accent = UI::Theme::GetColor(UI::Theme::ColorToken::Accent),
                .AccentSubtle = UI::Theme::GetColor(UI::Theme::ColorToken::AccentSubtle),
                .TextMuted = UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted),
                .TextSecondary = UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary),
                .Success = success,
                .Danger = danger,
                .Warning = warning,
                .Info = info,
                .DangerTint = Color(danger.R, danger.G, danger.B, 28),
                .SuccessTint = Color(success.R, success.G, success.B, 28),
                .WarningTint = Color(warning.R, warning.G, warning.B, 28),
                .InfoTint = Color(info.R, info.G, info.B, 28),
            };
        }

        bool MatchesFilter(const LogEntry& e, LogFilter filter)
        {
            if (filter == LogFilter::Errors) return e.Exit != 0;
            if (filter == LogFilter::Actions) return e.Category != LogCategory::Probe || e.Exit != 0;
            return true;
        }

        UI::ElementResult BuildAppBar(bool hasFrame, const ViewerPalette& p)
        {
            SChar title[192];
            if (g_view->Attached)
            {
                if (g_view->AppName[0]) SStr_Format(title, S("%s \u00b7 %s"), g_view->AppName, g_view->SessionName);
                else SStr_Format(title, S("Session \u00b7 %s"), g_view->SessionName);
            }
            else if (g_view->SessionCount > 0)
            {
                SStr_Format(title, S("Select session (%u)"), g_view->SessionCount);
            }
            else
            {
                SStr_Copy(title, S("LoopUI View"));
            }

            UI::ElementResult pickerBtn = {};
            UI::BeginAppBar(S("app_bar"));
            {
                UI::BeginButton(S("session_picker"),
                    UI::ButtonOptions{}
                        .Ghost()
                        .Small()
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    UI::Text(S("title"), Label(title));
                    UI::Icon(S("session_chevron"), Icons::Id::ChevronDownSmall,
                        UI::IconOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
                }
                pickerBtn = UI::EndButton();
                if (pickerBtn.Box) UI::AddAppBarControlArea(pickerBtn.Box->Geometry.BorderRect);
                if (pickerBtn.Activated())
                {
                    RefreshSessions(g_view);
                    UI::DropdownMenu::Open(g_view->SessionMenu);
                }

                if (g_view->Attached)
                {
                    const UI::Margin badgeMargin = UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::XS));
                    if (hasFrame && g_view->AppAlive)
                        UI::Badge(S("status_badge"), Label(S("Live")), UI::BadgeOptions{}.Accent().Small().Margin(badgeMargin));
                    else if (hasFrame)
                        UI::Badge(S("status_badge"), Label(S("Stopped")), UI::BadgeOptions{}.Neutral().Small().Margin(badgeMargin));
                    else
                        UI::Badge(S("status_badge"), Label(S("Waiting")), UI::BadgeOptions{}.Neutral().Small().Margin(badgeMargin));
                }
                UI::AppBarPlatformControls();
            }
            UI::EndAppBar();
            return pickerBtn;
        }

        void BuildSessionMenu(const UI::ElementResult& anchor)
        {
            UI::DropdownMenu::Begin(S("session_menu"), g_view->SessionMenu,
                UI::DropdownMenu::Params::FromResult(anchor),
                UI::DropdownMenu::Options{}.PanelMinWidth(UI::Sp(280)).PanelMaxHeight(UI::Sp(360)));
            {
                if (g_view->SessionCount == 0)
                {
                    UI::DropdownMenu::Item(S("no_sessions"), g_view->SessionMenu, Label(S("No active sessions")),
                        UI::DropdownMenu::ItemOptions{}.Disabled());
                }
                else
                {
                    for (u32 i = 0; i < g_view->SessionCount; ++i)
                    {
                        const ActiveSession& s = g_view->Sessions[i];
                        SChar itemId[32];
                        SStr_Format(itemId, S("session_%u"), i);
                        SChar shortScope[128];
                        FormatShortScope(s.Scope, shortScope, 128);
                        SChar label[320];
                        const SChar* app = s.App[0] ? s.App : S("App");
                        if (shortScope[0] && !s.CurrentScope)
                            SStr_Format(label, S("%s \u00b7 %s (%s)"), app, s.Name, shortScope);
                        else
                            SStr_Format(label, S("%s \u00b7 %s"), app, s.Name);
                        const bool active = g_view->Attached && !SStr_CompareIgnoreCaseAscii(g_view->LivePrefix, s.Prefix);
                        if (UI::DropdownMenu::Item(itemId, g_view->SessionMenu, Label(label),
                                UI::DropdownMenu::ItemOptions{}.Checked(active))
                                .Activated())
                        {
                            AttachSession(g_view, s);
                        }
                    }
                }
            }
            UI::DropdownMenu::End(g_view->SessionMenu);
        }

        constexpr u32 c_sidebarWidth = 420u;

        void BuildCanvas(const ViewerPalette& p)
        {
            const u16 canvasPad = UI::Sp(UI::Theme::Spacing::L);
            const Size32 win = UI::GetWindowSize();
            const u32 rawW = g_view->CanvasSize.Width
                ? g_view->CanvasSize.Width
                : (win.Width > c_sidebarWidth + (u32)canvasPad * 2u ? win.Width - c_sidebarWidth - (u32)canvasPad * 2u : 1u);
            const u32 rawH = g_view->CanvasSize.Height
                ? g_view->CanvasSize.Height
                : (win.Height > (u32)UI::AppBarHeight() + 32u + (u32)canvasPad * 2u
                    ? win.Height - (u32)UI::AppBarHeight() - 32u - (u32)canvasPad * 2u
                    : 1u);
            const u32 availW = rawW > 2u ? rawW - 2u : 1u;
            const u32 availH = rawH > 2u ? rawH - 2u : 1u;

            const bool hasImage = Image::IsValid(g_view->FrameImage) && g_view->Width && g_view->Height;
            const bool overflows = hasImage && !g_view->FitToWindow && (g_view->Width > availW || g_view->Height > availH);

            UI::Element& canvas = UI::BeginContainer(S("canvas"), UI::ElementOptions{}
                                                                      .Width(UI::SizeFill())
                                                                      .Height(UI::SizeFill())
                                                                      .JustifyContent(overflows ? UI::JustifyContent::Start : UI::JustifyContent::Center)
                                                                      .AlignItems(overflows ? UI::AlignItems::Start : UI::AlignItems::Center)
                                                                      .Padding(UI::Padding(canvasPad))
                                                                      .Overflow(g_view->FitToWindow ? UI::Overflow::Hidden : UI::Overflow::Scroll));
            {
                const Rect32 cr = canvas.Geometry.ContentRect;
                const i32 cw = cr.Right - cr.Left;
                const i32 ch = cr.Bottom - cr.Top;
                if (cw > 0 && ch > 0 && ((u32)cw != g_view->CanvasSize.Width || (u32)ch != g_view->CanvasSize.Height))
                {
                    g_view->CanvasSize = { (u32)cw, (u32)ch };
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                }
                if (hasImage)
                {
                    u32 innerW = g_view->Width;
                    u32 innerH = g_view->Height;
                    if (g_view->FitToWindow)
                    {
                        const f32 scaleX = (f32)availW / (f32)g_view->Width;
                        const f32 scaleY = (f32)availH / (f32)g_view->Height;
                        const f32 scale = scaleX < scaleY ? scaleX : scaleY;
                        innerW = (u32)((f32)g_view->Width * scale + 0.5f);
                        innerH = (u32)((f32)g_view->Height * scale + 0.5f);
                        if (innerW < 1u) innerW = 1u;
                        if (innerH < 1u) innerH = 1u;
                    }
                    const u16 boxW = (u16)(innerW + 2u > 65535u ? 65535u : innerW + 2u);
                    const u16 boxH = (u16)(innerH + 2u > 65535u ? 65535u : innerH + 2u);

                    UI::BeginContainer(S("frame_box"), UI::ElementOptions{}
                                                           .Width(UI::SizePixels(boxW))
                                                           .Height(UI::SizePixels(boxH))
                                                           .FlexShrink(0)
                                                           .Border(UI::Border(1))
                                                           .BorderColor(p.BorderStrong)
                                                           .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating)));
                    {
                        UI::Image(S("live_frame"), g_view->FrameImage,
                            UI::ImageOptions{}
                                .Width(UI::SizeFill())
                                .Height(UI::SizeFill())
                                .Fit(UI::ImageFit::Fill)
                                .Sampling(g_view->FitToWindow ? Image::Sampling::Linear : Image::Sampling::Nearest));
                    }
                    UI::EndContainer();
                }
                else if (!g_view->Attached && g_view->SessionCount > 0)
                {
                    UI::BeginContainer(S("picker_state"), UI::ElementOptions{}
                                                              .Width(UI::SizePixels(UI::Sp(460)))
                                                              .MaxWidth(UI::SizeFill())
                                                              .Column()
                                                              .Gap(UI::Sp(UI::Theme::Spacing::S)));
                    {
                        UI::Text(S("picker_title"), Label(S("Select a session to watch")),
                            UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Large)));
                        UI::Text(S("picker_hint"), Label(S("Choose an active session below, or switch anytime from the title bar.")),
                            UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));

                        for (u32 i = 0; i < g_view->SessionCount; ++i)
                        {
                            const ActiveSession& s = g_view->Sessions[i];
                            SChar shortScope[128];
                            FormatShortScope(s.Scope, shortScope, 128);

                            UI::BeginButton(UI::KeyedID(S("pick_session"), i),
                                UI::ButtonOptions{}
                                    .Outline()
                                    .Width(UI::SizeFill())
                                    .Height(UI::SizeFit())
                                    .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S), UI::Sp(UI::Theme::Spacing::M)))
                                    .Row()
                                    .AlignItems(UI::AlignItems::Center)
                                    .Gap(UI::Sp(UI::Theme::Spacing::S)));
                            {
                                UI::BeginContainer(S("pick_meta"), UI::ElementOptions{}
                                                                       .Width(UI::SizeFill())
                                                                       .Height(UI::SizeFit())
                                                                       .Column()
                                                                       .Gap(UI::Sp(2)));
                                {
                                    SChar nameLine[200];
                                    SStr_Format(nameLine, S("%s \u00b7 %s"), s.App[0] ? s.App : S("App"), s.Name);
                                    UI::Text(S("pick_name"), Label(nameLine),
                                        UI::TextOptions{}
                                            .TextWrap(UI::TextWrap::NoWrap)
                                            .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                    if (shortScope[0])
                                    {
                                        UI::Text(S("pick_scope"), Label(shortScope),
                                            UI::TextOptions{}
                                                .FontColor(p.TextMuted)
                                                .FontSize(UI::Em(UI::Theme::Type::Caption))
                                                .TextWrap(UI::TextWrap::NoWrap)
                                                .TextOverflow(Renderer::TextOverflow::Ellipsis));
                                    }
                                }
                                UI::EndContainer();

                                SChar pidText[32];
                                SStr_Format(pidText, S("PID %llu"), (unsigned long long)s.Pid);
                                UI::Badge(S("pick_pid"), Label(pidText), UI::BadgeOptions{}.Neutral().Small().FlexShrink(0));
                            }
                            if (UI::EndButton().Activated())
                            {
                                AttachSession(g_view, s);
                                break;
                            }
                        }
                    }
                    UI::EndContainer();
                }
                else
                {
                    SChar heading[128];
                    const SChar* hint = nullptr;
                    if (g_view->Attached)
                    {
                        SStr_Format(heading, S("Waiting for frames in session '%s'"), g_view->SessionName);
                        hint = S("Run `loopui start` in this session to view the live screen.");
                    }
                    else
                    {
                        SStr_Copy(heading, S("No active sessions"));
                        hint = S("Start an app with `loopui start` — active sessions appear here automatically.");
                    }
                    UI::BeginContainer(S("empty_state"), UI::ElementOptions{}
                                                             .Column()
                                                             .AlignItems(UI::AlignItems::Center)
                                                             .Gap(UI::Sp(UI::Theme::Spacing::S)));
                    {
                        UI::Text(S("empty_title"), Label(heading), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Large)));
                        UI::Text(S("empty_hint"), Label(hint),
                            UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
                    }
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
        }

        void BuildCodeBlock(const SChar* id, const SChar* heading, const SChar* code,
            const ViewerPalette& p, u16 maxHeight)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .Width(UI::SizeFill())
                                       .Height(UI::SizeFit())
                                       .Column()
                                       .Gap(UI::Sp(UI::Theme::Spacing::XXS)));
            {
                UI::Text(S("label"), Label(heading),
                    UI::TextOptions{}
                        .FontColor(p.TextMuted)
                        .FontSize(UI::Em(UI::Theme::Type::Caption)));

                UI::ElementOptions boxOpts = UI::ElementOptions{}
                                                 .Width(UI::SizeFill())
                                                 .Height(UI::SizeFit())
                                                 .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::S)))
                                                 .Border(UI::Border(1))
                                                 .BorderColor(p.Border)
                                                 .BorderRadius(UI::BorderRadius(4))
                                                 .BackgroundColor(p.Background);
                if (maxHeight) boxOpts.MaxHeight(UI::SizePixels(maxHeight)).Overflow(UI::Overflow::Scroll);

                UI::BeginContainer(S("box"), boxOpts);
                {
                    UI::RichText::Build(S("code"), Label(code), nullptr, 0,
                        UI::RichText::Options{}
                            .Selectable()
                            .Width(UI::SizeFill())
                            .TextWrap(UI::TextWrap::Wrap)
                            .FontFamily(UI::Theme::MonoFontFamily())
                            .FontColor(p.TextSecondary)
                            .FontSize(UI::Em(UI::Theme::Type::Caption)));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildLogEntry(LogEntry& e, u16 rowH, const UI::Padding& rowPad, const ViewerPalette& p)
        {
            const bool failed = e.Exit != 0;

            Color pillBg = p.SurfaceRaised;
            Color pillFg = p.TextSecondary;
            if (failed) { pillBg = p.DangerTint; pillFg = p.Danger; }
            else if (e.Category == LogCategory::Lifecycle) { pillBg = p.AccentSubtle; pillFg = p.Accent; }
            else if (e.Category == LogCategory::Input) { pillBg = p.InfoTint; pillFg = p.Info; }
            else if (e.Category == LogCategory::State) { pillBg = p.WarningTint; pillFg = p.Warning; }
            else if (e.Category == LogCategory::Assert) { pillBg = p.SuccessTint; pillFg = p.Success; }

            UI::BeginContainer(S("row_wrap"), e.Id, UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizeFit())
                                                        .FlexShrink(0)
                                                        .Column()
                                                        .Gap(UI::Sp(UI::Theme::Spacing::XS)));
            {
                UI::BeginButton(UI::KeyedID(S("row"), e.Id),
                    UI::ButtonOptions{}
                        .Outline()
                        .Small()
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(rowH))
                        .MinHeight(UI::SizePixels(rowH))
                        .FlexShrink(0)
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .JustifyContent(UI::JustifyContent::Start)
                        .Gap(UI::Sp(UI::Theme::Spacing::S))
                        .Padding(rowPad));
                {
                    UI::Badge(S("verb"), Label(e.Verb),
                        UI::BadgeOptions{}
                            .Small()
                            .FlexShrink(0)
                            .BackgroundColor(pillBg)
                            .FontColor(pillFg));

                    UI::Text(S("headline"), Label(e.Headline),
                        UI::TextOptions{}
                            .Width(UI::SizeFill())
                            .TextWrap(UI::TextWrap::NoWrap)
                            .TextOverflow(Renderer::TextOverflow::Ellipsis)
                            .FontSize(UI::Em(UI::Theme::Type::Small)));

                    if (e.Frame)
                    {
                        SChar fr[24];
                        SStr_Format(fr, S("Frame %u"), e.Frame);
                        UI::Text(S("frame"), Label(fr),
                            UI::TextOptions{}
                                .FlexShrink(0)
                                .FontColor(p.TextMuted)
                                .FontSize(UI::Em(UI::Theme::Type::Caption)));
                    }
                    SChar tm[24];
                    SStr_Format(tm, S("T: %s"), e.Time);
                    UI::Text(S("time"), Label(tm),
                        UI::TextOptions{}
                            .FlexShrink(0)
                            .FontColor(p.TextMuted)
                            .FontSize(UI::Em(UI::Theme::Type::Caption)));
                }
                if (UI::EndButton().Activated())
                {
                    e.Expanded = !e.Expanded;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }

                if (e.Expanded)
                {
                    const bool hasDetail = e.RawDetail && e.RawDetail[0];
                    SChar inputText[204];
                    SStr_Format(inputText, S("$ %s"), e.RawCommand);

                    UI::BeginContainer(S("detail"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizeFit())
                                                        .Column()
                                                        .Gap(UI::Sp(UI::Theme::Spacing::XS))
                                                        .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XXS), 0, UI::Sp(UI::Theme::Spacing::XS), 0)));
                    {
                        if (e.Subtitle[0])
                        {
                            UI::Text(S("subtitle"), Label(e.Subtitle),
                                UI::TextOptions{}
                                    .Width(UI::SizeFill())
                                    .TextWrap(UI::TextWrap::Wrap)
                                    .FontColor(p.TextSecondary)
                                    .FontSize(UI::Em(UI::Theme::Type::Caption)));
                        }
                        BuildCodeBlock(S("command_block"), S("Command"), inputText, p, 0);
                        if (hasDetail)
                            BuildCodeBlock(S("result_block"), failed ? S("Error") : S("Result"), e.RawDetail, p, UI::Sp(300));
                    }
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
        }

        void BuildActivitySidebar(const ViewerPalette& p)
        {
            u32 errorCount = 0;
            u32 visibleCount = 0;
            for (u32 n = 0; n < g_view->EntryCount; ++n)
            {
                const LogEntry& e = g_view->Entries[(g_view->EntryHead + n) % c_maxLogEntries];
                if (e.Exit != 0) ++errorCount;
                if (MatchesFilter(e, g_view->Filter)) ++visibleCount;
            }

            UI::BeginContainer(S("log_panel"), UI::ElementOptions{}
                                                   .Width(UI::SizePixels((u16)c_sidebarWidth))
                                                   .Height(UI::SizeFill())
                                                   .Column()
                                                   .BackgroundColor(p.Surface)
                                                   .Border(UI::Border(0, 0, 0, 1))
                                                   .BorderColor(p.Border));
            {
                UI::BeginContainer(S("log_header"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizeFit())
                                                        .Row()
                                                        .AlignItems(UI::AlignItems::Center)
                                                        .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                        .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S), UI::Sp(UI::Theme::Spacing::M)))
                                                        .Border(UI::Border(0, 0, 1, 0))
                                                        .BorderColor(p.Border));
                {
                    SChar hdr[64];
                    if (visibleCount != g_view->EntryCount)
                        SStr_Format(hdr, S("Activity (%u / %u)"), visibleCount, g_view->EntryCount);
                    else
                        SStr_Format(hdr, S("Activity (%u)"), g_view->EntryCount);
                    UI::Text(S("log_title"), Label(hdr));

                    UI::BeginContainer(S("log_hdr_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
                    UI::EndContainer();

                    if (g_view->EntryCount > 0
                        && UI::Button(S("log_clear"), Label(S("Clear")), UI::ButtonOptions{}.Ghost().Small()).Activated())
                    {
                        ClearLog(g_view, false);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("log_filters"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .Height(UI::SizeFit())
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::M)))
                                                         .Border(UI::Border(0, 0, 1, 0))
                                                         .BorderColor(p.Border));
                {
                    SChar errLabel[32];
                    if (errorCount) SStr_Format(errLabel, S("Errors (%u)"), errorCount);
                    else SStr_Copy(errLabel, S("Errors"));
                    UI::SegmentedButtonItem filterItems[3] = {
                        { Label(S("All")), {} },
                        { Label(S("Actions")), {} },
                        { Label(errLabel), {} },
                    };
                    const i32 picked = UI::SegmentedButton(S("log_filter"), filterItems, 3, (i32)g_view->Filter,
                        UI::SegmentedButtonOptions{}.Small())
                                           .ClickedIndex;
                    if (picked >= 0)
                    {
                        g_view->Filter = (LogFilter)picked;
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("log_list"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Height(UI::SizeFill())
                                                      .Column()
                                                      .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::S)))
                                                      .Overflow(UI::Overflow::Scroll));
                {
                    if (visibleCount == 0)
                    {
                        const SChar* emptyMsg = g_view->Filter == LogFilter::Errors ? S("No errors")
                            : g_view->Filter == LogFilter::Actions ? S("No actions yet")
                            : S("No activity yet");
                        UI::BeginContainer(S("log_empty"), UI::ElementOptions{}
                                                               .Width(UI::SizeFill())
                                                               .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::L)))
                                                               .AlignItems(UI::AlignItems::Center));
                        {
                            UI::Text(S("log_empty_text"), Label(emptyMsg),
                                UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
                        }
                        UI::EndContainer();
                    }
                    else
                    {
                        const u16 rowH = UI::Sp(34);
                        const UI::Padding rowPad = UI::Padding(0, UI::Sp(UI::Theme::Spacing::S));
                        UI::Accordion::Begin(S("runs_acc"), g_view->RunsAccordion,
                            UI::Accordion::Options{}
                                .AllowMultiple()
                                .Bare()
                                .Dividers(true)
                                .Small()
                                .Content(UI::ElementOptions{}
                                             .Column()
                                             .Gap(UI::Sp(UI::Theme::Spacing::XS))
                                             .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), 0, UI::Sp(UI::Theme::Spacing::S), 0))));
                        {
                            for (u32 n = 0; n < g_view->EntryCount;)
                            {
                                const u32 firstIdx = (g_view->EntryHead + g_view->EntryCount - 1 - n) % c_maxLogEntries;
                                const u32 runIdx = g_view->Entries[firstIdx].RunIndex;
                                u32 end = n;
                                u32 runVisible = 0;
                                u32 runErrors = 0;
                                while (end < g_view->EntryCount)
                                {
                                    const u32 candIdx = (g_view->EntryHead + g_view->EntryCount - 1 - end) % c_maxLogEntries;
                                    const LogEntry& candidate = g_view->Entries[candIdx];
                                    if (candidate.RunIndex != runIdx) break;
                                    if (MatchesFilter(candidate, g_view->Filter))
                                    {
                                        ++runVisible;
                                        if (candidate.Exit != 0) ++runErrors;
                                    }
                                    ++end;
                                }
                                if (runVisible == 0)
                                {
                                    n = end;
                                    continue;
                                }

                                RunMeta& meta = g_view->Runs[runIdx % c_maxLogEntries];

                                UI::Accordion::BeginHeader(g_view->RunsAccordion, (u64)runIdx,
                                    UI::Accordion::ItemOptions{}
                                        .Height(UI::SizePixels(rowH))
                                        .MinHeight(UI::SizePixels(rowH))
                                        .Padding(rowPad));
                                {
                                    SChar runTitle[48];
                                    if (runIdx == g_view->CurrentRun) SStr_Copy(runTitle, S("Current run"));
                                    else SStr_Format(runTitle, S("Run %u"), runIdx);
                                    UI::Text(S("run_title"), Label(runTitle),
                                        UI::TextOptions{}.FontColor(p.TextSecondary).FontSize(UI::Em(UI::Theme::Type::Small)).FlexShrink(0));

                                    UI::BeginContainer(S("run_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
                                    UI::EndContainer();

                                    if (runErrors > 0)
                                    {
                                        SChar errText[24];
                                        SStr_Format(errText, S("%u err"), runErrors);
                                        UI::Badge(S("run_err"), Label(errText), UI::BadgeOptions{}.Danger().Small());
                                    }
                                    UI::Accordion::Chevron(g_view->RunsAccordion);
                                }
                                if (UI::Accordion::EndHeader(g_view->RunsAccordion))
                                {
                                    for (u32 k = n; k < end; ++k)
                                    {
                                        const u32 idx = (g_view->EntryHead + g_view->EntryCount - 1 - k) % c_maxLogEntries;
                                        LogEntry& e = g_view->Entries[idx];
                                        if (MatchesFilter(e, g_view->Filter)) BuildLogEntry(e, rowH, rowPad, p);
                                    }
                                }
                                if (UI::Accordion::EndItem(g_view->RunsAccordion).Toggled)
                                {
                                    if (meta.RunIndex != runIdx)
                                    {
                                        meta = {};
                                        meta.RunIndex = runIdx;
                                    }
                                    meta.UserToggled = true;
                                }
                                n = end;
                            }
                        }
                        UI::Accordion::End(g_view->RunsAccordion);
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildFooter(bool hasFrame, const ViewerPalette& p)
        {
            UI::BeginStatusBar(S("footer"), UI::StatusBarOptions{}.Small());
            {
                UI::BeginContainer(S("footer_left"), UI::ElementOptions{}
                                                         .Width(UI::SizeFill())
                                                         .Height(UI::SizeFit())
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .Gap(UI::Sp(UI::Theme::Spacing::S)));
                {
                    if (hasFrame)
                    {
                        SChar info[96];
                        SStr_Format(info, S("Frame %u \u00b7 %s"),
                            g_view->FrameNumber, g_view->AppDark ? S("dark") : S("light"));
                        UI::StatusBarText(S("frame_info"), Label(info));
                    }
                    else if (g_view->Attached)
                    {
                        SChar waiting[128];
                        SStr_Format(waiting, S("Session '%s'"), g_view->SessionName);
                        UI::StatusBarText(S("frame_info"), Label(waiting), UI::TextOptions{}.FontColor(p.TextMuted));
                    }
                    else
                    {
                        UI::StatusBarText(S("frame_info"), Label(S("No session selected")), UI::TextOptions{}.FontColor(p.TextMuted));
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("footer_center"), UI::ElementOptions{}
                                                           .Width(UI::SizeFit())
                                                           .Height(UI::SizeFit())
                                                           .FlexShrink(0)
                                                           .Row()
                                                           .AlignItems(UI::AlignItems::Center)
                                                           .Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    const UI::ButtonOptions zoomOpts = UI::ButtonOptions{}
                                                           .Secondary()
                                                           .Small()
                                                           .FontSize(UI::Em(UI::Theme::Type::Small));
                    const u16 footerBtnH = UI::IconButtonExtent(Icons::Id::FitPage, zoomOpts);

                    if (hasFrame)
                    {
                        const u32 logicalW = g_view->Scale > 0.0f ? (u32)(g_view->Width / g_view->Scale + 0.5f) : g_view->Width;
                        const u32 logicalH = g_view->Scale > 0.0f ? (u32)(g_view->Height / g_view->Scale + 0.5f) : g_view->Height;
                        SChar res[64];
                        SStr_Format(res, S("%ux%u @%.2gx"), logicalW, logicalH, g_view->Scale);
                        UI::Button(S("res_badge"), Label(res),
                            UI::ButtonOptions{}
                                .Secondary()
                                .Small()
                                .FontSize(UI::Em(UI::Theme::Type::Small))
                                .Height(UI::SizePixels(footerBtnH))
                                .Clickable(false)
                                .Hoverable(false)
                                .KeyboardFocusable(false));
                    }

                    const UI::IconButtonResult zoomBtn = UI::IconButton(S("zoom_toggle"), Icons::Id::FitPage, zoomOpts);
                    UI::Tooltip(S("zoom_tip"), zoomBtn,
                        Label(g_view->FitToWindow ? S("Zoom to 1:1") : S("Fit to window")),
                        UI::TooltipOptions{}.Top());
                    if (zoomBtn.Activated())
                    {
                        g_view->FitToWindow = !g_view->FitToWindow;
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("footer_right"), UI::ElementOptions{}.Width(UI::SizeFill()));
                UI::EndContainer();
            }
            UI::EndStatusBar();
        }

        void ViewBuild()
        {
            const bool hasFrame = Image::IsValid(g_view->FrameImage);
            const ViewerPalette p = ReadPalette();

            const UI::ElementResult pickerBtn = BuildAppBar(hasFrame, p);
            BuildSessionMenu(pickerBtn);

            UI::BeginContainer(S("root"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .Height(UI::SizeFill())
                                              .Column()
                                              .Padding(UI::Padding(UI::AppBarHeight(), 0, 0, 0))
                                              .BackgroundColor(p.Background));
            {
                UI::BeginContainer(S("body"), UI::ElementOptions{}
                                                  .Width(UI::SizeFill())
                                                  .Height(UI::SizeFill())
                                                  .Row());
                {
                    BuildCanvas(p);
                    BuildActivitySidebar(p);
                }
                UI::EndContainer();

                BuildFooter(hasFrame, p);
            }
            UI::EndContainer();
        }

        void ViewShutdown()
        {
            if (!g_view) return;
            g_view->Stop.store(true, std::memory_order_release);
            if (g_view->Watcher.joinable()) g_view->Watcher.join();
            if (Image::IsValid(g_view->FrameImage)) Image::Release(&g_view->FrameImage);
            g_view->Subscriber.Close();
            FreeAllEntryDetails(g_view);
            UI::Accordion::ReleaseState(g_view->RunsAccordion);
            g_view->RunsAccordion = nullptr;
            UI::DropdownMenu::ReleaseState(g_view->SessionMenu);
            g_view->SessionMenu = nullptr;
            SArena_Release(g_view->PixelArena);
            SArena_Release(g_view->ScratchArena);
            g_view->~ViewerState();
            g_view = nullptr;
        }
    }

    int View(const Platform::Arguments& arguments)
    {
        Reset();
        i64 tail = 0;
        if (!Parse(arguments, Bit(OTail), 0, 0)
            || !OptionInteger(OTail, 0, (i64)c_maxLogEntries, 50, &tail, S("--tail takes an entry count from 0 to 200.")))
            return Usage();

        g_launch = {};
        g_launch.InitialTail = (u32)tail;
        if (g_session.Name && g_session.Name[0])
        {
            SStr_Copy(g_launch.SessionName, g_session.Name);
            if (!SessionFile(g_session.Name, S(""), g_launch.LivePrefix))
            {
                FailTransport(S("session_failed"));
                return Emit(0);
            }
        }

        Host::Config config = {};
        config.AppName = S("LoopUI View");
        config.LogName = S("loopui-view");
        config.Initialize = ViewInitialize;
        config.Begin = ViewBegin;
        config.Build = ViewBuild;
        config.Shutdown = ViewShutdown;
        return Host::RunWindow(config);
    }
}
