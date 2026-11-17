#pragma once
#include "loopui/runtime/app.h"

// The hosts that own a whole program. An entry point picks one and hands it the app.
namespace Runtime
{
    // Runs the app as a desktop application: one native window, the system clock and OS
    // input, until the window closes or the app requests shutdown.
    int RunWindow(const Config& config);

    // Runs the app with no window, renderer, UI or input, for background processes. A frame
    // dispatches work handed back from other threads and calls Begin; it runs when such work
    // arrives or when the app asks for one. Build and End are never called.
    int RunHeadless(const Config& config);
}
