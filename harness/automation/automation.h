#pragma once
#include "harness/automation/command.h"
#include "loopui/core/json.h"
#include "loopui/core/types/schar.h"

namespace Runtime::Offscreen
{
    struct Host;
}

// Drives an app the way a person would, through an offscreen host. Commands find elements in the
// frame's UI tree, aim the pointer at them, press keys and type text as a native backend would
// post them, step the host's clock, and read pixels back from the last completed frame.
//
// The loopui CLI forwards its app commands to an engine inside the app, and C++ tests run the
// same commands directly, so agents, scripts and tests share one language: see command.h. The
// CLI's usage lists the commands.
//
// An engine runs on the thread that drives its host.
namespace Harness::Automation
{
    struct Engine;

    struct EngineDesc
    {
        Runtime::Offscreen::Host* Host = nullptr;
        // Where screenshot writes images given no --out. Null requires --out.
        const SChar* ImageDirectory = nullptr;
    };

    // Runs the host's first frames, until the window has settled, unless they have run.
    Engine* Create(const EngineDesc& desc);
    void Destroy(Engine* engine);

    // Runs one command and returns its reply, valid until the engine's next command:
    //   { "ok": true, "frame": N, "result": ... }
    //   { "ok": false, "frame": N, "error": { "code": "...", ...details } }
    // The frame is the last completed frame, absent before the first.
    const Json::Value& Execute(Engine* engine, const SChar* const* words, u32 count);
    // Runs one script line, split into words as Split in command.h does.
    const Json::Value& Run(Engine* engine, const SChar* line);

    bool Succeeded(const Json::Value& reply);
    // The error code of a failed reply, or null.
    const SChar* ErrorCode(const Json::Value& reply);
    // The result of a successful reply, or null.
    const Json::Value* Result(const Json::Value& reply);

}
