#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/animations.h"

namespace UI
{
    // Picks a number on [Min, Max] along a horizontal track. Step 0 is continuous; anything
    // else snaps the value to Min + k * Step. Shared by Slider and RangeSlider.
    struct SliderOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(SliderOptions)
        S_UI_PLACE_BUILDERS(SliderOptions)
        S_UI_SURFACE_BUILDERS(SliderOptions)
        S_UI_SIZE_BUILDERS(SliderOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        S_UI_NO_INTERACTION_BUILDERS
        f32 _Min = 0.0f;
        f32 _Max = 100.0f;
        f32 _Step = 0.0f;
        f32 _PageStep = 0.0f; // 0 takes a tenth of the range
        Opt<Color> _FillColor = {};
        u8 _Decimals = 0;
        u8 _ShowValue : 1 = false;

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
        // How far PageUp and PageDown move.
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
        // Shows the value beside the track, with Decimals digits after the point.
        SliderOptions& ShowValue(bool v = true)
        {
            _ShowValue = v;
            return *this;
        }
        SliderOptions& Decimals(u8 v)
        {
            _Decimals = v;
            return *this;
        }
    };

    // How the track looks, decided afresh each frame from the options.
    struct SliderTrackConfig
    {
        Color FillColor = {};
        u16 TrackThickness = 0;
        u16 ThumbDiameter = 0;
        u16 LabelWidth = 0; // zero when the value is not shown
        u16 LabelGap = 0;
        u16 FontSize = 0;
        u8 Range : 1 = false;
    };

    // What the track paints from, for one thumb or two. Fractions run 0 to 1 across the range.
    struct SliderTrackData
    {
        SliderTrackConfig Config = {};
        SString Label = {}; // the value as it reads beside the track, when shown
        ElementID ThumbIDs[2] = {}; // the elements whose hover, press and focus the [low, high] thumb shows
        f32 TargetLow = 0.0f;
        f32 TargetHigh = 0.0f;
        AnimFloat Low = {};
        AnimFloat High = {};
        i32 TravelLeft = 0; // the span a thumb's centre runs along, as last painted
        i32 TravelRight = 0;
        i8 HotThumb = -1;
        u8 Snapping : 1 = false; // a drag moves the thumb with the pointer rather than animating
    };

    struct SliderResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("slider");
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

    // Clicking the track jumps there, dragging follows the pointer, and while focused the arrow
    // keys step, PageUp and PageDown take a page, and Home and End go to the ends.
    SliderResult Slider(const SChar* id, f32 value, const SliderOptions& options = {});

    // One of a RangeSlider's two thumbs, each its own keyboard stop.
    struct SliderThumbResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("sliderThumb");
        struct Data
        {
            f32 Value = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct RangeSliderResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("rangeSlider");
        struct Data
        {
            f32 Low = 0.0f;
            f32 High = 0.0f;
            f32 Min = 0.0f;
            f32 Max = 0.0f;
            f32 Step = 0.0f;
            SliderTrackData Track = {};
            i8 DragThumb = -1; // the thumb being dragged, either way
            i8 TrackDragThumb = -1; // the thumb a press on the bare track took
            u8 StackedDrag : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        f32 Low = 0.0f;
        f32 High = 0.0f;
        u8 Changed : 1 = false;
    };

    // Two thumbs bounding a span, Low <= High; neither can pass the other. A press on the track
    // takes the nearer thumb there. Tab moves between the thumbs, which are __low and __high.
    RangeSliderResult RangeSlider(const SChar* id, f32 low, f32 high, const SliderOptions& options = {});
}
