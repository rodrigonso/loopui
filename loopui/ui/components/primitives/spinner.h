#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    struct SpinnerOptions : OptionsBase<SpinnerOptions, OptionCap::Control>
    {
        static constexpr f32 DefaultPeriodMs = 1000.0f;

        u16 _Diameter = 0;
        f32 _Thickness = 0.0f;
        f32 _PeriodMs = DefaultPeriodMs;
        f32 _Sweep = 0.23f;
        Opt<Color> _Color = {};
        Opt<Color> _TrackColor = {};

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
        static constexpr const SChar* TypeName = LOOPUI_S("spinner");
        struct Data
        {
            f32 Thickness = 0.0f;
            f32 PeriodMs = 0.0f;
            f32 Sweep = 0.0f;
            Color ArcColor = {};
            Color TrackColor = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    SpinnerResult Spinner(const SChar* id, const SpinnerOptions& options = {});
}
