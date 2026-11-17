#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"

namespace Json
{
    struct Value;
}

namespace Runtime::Settings
{
    using LoadSectionFn = void (*)(const Json::Value* section, void* userData);
    using SaveSectionFn = Json::Value (*)(SArena* arena, void* userData);

    struct Section
    {
        const SChar* Name;
        LoadSectionFn Load;
        SaveSectionFn Save;
        void* UserData;
    };

    void RequestSaveAfterInitialization();

    void RegisterSection(const Section& section);
    void LoadRegisteredSection(const SChar* name);
    void Save();

    void SetAppData(void* data);
    void* GetAppDataRaw();
    template <typename T> T* GetAppData() { return static_cast<T*>(GetAppDataRaw()); }

    // A context owns one settings file and binds it while current.
    namespace Internal
    {
        struct State;
        // Loads config.json from appDataDirectory. Null keeps settings in memory only.
        State* Create(SArena* permanentArena, const SChar* appDataDirectory);
        void Bind(State* settings);
        // Writes the repairs requested while the app initialized, once.
        void CompleteInitialization();
    }
}
