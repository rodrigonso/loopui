#pragma once
#include "loopui/platform/ipc/ipc_internal.h"
#include "loopui/core/json.h"

struct SArena;

namespace Automation::Protocol
{
    constexpr u32 Version = 2;

    char* Encode(SArena* arena, const Json::Value& value, u32* length, bool pretty = false);
    Ipc::Result Send(SArena* arena, Ipc::Connection connection, const Json::Value& value, u32 timeoutMs);
    bool Decode(SArena* arena, const char* bytes, u32 length, Json::Value* value);
}
