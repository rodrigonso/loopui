#include "loopui/pch.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/runtime/settings.h"

namespace Runtime::Settings
{
    namespace
    {
        constexpr u32 c_maxRegisteredSections = 16;

        constexpr u64 c_maxSettingsBytes = 16ull * 1024 * 1024;
    }

    struct Internal::State
    {
        SChar Path[FileSystem::MaxPathLength] = {};
        Json::Value LoadedRoot = {};
        bool HasLoadedRoot = false;
        bool SaveAfterInitialization = false;
        u32 SaveSuppressionDepth = 0;
        void* AppData = nullptr;
        Section Sections[c_maxRegisteredSections] = {};
        u32 SectionCount = 0;
    };

    namespace
    {
        Internal::State* g_settings = nullptr;

        bool SavesSuppressed() { return g_settings->SaveSuppressionDepth > 0; }

        void SuppressSaves(bool suppress)
        {
            if (suppress)
            {
                g_settings->SaveSuppressionDepth++;
            }
            else if (g_settings->SaveSuppressionDepth > 0)
            {
                g_settings->SaveSuppressionDepth--;
            }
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

            SChar* wideText = (SChar*)SArena_Alloc(scratch, ((u64)wideLength + 1) * sizeof(SChar), alignof(SChar));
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
            SArena scratch = SArena_MakeWithReserve(c_maxSettingsBytes * 4, "settings file");
            const FileState state = ParseSettingsFile(arena, &scratch, path, out);
            SArena_Release(&scratch);
            return state;
        }

        bool WriteJsonFile(SArena* arena, const SChar* path, const Json::Value& root)
        {
            if (!path) return false;

            const SChar* json = Json::Serialize(arena, root, true);
            if (!json) return false;

            u32 jsonLength = (u32)SStr_Length(json);
            u32 utf8Length = SStr_ToUtf8(json, jsonLength, nullptr, 0);
            if (utf8Length == 0) return false;

            char* utf8 = (char*)SArena_Alloc(arena, utf8Length, 1);
            SStr_ToUtf8(json, jsonLength, utf8, utf8Length);
            return FileSystem::WriteEntireFileAtomic(path, utf8, utf8Length);
        }

        const Json::Value* GetLoadedSection(const SChar* name)
        {
            if (!g_settings->HasLoadedRoot || !name || !Json::IsObject(&g_settings->LoadedRoot)) return nullptr;
            return Json::Get(&g_settings->LoadedRoot, name);
        }

        bool IsRegistered(const SChar* name)
        {
            for (u32 i = 0; i < g_settings->SectionCount; i++)
                if (SStr_Compare(g_settings->Sections[i].Name, name) == 0) return true;
            return false;
        }

        void LoadSection(const Section& section)
        {
            if (!section.Load) return;
            SuppressSaves(true);
            section.Load(GetLoadedSection(section.Name), section.UserData);
            SuppressSaves(false);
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
        State* settings = SArena_PushAndZeroStruct(permanentArena, State);
        if (!ResolveSettingsPath(settings, appDataDirectory)) return settings;

        const FileState state = ReadSettingsFile(permanentArena, settings->Path, &settings->LoadedRoot);
        settings->HasLoadedRoot = state == FileState::Loaded;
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
                Log::Error(S("Settings: '%s' isn't valid settings and couldn't be moved aside; settings won't be saved, so it isn't overwritten"),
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

    void RequestSaveAfterInitialization() { g_settings->SaveAfterInitialization = true; }

    void RegisterSection(const Section& section)
    {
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
        LoadSection(section);
    }

    void Save()
    {
        if (SavesSuppressed() || g_settings->Path[0] == u'\0') return;

        SArena scratch = SArena_MakeSmall("settings save");
        Json::Value root = Json::MakeObject(&scratch, g_settings->SectionCount);

        for (u32 i = 0; i < g_settings->SectionCount; i++)
        {
            Section& section = g_settings->Sections[i];
            if (!section.Name || !section.Save) continue;
            Json::ObjectSet(&scratch, &root, section.Name, section.Save(&scratch, section.UserData));
        }

        const Json::Value* loaded = g_settings->HasLoadedRoot ? &g_settings->LoadedRoot : nullptr;
        for (u32 i = 0; loaded && Json::IsObject(loaded) && i < loaded->ObjectValue.Count; i++)
        {
            const Json::Member& member = loaded->ObjectValue.Members[i];
            if (IsRegistered(member.Key)) continue;
            Json::ObjectSet(&scratch, &root, member.Key, member.Value);
        }

        if (!WriteJsonFile(&scratch, g_settings->Path, root))
        {
            Log::Warn(S("Settings: failed to save '%s'"), g_settings->Path);
        }

        SArena_Release(&scratch);
    }

    void SetAppData(void* data) { g_settings->AppData = data; }

    void* GetAppDataRaw() { return g_settings->AppData; }
}
