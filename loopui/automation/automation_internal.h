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
        // Where `files` puts files and what its paths are relative to.
        const SChar* DataDirectory = nullptr;
        // Requests no `http route` answers fail instead of going to the network.
        bool Offline = false;
        const Host::Config* App = nullptr;
        Host::AutomationDriver* Driver = nullptr;
    };

    Engine* Create(const EngineDesc& desc);
    void Destroy(Engine* engine, const void* moduleBase = nullptr, u64 moduleSize = 0);
    void SetConnected(Engine* engine, bool connected);

    // Runs one command and returns its reply, valid until the engine's next command:
    //   { "ok": true, "frame": N, "result": ... }
    //   { "ok": false, "frame": N, "error": { "code": "...", ...details } }
    // The frame is the last completed frame, absent before the first.
    const Json::Value& Execute(Engine* engine, const SChar* const* words, u32 count);
    const Json::Value& Run(Engine* engine, const SChar* line);

    // Between commands, runs a frame if one is due elapsedUs after the engine last ran, moving the clock that far, and
    // returns 0. Otherwise does nothing and returns how long until one is due, or UINT64_MAX. Decorative frames never are.
    u64 RunIdle(Engine* engine, u64 elapsedUs);

    bool Succeeded(const Json::Value& reply);
    const SChar* ErrorCode(const Json::Value& reply);
    const Json::Value* Result(const Json::Value& reply);

}
