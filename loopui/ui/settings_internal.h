#pragma once
#include "loopui/ui/settings.h"
#include "loopui/ui/theme_internal.h"

namespace UI::Settings::Internal
{
    struct State
    {
        Theme::Internal::Preferences Appearance;
        MotionPreference Motion = MotionPreference::System;
        ComponentSize DefaultComponentSize = ComponentSize::Medium;
        bool ShadowsEnabled = true;
        bool FrostedLayers = false;
    };

    void Bind(State* settings);
    void CompleteInitialization();
    void LoadConfig(const Json::Value* section, void* userData);
    Json::Value SaveConfig(SArena* arena, void* userData);
    void SyncMotion();
}
