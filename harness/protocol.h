#pragma once
#include "harness/platform.h"
#include "loopui/core/json.h"

struct SArena;

namespace Harness::Protocol
{
    constexpr u32 Version = 2;

    char* Encode(SArena* arena, const Json::Value& value, u32* length, bool pretty = false);
    Platform::Result Send(SArena* arena, Platform::Connection connection, const Json::Value& value, u32 timeoutMs);
    bool Decode(SArena* arena, const char* bytes, u32 length, Json::Value* value);
}
