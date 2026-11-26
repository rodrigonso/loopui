#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/animations.h"

namespace UI
{
    enum class ToggleLabelSide : u8
    {
        Left = 0,
        Right
    };

    struct ToggleOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(ToggleOptions)
        S_UI_PLACE_BUILDERS(ToggleOptions)
        S_UI_SURFACE_BUILDERS(ToggleOptions)
        S_UI_TEXT_BUILDERS(ToggleOptions)
        S_UI_INTERACTION_BUILDERS(ToggleOptions)
        S_UI_SIZE_BUILDERS(ToggleOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        Opt<Color> _OnColor = {};
        Opt<Color> _OffColor = {};
        ToggleLabelSide _LabelSide = ToggleLabelSide::Right;
        TextOptions _Label;

        ToggleOptions& OnColor(Color c)
        {
            _OnColor = c;
            return *this;
        }
        ToggleOptions& OffColor(Color c)
        {
            _OffColor = c;
            return *this;
        }
        ToggleOptions& LabelSide(ToggleLabelSide s)
        {
            _LabelSide = s;
            return *this;
        }
        ToggleOptions& Label(TextOptions l)
        {
            _Label = l;
            return *this;
        }
    };

    struct ToggleResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("toggle");
        struct Data
        {
            Color OnColor = {};
            Color OffColor = {};
            u16 TrackWidth = 0;
            u16 TrackHeight = 0;
            u16 KnobDiameter = 0;
            bool IsOn = false;
            SString Label = {};
            ToggleLabelSide LabelSide = ToggleLabelSide::Right;
            AnimColor TrackColor = {};
            AnimFloat KnobT = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 Toggled : 1 = false;
    };

    ToggleResult Toggle(const SChar* id, bool isOn, const ToggleOptions& options = {});
    ToggleResult Toggle(const SChar* id, bool isOn, SString label, const ToggleOptions& options = {});
}
