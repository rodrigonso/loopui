#pragma once
#include "loopui/ui/settings.h"

namespace UI::Settings::Internal
{
    struct State;
    State* Create(SArena* permanentArena);
    void Bind(State* settings);
    void LoadConfig(const Json::Value* section, void* userData);
    Json::Value SaveConfig(SArena* arena, void* userData);
    void ApplyTheme();
    // Resolves the theme again, as when "System" must follow a change in the OS appearance.
    void RefreshTheme();
    void SyncMotion();
}
