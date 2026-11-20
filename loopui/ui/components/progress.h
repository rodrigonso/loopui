#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"

namespace UI
{
    // What the fill says: the accent for plain progress, or a status for how it is going.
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
        u16 _Thickness = 0; // bar height or ring stroke in pixels; 0 = from the component size
        u16 _Diameter = 0;  // ring only, in pixels; 0 = from the component size

        // Work of unknown length: the bar runs a sliding segment and the ring a rotating arc,
        // both holding still under reduced motion. The value is ignored.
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
        static constexpr const SChar* TypeName = S("progressBar");
        struct Data
        {
            f32 Value = 0.0f; // the value asked for, clamped to 0..1; the fill animates towards it
            ProgressKind Kind = ProgressKind::Accent;
            bool Indeterminate = false;
            u16 Thickness = 0;
            AnimFloat Shown = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct ProgressRingResult : ProgressBarResult
    {
        static constexpr const SChar* TypeName = S("progressRing");
    };

    // A horizontal track filled to value (0..1). Fills its row's width unless given a Width.
    ProgressBarResult ProgressBar(const SChar* id, f32 value, const ProgressOptions& options = {});

    // A circular track with an arc to value (0..1), clockwise from the top.
    ProgressRingResult ProgressRing(const SChar* id, f32 value, const ProgressOptions& options = {});
}
