#pragma once
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

namespace Host
{
    struct AutomationDriver;
    struct Config;
    struct Instance;
}

namespace Automation
{
    struct Engine;

    struct EngineDesc
    {
        Host::Instance* Host = nullptr;
        const SChar* ImageDirectory = nullptr;
        void (*OnFrame)(void* user) = nullptr;
        void* OnFrameUser = nullptr;
        const SChar* DataDirectory = nullptr;
        bool Offline = false;
        const Host::Config* App = nullptr;
        Host::AutomationDriver* Driver = nullptr;
    };

    Engine* Create(const EngineDesc& desc);
    void Destroy(Engine* engine, const void* moduleBase = nullptr, u64 moduleSize = 0);
    void SetConnected(Engine* engine, bool connected);

    const Json::Value& Execute(Engine* engine, const SChar* const* words, u32 count);
    const Json::Value& Run(Engine* engine, const SChar* line);

    u64 RunIdle(Engine* engine, u64 elapsedUs);

    bool Succeeded(const Json::Value& reply);
    const SChar* ErrorCode(const Json::Value& reply);
    const Json::Value* Result(const Json::Value& reply);

}
