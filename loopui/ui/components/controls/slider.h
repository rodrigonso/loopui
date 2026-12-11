#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI
{
    struct SliderOptions : OptionsBase<SliderOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Size>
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

        SliderOptions& Min(f32 v)
        {
            _Min = v;
            return *this;
        }
        SliderOptions& Max(f32 v)
        {
            _Max = v;
            return *this;
        }
        SliderOptions& Range(f32 min, f32 max)
        {
            _Min = min;
            _Max = max;
            return *this;
        }
        SliderOptions& Step(f32 v)
        {
            _Step = v;
            return *this;
        }
        SliderOptions& PageStep(f32 v)
        {
            _PageStep = v;
            return *this;
        }
        SliderOptions& FillColor(Color c)
        {
            _FillColor = c;
            return *this;
        }
        SliderOptions& ShowValue(bool v = true)
        {
            _ShowValue = v;
            return *this;
        }
        SliderOptions& Vertical(bool v = true)
        {
            _Vertical = v;
            return *this;
        }
        SliderOptions& ShowTicks(bool v = true)
        {
            _ShowTicks = v;
            return *this;
        }
        SliderOptions& TickInterval(f32 interval)
        {
            _TickInterval = interval;
            if (interval > 0.0f) _ShowTicks = true;
            return *this;
        }
        SliderOptions& Decimals(u8 v)
        {
            _Decimals = v;
            return *this;
        }
    };

    struct SliderTrackConfig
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

    struct SliderTrackData
    {
        SliderTrackConfig Config = {};
        SString Label = {};
        ElementID ThumbIDs[2] = {};
        f32 TargetLow = 0.0f;
        f32 TargetHigh = 0.0f;
        AnimFloat Low = {};
        AnimFloat High = {};
        i32 TravelLeft = 0;
        i32 TravelRight = 0;
        i8 HotThumb = -1;
        u8 Snapping : 1 = false;
    };

    struct SliderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("slider");
        struct Data
        {
            f32 Value = 0.0f;
            f32 Min = 0.0f;
            f32 Max = 0.0f;
            f32 Step = 0.0f;
            SliderTrackData Track = {};
            u8 Dragging : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        f32 Value = 0.0f;
        u8 Changed : 1 = false;
    };

    SliderResult Slider(const SChar* id, f32 value, const SliderOptions& options = {});

    struct SliderThumbResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("sliderThumb");
        struct Data
        {
            f32 Value = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct RangeSliderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("rangeSlider");
        struct Data
        {
            f32 Low = 0.0f;
            f32 High = 0.0f;
            f32 Min = 0.0f;
            f32 Max = 0.0f;
            f32 Step = 0.0f;
            SliderTrackData Track = {};
            i8 DragThumb = -1;
            i8 TrackDragThumb = -1;
            u8 StackedDrag : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        f32 Low = 0.0f;
        f32 High = 0.0f;
        u8 Changed : 1 = false;
    };

    RangeSliderResult RangeSlider(const SChar* id, f32 low, f32 high, const SliderOptions& options = {});
}
