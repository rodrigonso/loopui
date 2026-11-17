#pragma once
#include "harness/platform.h"
#include "loopui/core/json.h"

struct SArena;

// The wire between the loopui CLI and a harness app: JSON, one value per line, in UTF-8, over the
// local endpoint the CLI names. The app greets each client with
//   { "protocolVersion": Version, "pid": N, "frame": N }
// and then answers every line the client sends with exactly one line; harness/app/app.cpp lists
// the messages.
namespace Harness::Protocol
{
    constexpr u32 Version = 2;

    // value as JSON in UTF-8, ending with a line break: compact, or indented when pretty.
    char* Encode(SArena* arena, const Json::Value& value, u32* length, bool pretty = false);
    Platform::Result Send(SArena* arena, Platform::Connection connection, const Json::Value& value, u32 timeoutMs);
    // UTF-8 JSON text, such as one line without its break. Nesting is bounded, so a bad line
    // cannot exhaust the parser.
    bool Decode(SArena* arena, const char* bytes, u32 length, Json::Value* value);
}
