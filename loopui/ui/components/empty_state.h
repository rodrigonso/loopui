#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    struct EmptyStateOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(EmptyStateOptions)
        S_UI_PLACE_BUILDERS(EmptyStateOptions)
        S_UI_SURFACE_BUILDERS(EmptyStateOptions)
        S_UI_INTERACTION_BUILDERS(EmptyStateOptions)
        S_UI_SIZE_BUILDERS(EmptyStateOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Icons::Icon _Icon = {};
        SString _ActionLabel = {};
        TextOptions _Title = {};
        TextOptions _Description = {};

        EmptyStateOptions& Icon(Icons::Icon icon)
        {
            _Icon = icon;
            return *this;
        }
        EmptyStateOptions& ActionLabel(SString label)
        {
            _ActionLabel = label;
            return *this;
        }
        EmptyStateOptions& Title(const TextOptions& options)
        {
            _Title = options;
            return *this;
        }
        EmptyStateOptions& Description(const TextOptions& options)
        {
            _Description = options;
            return *this;
        }
    };

    struct EmptyStateResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("emptyState");
        struct Data
        {
            SString Title = {};
            SString Description = {};
            Icons::Icon Icon = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 ActionActivated : 1 = false;
    };

    EmptyStateResult EmptyState(const SChar* id, SString title, SString description, const EmptyStateOptions& options = {});
}
