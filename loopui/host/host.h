#pragma once
#include "loopui/host/app.h"

namespace Host
{
    int RunWindow(const Config& config);
    int RunHeadless(const Config& config);

    void RequestShutdown();

    void SetAppData(void* data);
    void* GetAppData();
    template <typename T> T* GetAppData() { return static_cast<T*>(GetAppData()); }
}
