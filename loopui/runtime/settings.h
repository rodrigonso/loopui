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

    namespace Internal
    {
        struct State;
        State* Create(SArena* permanentArena, const SChar* appDataDirectory);
        void Bind(State* settings);
        void CompleteInitialization();
    }
}
