#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI::Slider
{
    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Size>
    {
        f32 _Min = 0.0f;
        f32 _Max = 100.0f;
        f32 _Step = 0.0f;
        f32 _PageStep = 0.0f;
        f32 _TickInterval = 0.0f;
        Opt<Color> _FillColor = {};
        u8 _Decimals = 0;
        u8 _ShowValue : 1 = false;
        u8 _Vertical : 1 = false;
        u8 _ShowTicks : 1 = false;

        Options& Min(f32 v)
        {
            _Min = v;
            return *this;
        }
        Options& Max(f32 v)
        {
            _Max = v;
            return *this;
        }
        Options& Range(f32 min, f32 max)
        {
            _Min = min;
            _Max = max;
            return *this;
        }
        Options& Step(f32 v)
        {
            _Step = v;
            return *this;
        }
        Options& PageStep(f32 v)
        {
            _PageStep = v;
            return *this;
        }
        Options& FillColor(Color c)
        {
            _FillColor = c;
            return *this;
        }
        Options& ShowValue(bool v = true)
        {
            _ShowValue = v;
            return *this;
        }
        Options& Vertical(bool v = true)
        {
            _Vertical = v;
            return *this;
        }
        Options& ShowTicks(bool v = true)
        {
            _ShowTicks = v;
            return *this;
        }
        Options& TickInterval(f32 interval)
        {
            _TickInterval = interval;
            if (interval > 0.0f) _ShowTicks = true;
            return *this;
        }
        Options& Decimals(u8 v)
        {
            _Decimals = v;
            return *this;
        }
    };

    struct TrackConfig
    {
        Color FillColor = {};
        f32 RangeMin = 0.0f;
        f32 RangeMax = 100.0f;
        f32 TickInterval = 0.0f;
        u16 TrackThickness = 0;
        u16 ThumbDiameter = 0;
        u16 LabelWidth = 0;
        u16 LabelHeight = 0;
        u16 LabelGap = 0;
        u16 FontSize = 0;
        u8 Range : 1 = false;
        u8 Vertical : 1 = false;
        u8 ShowTicks : 1 = false;
    };

    struct TrackData
    {
        TrackConfig Config = {};
        SString Label = {};
        ElementID ThumbIDs[2] = {};
        f32 TargetLow = 0.0f;
        f32 TargetHigh = 0.0f;
        Animation::Float Low = {};
        Animation::Float High = {};
        i32 TravelLeft = 0;
        i32 TravelRight = 0;
        i8 HotThumb = -1;
        u8 Snapping : 1 = false;
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("slider");
        struct Data
        {
            f32 Value = 0.0f;
            f32 Min = 0.0f;
            f32 Max = 0.0f;
            f32 Step = 0.0f;
            TrackData Track = {};
            u8 Dragging : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        f32 Value = 0.0f;
        u8 Changed : 1 = false;
    };

    Result Build(const SChar* id, f32 value, const Options& options = {});

    struct ThumbResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("sliderThumb");
        struct Data
        {
            f32 Value = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct RangeResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("rangeSlider");
        struct Data
        {
            f32 Low = 0.0f;
            f32 High = 0.0f;
            f32 Min = 0.0f;
            f32 Max = 0.0f;
            f32 Step = 0.0f;
            TrackData Track = {};
            i8 DragThumb = -1;
            i8 TrackDragThumb = -1;
            u8 StackedDrag : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        f32 Low = 0.0f;
        f32 High = 0.0f;
        u8 Changed : 1 = false;
    };

    RangeResult BuildRange(const SChar* id, f32 low, f32 high, const Options& options = {});
}
