#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/schar.h"

namespace Json
{
    struct Value;
}

namespace Host::Settings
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
    void Save();
}
