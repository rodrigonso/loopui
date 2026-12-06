#pragma once
#include "loopui/core/crash.h"

namespace Crash
{
    void Install(const SChar* appName, const SChar* directory);

    // Gives the calling thread what it needs to report a stack overflow of its own. Install does
    // this for its thread; each thread LoopUI starts calls it as it begins.
    void PrepareThread();
}
