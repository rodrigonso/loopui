#include "loopui/pch.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/runtime/settings.h"

namespace Runtime::Settings
{
    namespace
    {
        constexpr u32 c_maxRegisteredSections = 16;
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

        bool ReadJsonFile(SArena* arena, const SChar* path, Json::Value* out)
        {
            if (!path || !out) return false;

            byte* rawBytes = nullptr;
            u64 byteCount = 0;
            if (!FileSystem::ReadEntireFile(path, arena, &rawBytes, &byteCount, 1024 * 1024))
            {
                return false;
            }

            u32 utf8Length = (u32)byteCount;
            u32 wideLength = SStr_FromUtf8((const char*)rawBytes, utf8Length, nullptr, 0);
            if (wideLength == 0) return false;

            SChar* wideText = (SChar*)SArena_Alloc(arena, ((u64)wideLength + 1) * sizeof(SChar), alignof(SChar));
            SStr_FromUtf8((const char*)rawBytes, utf8Length, wideText, wideLength);
            wideText[wideLength] = u'\0';

            bool parseOk = false;
            Json::Value root = Json::Parse(arena, wideText, wideLength, &parseOk);
            if (!parseOk || !Json::IsObject(&root)) return false;

            *out = root;
            return true;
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
    }

    Internal::State* Internal::Create(SArena* permanentArena, const SChar* appDataDirectory)
    {
        State* settings = SArena_PushAndZeroStruct(permanentArena, State);
        if (!ResolveSettingsPath(settings, appDataDirectory)) return settings;

        settings->HasLoadedRoot = ReadJsonFile(permanentArena, settings->Path, &settings->LoadedRoot);
        if (!settings->HasLoadedRoot && FileSystem::Exists(settings->Path))
        {
            Log::Info(S("Settings: failed to parse '%s'; using defaults"), settings->Path);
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

        for (u32 i = 0; i < g_settings->SectionCount; i++)
        {
            if (SStr_Compare(g_settings->Sections[i].Name, section.Name) == 0)
            {
                g_settings->Sections[i] = section;
                return;
            }
        }

        if (g_settings->SectionCount >= c_maxRegisteredSections)
        {
            Log::Info(S("Settings: cannot register section '%s'; section capacity reached"), section.Name);
            return;
        }

        g_settings->Sections[g_settings->SectionCount++] = section;
    }

    void LoadRegisteredSection(const SChar* name)
    {
        if (!name)
        {
            Log::Info(S("Settings: cannot load an unnamed section"));
            return;
        }

        for (u32 i = 0; i < g_settings->SectionCount; i++)
        {
            Section& section = g_settings->Sections[i];
            if (SStr_Compare(section.Name, name) != 0) continue;

            if (section.Load)
            {
                SuppressSaves(true);
                section.Load(GetLoadedSection(name), section.UserData);
                SuppressSaves(false);
            }
            return;
        }

        Log::Info(S("Settings: section '%s' is not registered"), name);
    }

    void Save()
    {
        if (SavesSuppressed() || g_settings->Path[0] == u'\0') return;

        SArena scratch = SArena_MakeSmall();
        Json::Value root = Json::MakeObject(&scratch, 1 + g_settings->SectionCount);
        Json::ObjectSet(&scratch, &root, S("version"), Json::MakeNumber(1.0));

        for (u32 i = 0; i < g_settings->SectionCount; i++)
        {
            Section& section = g_settings->Sections[i];
            if (!section.Name || !section.Save) continue;
            Json::ObjectSet(&scratch, &root, section.Name, section.Save(&scratch, section.UserData));
        }

        if (!WriteJsonFile(&scratch, g_settings->Path, root))
        {
            Log::Info(S("Settings: failed to save '%s'"), g_settings->Path);
        }

        SArena_Release(&scratch);
    }

    void SetAppData(void* data) { g_settings->AppData = data; }

    void* GetAppDataRaw() { return g_settings->AppData; }
}
