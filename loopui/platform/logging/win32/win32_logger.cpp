#include "loopui/pch_platform.h"
#include "loopui/platform/logging/logger.h"

void Log::Internal::DebugOutput(const char* utf8Text)
{
    if (utf8Text) ::OutputDebugStringA(utf8Text);
}
