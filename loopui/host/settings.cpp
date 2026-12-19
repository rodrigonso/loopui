#include "loopui/pch.h"
#include "loopui/host/settings_internal.h"
#include "loopui/core/json.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/runtime/tasks.h"

namespace Host::Settings
{
    namespace
    {
        constexpr u32 c_maxRegisteredSections = 16;
        constexpr u64 c_maxSettingsBytes = 16ull * 1024 * 1024;

        struct Snapshot
        {
            SArena* Storage = nullptr;
            const char* Data = nullptr;
            u32 Length = 0;
            bool Written = false;

            void Write(const SChar* path)
            {
                Written = FileSystem::WriteEntireFileAtomic(path, Data, Length);
                if (!Written) Log::Warn(S("Settings: failed to save '%s'"), path);
            }

            void Release()
            {
                SArena_Release(Storage);
                *this = {};
            }
        };
    }

    struct Internal::State
    {
        SChar Path[FileSystem::MaxPathLength] = {};
        Json::Value LoadedRoot = {};
        bool SaveAfterInitialization = false;
        bool ShuttingDown = false;
        Tasks::Handle Writer = Tasks::InvalidHandle;
        Snapshot Active;
        Snapshot Pending;
        u32 SaveSuppressionDepth = 0;
        Section Sections[c_maxRegisteredSections] = {};
        u32 SectionCount = 0;
    };

    namespace
    {
        thread_local Internal::State* g_settings = nullptr;

        void RequireFrameThread()
        {
            S_FAIL_IF(!g_settings, S("Settings require a context's frame thread"));
        }

        bool ResolveSettingsPath(Internal::State* settings, const SChar* appDataDirectory)
        {
            if (!appDataDirectory || appDataDirectory[0] == u'\0') return false;
            return FileSystem::JoinPath(appDataDirectory, S("config.json"), settings->Path, FileSystem::MaxPathLength);
        }

        enum class FileState : u8
        {
            Missing,
            Loaded,
            Unreadable,
            Invalid
        };

        FileState ParseSettingsFile(SArena* arena, SArena* scratch, const SChar* path, Json::Value* out)
        {
            byte* rawBytes = nullptr;
            u64 byteCount = 0;
            if (!FileSystem::ReadEntireFile(path, scratch, &rawBytes, &byteCount, c_maxSettingsBytes))
            {
                return FileSystem::GetSize(path) > c_maxSettingsBytes ? FileState::Invalid : FileState::Unreadable;
            }

            u32 utf8Length = (u32)byteCount;
            u32 wideLength = SStr_FromUtf8((const char*)rawBytes, utf8Length, nullptr, 0);
            if (wideLength == 0) return FileState::Missing;

            SChar* wideText = SArena_PushArrayRaw<SChar>(scratch, (size_t)wideLength + 1);
            SStr_FromUtf8((const char*)rawBytes, utf8Length, wideText, wideLength);
            wideText[wideLength] = u'\0';

            bool parseOk = false;
            Json::Value root = Json::Parse(arena, wideText, wideLength, &parseOk);
            if (!parseOk || !Json::IsObject(&root)) return FileState::Invalid;

            *out = root;
            return FileState::Loaded;
        }

        // The file and its UTF-16 copy are needed only while parsing, which copies what it keeps
        // into the arena.
        FileState ReadSettingsFile(SArena* arena, const SChar* path, Json::Value* out)
        {
            if (!FileSystem::Exists(path)) return FileState::Missing;
            const SArenaTemp scratch = SArena_BeginScratch(arena);
            const FileState state = ParseSettingsFile(arena, scratch.Arena, path, out);
            SArena_EndScratch(scratch);
            return state;
        }

        void WriteActive(void* user)
        {
            auto* settings = (Internal::State*)user;
            settings->Active.Write(settings->Path);
        }

        // Called on the frame thread, both to start the first write and on each completion.
        void AdvanceWriter(void* user)
        {
            auto* settings = (Internal::State*)user;
            settings->Writer = Tasks::InvalidHandle;
            settings->Active.Release();
            if (!settings->Pending.Storage) return;

            settings->Active = settings->Pending;
            settings->Pending = {};
            settings->Writer = Tasks::Submit(WriteActive, AdvanceWriter, settings);
            if (Tasks::IsValid(settings->Writer)) return;

            Log::Warn(S("Settings: could not schedule a write; saving '%s' synchronously"), settings->Path);
            WriteActive(settings);
            settings->Active.Release();
        }

        void StopWriter(bool flush)
        {
            if (!Tasks::IsValid(g_settings->Writer)) return;
            // Cancel joins a running write but can also prevent it from starting.
            Tasks::Cancel(g_settings->Writer);
            g_settings->Writer = Tasks::InvalidHandle;
            auto& latest = g_settings->Pending.Storage ? g_settings->Pending : g_settings->Active;
            if (flush && !latest.Written) latest.Write(g_settings->Path);
            g_settings->Active.Release();
            g_settings->Pending.Release();
        }

        bool WriteJsonFile(SArena* arena, const Json::Value& root, bool deferred)
        {
            const SChar* json = Json::Serialize(arena, root, true);
            if (!json) return false;

            const u32 jsonLength = SStr_Length(json);
            const u32 utf8Length = SStr_ToUtf8(json, jsonLength, nullptr, 0);
            if (utf8Length == 0) return false;

            // Section callbacks and JSON belong to the frame thread. Only the bytes cross threads.
            if (deferred) g_settings->Pending.Release();
            SArena* storage = deferred ? SArena_Create({ .Name = "settings write", .Reserve = utf8Length }) : arena;
            char* utf8 = SArena_PushArrayRaw<char>(storage, utf8Length);
            SStr_ToUtf8(json, jsonLength, utf8, utf8Length);
            if (!deferred)
            {
                StopWriter(false);
                return FileSystem::WriteEntireFileAtomic(g_settings->Path, utf8, utf8Length);
            }
            g_settings->Pending = { storage, utf8, utf8Length };
            if (!Tasks::IsValid(g_settings->Writer)) AdvanceWriter(g_settings);
            return true;
        }

        bool IsRegistered(const SChar* name)
        {
            for (u32 i = 0; i < g_settings->SectionCount; i++)
                if (SStr_Compare(g_settings->Sections[i].Name, name) == 0) return true;
            return false;
        }

        bool SetAside(const SChar* path, SChar* asidePath, u32 capacity)
        {
            SChar directory[FileSystem::MaxPathLength];
            SStr_Copy(directory, path);
            for (u32 i = SStr_Length(directory); i > 0; --i)
            {
                if (directory[i - 1] != u'/' && directory[i - 1] != u'\\') continue;
                directory[i - 1] = 0;
                break;
            }
            for (u32 n = 1; n <= 99; n++)
            {
                SChar name[40];
                if (n == 1) SStr_Copy(name, S("config.unreadable.json"));
                else SStr_Format(name, S("config.unreadable-%u.json"), n);
                if (!FileSystem::JoinPath(directory, name, asidePath, capacity)) return false;
                if (FileSystem::Exists(asidePath)) continue;
                return FileSystem::RenameFile(path, asidePath);
            }
            return false;
        }
    }

    Internal::State* Internal::Create(SArena* permanentArena, const SChar* appDataDirectory)
    {
        State* settings = SArena_Push<State>(permanentArena);
        if (!ResolveSettingsPath(settings, appDataDirectory)) return settings;

        const FileState state = ReadSettingsFile(permanentArena, settings->Path, &settings->LoadedRoot);
        if (state == FileState::Unreadable)
        {
            Log::Error(S("Settings: '%s' could not be read; settings won't be saved, so it isn't overwritten"), settings->Path);
            settings->Path[0] = u'\0';
        }
        else if (state == FileState::Invalid)
        {
            SChar aside[FileSystem::MaxPathLength];
            if (SetAside(settings->Path, aside, FileSystem::MaxPathLength))
            {
                Log::Warn(S("Settings: '%s' isn't valid settings; moved it to '%s' and started from defaults"), settings->Path, aside);
            }
            else
            {
                Log::Error(
                    S("Settings: '%s' isn't valid settings and couldn't be moved aside; settings won't be saved, so it isn't overwritten"),
                    settings->Path);
                settings->Path[0] = u'\0';
            }
        }
        return settings;
    }

    void Internal::Bind(State* settings) { g_settings = settings; }

    void Internal::CompleteInitialization()
    {
        if (!g_settings->SaveAfterInitialization) return;
        g_settings->SaveAfterInitialization = false;
        Save();
    }

    void RequestSaveAfterInitialization()
    {
        RequireFrameThread();
        g_settings->SaveAfterInitialization = true;
    }

    void RegisterSection(const Section& section)
    {
        RequireFrameThread();
        if (!section.Name || !section.Save)
        {
            Log::Info(S("Settings: registered sections require a name and save callback"));
            return;
        }

        if (IsRegistered(section.Name))
        {
            Log::Error(S("Settings: section '%s' is already registered; ignoring the second registration"), section.Name);
            return;
        }

        if (g_settings->SectionCount >= c_maxRegisteredSections)
        {
            Log::Error(S("Settings: cannot register section '%s'; %u sections are the most, so it won't be saved"), section.Name,
                c_maxRegisteredSections);
            return;
        }

        g_settings->Sections[g_settings->SectionCount++] = section;
        if (section.Load)
        {
            ++g_settings->SaveSuppressionDepth;
            section.Load(Json::Get(&g_settings->LoadedRoot, section.Name), section.UserData);
            --g_settings->SaveSuppressionDepth;
        }
    }

    void Internal::SaveSections(bool deferred)
    {
        RequireFrameThread();
        if (g_settings->SaveSuppressionDepth || !g_settings->Path[0]) return;

        const SArenaTemp scratch = SArena_BeginScratch();
        Json::Value root = Json::MakeObject(scratch.Arena, g_settings->SectionCount);

        for (u32 i = 0; i < g_settings->SectionCount; i++)
        {
            Section& section = g_settings->Sections[i];
            Json::ObjectSet(scratch.Arena, &root, section.Name, section.Save(scratch.Arena, section.UserData));
        }

        const Json::Value& loaded = g_settings->LoadedRoot;
        for (u32 i = 0; Json::IsObject(&loaded) && i < loaded.ObjectValue.Count; i++)
        {
            const Json::Member& member = loaded.ObjectValue.Members[i];
            if (IsRegistered(member.Key)) continue;
            Json::ObjectSet(scratch.Arena, &root, member.Key, member.Value);
        }

        if (!WriteJsonFile(scratch.Arena, root, deferred && !g_settings->ShuttingDown))
        {
            Log::Warn(S("Settings: failed to save '%s'"), g_settings->Path);
        }
        SArena_EndScratch(scratch);
    }

    void Save() { Internal::SaveSections(false); }

    void Internal::Shutdown()
    {
        g_settings->ShuttingDown = true;
        StopWriter(true);
    }
}
