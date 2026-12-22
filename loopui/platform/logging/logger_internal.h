#pragma once
#include "loopui/platform/logging/logger.h"

namespace Log
{
    void Initialize(const SChar* appName, const SChar* appDataDirectory);
    void Shutdown();
}

namespace Log::Internal
{
    void FlushDeferred();
    void DebugOutput(const char* utf8Text);
    void WriteCrash(const char* text, u32 length);
}
