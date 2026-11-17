#include "loopui/pch_platform.h"
#include "loopui/platform/logging/logger.h"

// The logger's platform sink: on Windows, the debugger's output stream.
//
// Everything else about logging — formatting, levels, the log file — is portable and lives
// in logger.cpp.

void Log::Internal::DebugOutput(const char* utf8Text)
{
    if (utf8Text) ::OutputDebugStringA(utf8Text);
}
