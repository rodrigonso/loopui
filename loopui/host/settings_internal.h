#pragma once
#include "loopui/host/settings.h"

namespace Host::Settings::Internal
{
    struct State;
    State* Create(SArena* permanentArena, const SChar* appDataDirectory);
    void Bind(State* settings);
    void CompleteInitialization();
    void SaveSections(bool deferred);
    void Shutdown();
}
