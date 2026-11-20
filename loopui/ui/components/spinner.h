#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    // An indeterminate loading spinner: a ring ("donut") with a bright arc that
    // rotates continuously. While built, it keeps the render loop animating
    // (vsync-throttled) and stops as soon as it leaves the UI tree.
    struct SpinnerOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(SpinnerOptions)
        S_UI_PLACE_BUILDERS(SpinnerOptions)
        S_UI_SURFACE_BUILDERS(SpinnerOptions)
        S_UI_INTERACTION_BUILDERS(SpinnerOptions)
        S_UI_SIZE_BUILDERS(SpinnerOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        u16 _Diameter = 0;           // outer diameter in DIPs; 0 = derive from the component size (~1.1em at Medium)
        f32 _Thickness = 0.0f;       // ring thickness in DIPs; 0 = Diameter * 0.12
        f32 _PeriodMs = 500.0f;      // milliseconds per full revolution
        f32 _Sweep = 0.78f;          // arc length as a fraction of the full circle (0..1)
        Opt<Color> _Color = {};      // arc color; default Theme::ColorToken::Accent
        Opt<Color> _TrackColor = {}; // faint full ring behind the arc; default none (transparent)

        SpinnerOptions& Diameter(u16 d)
        {
            _Diameter = d;
            return *this;
        }
        SpinnerOptions& Thickness(f32 t)
        {
            _Thickness = t;
            return *this;
        }
        SpinnerOptions& Period(f32 ms)
        {
            _PeriodMs = ms;
            return *this;
        }
        SpinnerOptions& Sweep(f32 frac)
        {
            _Sweep = frac;
            return *this;
        }
        SpinnerOptions& Color(::Color c)
        {
            _Color = c;
            return *this;
        }
        SpinnerOptions& TrackColor(::Color c)
        {
            _TrackColor = c;
            return *this;
        }
    };

    struct SpinnerResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("spinner");
        struct Data
        {
            f32 Thickness = 0.0f;
            f32 PeriodMs = 0.0f;
            f32 Sweep = 0.0f;
            Color ArcColor = {};
            Color TrackColor = {};
            bool HasTrack = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    SpinnerResult Spinner(const SChar* id, const SpinnerOptions& options = {});
}
