#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"

namespace UI
{
    enum class ProgressKind : u8
    {
        Accent = 0,
        Success,
        Warning,
        Danger,
    };

    struct ProgressOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(ProgressOptions)
        S_UI_PLACE_BUILDERS(ProgressOptions)
        S_UI_SURFACE_BUILDERS(ProgressOptions)
        S_UI_INTERACTION_BUILDERS(ProgressOptions)
        S_UI_SIZE_BUILDERS(ProgressOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        ProgressKind _Kind = ProgressKind::Accent;
        u8 _Indeterminate : 1 = false;
        u16 _Thickness = 0;
        u16 _Diameter = 0;

        ProgressOptions& Indeterminate(bool v = true)
        {
            _Indeterminate = v;
            return *this;
        }
        ProgressOptions& Kind(ProgressKind k)
        {
            _Kind = k;
            return *this;
        }
        ProgressOptions& Success()
        {
            _Kind = ProgressKind::Success;
            return *this;
        }
        ProgressOptions& Warning()
        {
            _Kind = ProgressKind::Warning;
            return *this;
        }
        ProgressOptions& Danger()
        {
            _Kind = ProgressKind::Danger;
            return *this;
        }
        ProgressOptions& Thickness(u16 px)
        {
            _Thickness = px;
            return *this;
        }
        ProgressOptions& Diameter(u16 px)
        {
            _Diameter = px;
            return *this;
        }
    };

    struct ProgressBarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("progressBar");
        struct Data
        {
            f32 Value = 0.0f;
            ProgressKind Kind = ProgressKind::Accent;
            bool Indeterminate = false;
            u16 Thickness = 0;
            AnimFloat Shown = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct ProgressRingResult : ProgressBarResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("progressRing");
    };

    ProgressBarResult ProgressBar(const SChar* id, f32 value, const ProgressOptions& options = {});

    ProgressRingResult ProgressRing(const SChar* id, f32 value, const ProgressOptions& options = {});
}
