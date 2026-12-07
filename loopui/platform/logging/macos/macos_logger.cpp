#include "loopui/pch_platform.h"
#include "loopui/platform/logging/logger_internal.h"

#include <os/log.h>

void Log::Internal::DebugOutput(const char* utf8Text)
{
    if (utf8Text)
    {
        os_log_with_type(OS_LOG_DEFAULT, OS_LOG_TYPE_DEBUG, "%{public}s", utf8Text);
    }
}
