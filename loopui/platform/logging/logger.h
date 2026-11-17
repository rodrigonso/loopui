#pragma once
#include "loopui/core/types/schar.h"

namespace Log
{
    void Initialize(const SChar* appName, const SChar* appDataDirectory);
    void Shutdown();

    void Info(const char* fmt, ...);
    void Info(const SChar* fmt, ...);
    void Warn(const char* fmt, ...);
    void Warn(const SChar* fmt, ...);
    void Error(const char* fmt, ...);
    void Error(const SChar* fmt, ...);

    namespace Internal
    {
        // The platform's debug sink — OutputDebugString on Windows, os_log or stderr
        // elsewhere. Everything else about logging is portable. Internal to logger.cpp.
        void DebugOutput(const char* utf8Text);
    }
}
