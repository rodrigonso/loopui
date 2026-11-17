#include "loopui/pch.h"
#include "harness/protocol.h"

namespace Harness::Protocol
{
    namespace
    {
        constexpr u32 c_maxDepth = 32;

        bool BoundedDepth(const SChar* text, u32 length)
        {
            u32 depth = 0;
            bool string = false, escape = false;
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = text[i];
                if (string)
                {
                    if (escape) escape = false;
                    else if (c == u'\\') escape = true;
                    else if (c == u'"') string = false;
                }
                else if (c == u'"') string = true;
                else if (c == u'[' || c == u'{')
                {
                    if (++depth > c_maxDepth) return false;
                }
                else if (c == u']' || c == u'}')
                {
                    if (!depth) return false;
                    --depth;
                }
            }
            return !string && !depth;
        }
    }

    char* Encode(SArena* arena, const Json::Value& value, u32* length, bool pretty)
    {
        const SChar* text = Json::Serialize(arena, value, pretty);
        const u32 units = SStr_Length(text);
        const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
        auto* output = (char*)SArena_Alloc(arena, (size_t)bytes + 1, 1);
        SStr_ToUtf8(text, units, output, bytes);
        output[bytes] = '\n';
        *length = bytes + 1;
        return output;
    }

    Platform::Result Send(SArena* arena, Platform::Connection connection, const Json::Value& value, u32 timeoutMs)
    {
        u32 length = 0;
        const char* bytes = Encode(arena, value, &length);
        return Platform::Write(connection, bytes, length, timeoutMs);
    }

    bool Decode(SArena* arena, const char* bytes, u32 length, Json::Value* value)
    {
        auto* text = (SChar*)SArena_Alloc(arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
        const u32 units = SStr_FromUtf8(bytes, length, text, length);
        text[units] = 0;
        bool parsed = false;
        *value = {};
        if (BoundedDepth(text, units)) *value = Json::Parse(arena, text, units, &parsed);
        return parsed;
    }
}
