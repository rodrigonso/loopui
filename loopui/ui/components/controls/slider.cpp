#include "loopui/pch.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI::Slider
{
    namespace
    {
        struct SliderMetrics
        {
            u16 Track;
            u16 Thumb;
            u16 Width;
        };

        constexpr SliderMetrics c_sliderDesignMetrics[(u32)ComponentSize::Count] = {
            { 4, 12, 160 },
            { 4, 16, 200 },
            { 6, 20, 240 },
        };

        SliderMetrics GetSliderMetrics(ComponentSize size)
        {
            const SliderMetrics& m = c_sliderDesignMetrics[(u32)size];
            return { Sp(m.Track), Sp(m.Thumb), Sp(m.Width) };
        }

        struct SliderRange
        {
            f32 Min, Max, Step;
        };

        void Order(f32* lo, f32* hi)
        {
            if (*hi < *lo)
            {
                const f32 swap = *lo;
                *lo = *hi;
                *hi = swap;
            }
        }

        SliderRange ResolveRange(const Options& options)
        {
            SliderRange range = { options._Min, options._Max, options._Step > 0.0f ? options._Step : 0.0f };
            Order(&range.Min, &range.Max);
            return range;
        }

        f32 ClampTo(f32 value, f32 lo, f32 hi) { return value < lo ? lo : (value > hi ? hi : value); }

        f32 SnapToStep(const SliderRange& range, f32 value)
        {
            if (range.Step > 0.0f) value = range.Min + roundf((value - range.Min) / range.Step) * range.Step;
            return ClampTo(value, range.Min, range.Max);
        }

        f32 FractionOf(const SliderRange& range, f32 value)
        {
            return range.Max > range.Min ? ClampTo((value - range.Min) / (range.Max - range.Min), 0.0f, 1.0f) : 0.0f;
        }

        i32 TravelExtent(const TrackData& track) { return max(0, track.TravelRight - track.TravelLeft); }

        i32 ThumbCenterAxis(const TrackData& track, f32 fraction)
        {
            const i32 offset = (i32)(fraction * (f32)TravelExtent(track) + 0.5f);
            return track.Config.Vertical ? (track.TravelRight - offset) : (track.TravelLeft + offset);
        }

        f32 ValueAtAxis(const SliderRange& range, const TrackData& track, i32 coord)
        {
            const i32 travel = TravelExtent(track);
            const f32 raw = track.Config.Vertical ? (f32)(track.TravelRight - coord) : (f32)(coord - track.TravelLeft);
            const f32 fraction = travel > 0 ? ClampTo(raw / (f32)travel, 0.0f, 1.0f) : 0.0f;
            return range.Min + fraction * (range.Max - range.Min);
        }

        f32 ValueForPixels(const SliderRange& range, const TrackData& track, i32 pixels)
        {
            const i32 travel = TravelExtent(track);
            return travel > 0 ? (f32)pixels / (f32)travel * (range.Max - range.Min) : 0.0f;
        }

        f32 NavigatedValue(const SliderRange& range, const Options& options, f32 value, const Input::NavigateInfo& nav)
        {
            if (!nav.Valid) return value;
            const i32 direction = nav.DeltaX != 0 ? nav.DeltaX : -nav.DeltaY;
            if (direction == 0) return value;

            const f32 span = range.Max - range.Min;
            switch (nav.DeltaUnit)
            {
            case Input::Unit::Line:
            case Input::Unit::Document: return direction < 0 ? range.Min : range.Max;
            case Input::Unit::Page:
            case Input::Unit::Word:
            {
                f32 page = options._PageStep > 0.0f ? options._PageStep : span / 10.0f;
                if (range.Step > 0.0f) page = max(range.Step, roundf(page / range.Step) * range.Step);
                return SnapToStep(range, value + (f32)direction * page);
            }
            default:
            {
                const f32 step = range.Step > 0.0f ? range.Step : span / 100.0f;
                return SnapToStep(range, value + (f32)direction * step);
            }
            }
        }

        bool IsDragActive(ElementID id)
        {
            const DragState drag = GetDragState(id);
            return id.IsValid() && drag.SourceID == id && !drag.Cancelled && (drag.DragID.IsValid() || drag.Released);
        }

        i32 DragCoord(const Element& element, Point32 windowPoint, bool vertical)
        {
            const Point32 p = TransformPoint(windowPoint, element.Geometry.CumulativeScrollTransform);
            return vertical ? p.Y : p.X;
        }

        i32 DragDistance(const Element& element, const DragState& drag, bool vertical)
        {
            const i32 cur = DragCoord(element, drag.Position, vertical);
            const i32 press = DragCoord(element, drag.PressPosition, vertical);
            return vertical ? (press - cur) : (cur - press);
        }

        f32 DraggedValue(const SliderRange& range, const TrackData& track, f32 start, i32 moved)
        {
            return SnapToStep(range, start + ValueForPixels(range, track, moved));
        }

        u32 FormatValue(SChar* buffer, u32 capacity, f32 value, u8 decimals)
        {
            SChar format[8];
            SStr_Format(format, S("%%.%uf"), min((u32)decimals, 6u));
            return SStr_Format(buffer, capacity, format, (f64)(value + 0.0f));
        }

        SString FormatLabel(f32 low, f32 high, bool range, u8 decimals)
        {
            SChar buffer[96];
            u32 length = FormatValue(buffer, 40, low, decimals);
            if (range)
            {
                length += SStr_Format(buffer + length, 8, S(" \u2013 "));
                length += FormatValue(buffer + length, 40, high, decimals);
            }
            return SString_Make(GetArena(), length + 1, buffer, length);
        }

        u16 MeasureLabelWidth(const SliderRange& range, bool isRange, u8 decimals, u16 fontSize)
        {
            u16 width = 0;
            const f32 ends[2] = { range.Min, range.Max };
            for (f32 low : ends)
            {
                if (!isRange)
                {
                    const SString label = FormatLabel(low, low, false, decimals);
                    width = max(width, Renderer::MeasureString(label, { nullptr, fontSize }).Width);
                    continue;
                }
                for (f32 high : ends)
                {
                    const SString label = FormatLabel(low, high, true, decimals);
                    width = max(width, Renderer::MeasureString(label, { nullptr, fontSize }).Width);
                }
            }
            return width;
        }

        void TakePointer(ElementOptions* options)
        {
            options->Clickable().Hoverable().Draggable().SuppressInteractionOverlays().TouchAction(TouchAction::None).SetCursor(Cursor::Hand);
        }

        ElementOptions SliderRootOptions(const Options& options, ComponentSize size, const SliderMetrics& metrics, u16 labelSpace)
        {
            const bool vertical = options._Vertical;
            ElementOptions defaults = {};
            if (vertical)
            {
                defaults.Layout.Width = ControlMinHeight(size);
                defaults.Layout.Height = SizePixels((u16)(metrics.Width + labelSpace));
            }
            else
            {
                defaults.Layout.Width = SizePixels((u16)(metrics.Width + labelSpace));
                defaults.Layout.Height = ControlMinHeight(size);
            }

            ElementOptions root = MergeElementOptions(options, defaults);
            Padding padding = options.Layout.Padding.Or(Padding(0));
            if (vertical) padding.Bottom = (u16)(padding.Bottom + labelSpace);
            else padding.Right = (u16)(padding.Right + labelSpace);
            root.Layout.Padding = padding;
            TakePointer(&root);
            return root;
        }

        ElementOptions ThumbOptions(u16 diameter, u16 offset, bool vertical, bool focusable, bool disabled)
        {
            ElementOptions thumb = ElementOptions{}
                                       .Position(Position::Absolute)
                                       .Width(SizePixels(diameter))
                                       .Height(SizePixels(diameter))
                                       .Inset(vertical ? Inset(offset, InsetAuto, InsetAuto, InsetAuto) : Inset(InsetAuto, InsetAuto, InsetAuto, offset))
                                       .Margin(vertical ? Margin(0, MarginAuto, 0, MarginAuto) : Margin(MarginAuto, 0, MarginAuto, 0))
                                       .KeyboardActivatable(focusable)
                                       .Disabled(disabled);
            TakePointer(&thumb);
            return thumb;
        }

        TrackConfig MakeTrackConfig(const Options& options, const SliderRange& range, const SliderMetrics& metrics, ComponentSize size,
            bool isRange)
        {
            TrackConfig config = {};
            config.FillColor = options._FillColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
            config.RangeMin = range.Min;
            config.RangeMax = range.Max;
            config.TrackThickness = metrics.Track;
            config.ThumbDiameter = metrics.Thumb;
            config.Range = isRange;
            config.Vertical = options._Vertical;
            config.ShowTicks = options._ShowTicks;
            if (options._ShowTicks)
            {
                const f32 span = range.Max - range.Min;
                config.TickInterval = options._TickInterval > 0.0f ? options._TickInterval : (range.Step > 0.0f ? range.Step : (span > 0.0f ? span / 10.0f : 0.0f));
            }
            if (options._ShowValue)
            {
                config.FontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
                config.LabelWidth = MeasureLabelWidth(range, isRange, options._Decimals, config.FontSize);
                config.LabelHeight = Renderer::MeasureInlineLineHeight({ nullptr, config.FontSize });
                config.LabelGap = ComponentGap(size);
            }
            return config;
        }

        u16 LabelSpace(const TrackConfig& config)
        {
            if (config.Vertical) return config.LabelHeight ? (u16)(config.LabelHeight + config.LabelGap) : (u16)0;
            return config.LabelWidth ? (u16)(config.LabelWidth + config.LabelGap) : (u16)0;
        }

        void PaintThumb(const Element* host, const TrackData& track, u32 index, i32 centerX, i32 centerY, bool rounded)
        {
            const i32 diameter = track.Config.ThumbDiameter;
            Rect32 thumb = {};
            thumb.Left = centerX - diameter / 2;
            thumb.Top = centerY - diameter / 2;
            thumb.Right = thumb.Left + diameter;
            thumb.Bottom = thumb.Top + diameter;
            const u16 cr = rounded ? (u16)(diameter / 2) : (u16)0;

            const Color fill = Theme::GetColor(Theme::ColorToken::ControlThumb);
            if (Settings::IsShadowsEnabled())
            {
                const Theme::ElevationShadow& shadow = Theme::Shadow(Theme::Elevation::Control);
                if (shadow.Key.ShadowColor.A > 0) Renderer::DrawShadow(thumb, shadow.Key, cr, cr, cr, cr, true);
            }
            const Border bw = ControlBorder();
            Renderer::DrawBorder(thumb, fill, Chrome::EdgeColor(Chrome::Edge::Indicator), bw.Left, bw.Top, bw.Right, bw.Bottom, cr, cr, cr, cr);
            const Element* owner = GetElement(track.ThumbIDs[index]);
            if (owner && owner != host) Chrome::DrawStateOverlays(owner, thumb, cr, fill);
            if (track.HotThumb == (i8)index) Chrome::DrawStateOverlays(host, thumb, cr, fill);

            if (owner) UI::DrawFocusRing(thumb, BorderRadius(cr), owner->State.SampleFocusT());
        }

        Rect32 AxisRect(bool vertical, i32 mainStart, i32 mainEnd, i32 crossStart, i32 crossEnd)
        {
            return vertical ? Rect32{ crossStart, mainStart, crossEnd, mainEnd } : Rect32{ mainStart, crossStart, mainEnd, crossEnd };
        }

        void PaintTicks(const TrackData& track, i32 crossCenter, f32 low, f32 high)
        {
            const TrackConfig& cfg = track.Config;
            const f32 span = cfg.RangeMax - cfg.RangeMin;
            if (!cfg.ShowTicks || cfg.TickInterval <= 0.0f || span <= 0.0f) return;

            const u32 count = (u32)(span / cfg.TickInterval + 0.001f);
            if (count == 0 || count > 100) return;

            const i32 tickLen = max((i32)Sp(4), 3);
            const i32 tickThick = max((i32)Sp(2), 1);
            const i32 crossStart = crossCenter + cfg.TrackThickness / 2 + max((i32)Sp(2), 2);
            const Color inactiveColor = Theme::GetColor(Theme::ColorToken::Border);

            for (u32 i = 0; i <= count; ++i)
            {
                const f32 frac = ClampTo(((f32)i * cfg.TickInterval) / span, 0.0f, 1.0f);
                const bool active = cfg.Range ? (frac >= low - 0.001f && frac <= high + 0.001f) : (frac <= high + 0.001f);
                const i32 pos = ThumbCenterAxis(track, frac);
                const Rect32 r = AxisRect(cfg.Vertical, pos - tickThick / 2, pos - tickThick / 2 + tickThick, crossStart, crossStart + tickLen);
                Renderer::FillRect(r, active ? cfg.FillColor : inactiveColor);
            }
        }

        void PaintSlider(Element* host, TrackData* track)
        {
            const Rect32 area = host->Geometry.ContentRect;
            const i32 diameter = track->Config.ThumbDiameter;
            const bool vertical = track->Config.Vertical;

            const i32 mainMin = vertical ? area.Top : area.Left;
            const i32 mainMax = vertical ? area.Bottom : area.Right;
            const i32 travelStart = mainMin + diameter / 2;
            const i32 travelEnd = max(travelStart, mainMax - (diameter - diameter / 2));
            if (travelStart != track->TravelLeft || travelEnd != track->TravelRight)
            {
                track->TravelLeft = travelStart;
                track->TravelRight = travelEnd;
                if (track->Config.Range) UI::RequestNextFrame(UI::FrameReason::Layout);
            }

            const f32 duration = track->Snapping ? 0.0f : Motion::State;
            const f32 low = track->Config.Range ? Animation::To(&track->Low, track->TargetLow, duration) : 0.0f;
            const f32 high = Animation::To(&track->High, track->TargetHigh, duration);
            const i32 lowPos = ThumbCenterAxis(*track, low);
            const i32 highPos = ThumbCenterAxis(*track, high);

            const bool rounded = Settings::IsRoundedCornersEnabled();
            const i32 thickness = track->Config.TrackThickness;
            const u16 trackCR = rounded ? (u16)(thickness / 2) : (u16)0;
            const i32 crossCenter = vertical ? (area.Left + area.Right) / 2 : (area.Top + area.Bottom) / 2;
            const i32 trackStart = crossCenter - thickness / 2;

            const Rect32 rail = AxisRect(vertical, mainMin, mainMax, trackStart, trackStart + thickness);
            Renderer::FillRect(rail, Theme::GetColor(Theme::ColorToken::ControlTrack), trackCR, trackCR, trackCR, trackCR);

            const i32 fillStart = vertical ? highPos : (track->Config.Range ? lowPos : mainMin);
            const i32 fillEnd = vertical ? (track->Config.Range ? lowPos : mainMax) : highPos;
            if (fillEnd > fillStart)
            {
                const Rect32 fill = AxisRect(vertical, fillStart, fillEnd, trackStart, trackStart + thickness);
                Renderer::FillRect(fill, track->Config.FillColor, trackCR, trackCR, trackCR, trackCR);
            }

            PaintTicks(*track, crossCenter, low, high);

            auto paintThumbAt = [&](u32 idx, i32 mainPos)
            {
                PaintThumb(host, *track, idx, vertical ? crossCenter : mainPos, vertical ? mainPos : crossCenter, rounded);
            };
            if (track->Config.Range) paintThumbAt(0, lowPos);
            paintThumbAt(1, highPos);

            if (track->Label.Data)
            {
                if (vertical && track->Config.LabelHeight > 0)
                {
                    const Rect32 slot = { area.Left - track->Config.LabelWidth / 2, area.Bottom + track->Config.LabelGap,
                        area.Right + track->Config.LabelWidth / 2, area.Bottom + track->Config.LabelGap + track->Config.LabelHeight };
                    Renderer::DrawString(track->Label, slot, Theme::GetColor(Theme::ColorToken::Text), { nullptr, track->Config.FontSize }, Renderer::TextAlign::Center);
                }
                else if (!vertical && track->Config.LabelWidth > 0)
                {
                    const Rect32 slot = { area.Right + track->Config.LabelGap, area.Top, area.Right + track->Config.LabelGap + track->Config.LabelWidth, area.Bottom };
                    Renderer::DrawString(track->Label, slot, Theme::GetColor(Theme::ColorToken::Text), { nullptr, track->Config.FontSize }, Renderer::TextAlign::MiddleLeft);
                }
            }
        }

        template <typename TResult> void RenderTrack(Element* element)
        {
            DefaultRenderBackground(element);
            PaintSlider(element, &element->DataAs<TResult>().Track);
        }

        f32 DragStartValue(const SliderRange& range, const TrackData& track, i32 pressCoord, f32 value)
        {
            const i32 thumbCoord = ThumbCenterAxis(track, FractionOf(range, value));
            const i32 reach = track.Config.ThumbDiameter / 2;
            return pressCoord < thumbCoord - reach || pressCoord > thumbCoord + reach ? ValueAtAxis(range, track, pressCoord) : value;
        }

        bool StartTrackDrag(const Element& root, const ElementResult& base, const TrackData& track, i32* pressCoord)
        {
            if (!base.DragStarted() || GetDragState(root.ID).Cancelled) return false;
            *pressCoord = DragCoord(root, GetDragState(root.ID).PressPosition, track.Config.Vertical);
            if (*pressCoord <= track.TravelRight + track.Config.ThumbDiameter) return true;
            CancelDrag(root.ID);
            return false;
        }

        void MoveThumb(f32 values[2], u32 thumb, f32 value) { values[thumb] = thumb == 0 ? min(value, values[1]) : max(value, values[0]); }

        u32 NearerThumb(i32 coord, i32 lowCoord, i32 highCoord, bool vertical)
        {
            const i32 dLow = abs(coord - lowCoord);
            const i32 dHigh = abs(coord - highCoord);
            if (dLow != dHigh) return dLow < dHigh ? 0 : 1;
            if (lowCoord == highCoord) return (vertical ? coord > lowCoord : coord < lowCoord) ? 0 : 1;
            return 1;
        }
    }

    namespace
    {
        void CaptureRange(SArena* arena, Json::Value* value, f32 min, f32 max, f32 step, const TrackData& track)
        {
            Json::ObjectSet(arena, value, S("min"), Json::MakeNumber(min));
            Json::ObjectSet(arena, value, S("max"), Json::MakeNumber(max));
            Json::ObjectSet(arena, value, S("step"), Json::MakeNumber(step));
            Json::ObjectSet(arena, value, S("vertical"), Json::MakeBool(track.Config.Vertical));
            Json::ObjectSet(arena, value, S("travel"), Json::MakeNumber(TravelExtent(track)));
        }

        Json::Value ThumbPosition(const TrackData& track, f32 fraction)
        {
            // Hit testing uses the logical thumb, not the animated paint position.
            const i32 origin = track.TravelLeft - track.Config.ThumbDiameter / 2;
            return Json::MakeNumber(ThumbCenterAxis(track, fraction) - origin);
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(data.Value));
        CaptureRange(arena, &value, data.Min, data.Max, data.Step, data.Track);
        Json::ObjectSet(arena, &value, S("dragging"), Json::MakeBool(data.Dragging));
        Json::ObjectSet(arena, &value, S("thumbPosition"), ThumbPosition(data.Track, data.Track.TargetHigh));
        return value;
    }

    Json::Value ThumbResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(data.Value));
        return value;
    }

    Json::Value RangeResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 10);
        Json::ObjectSet(arena, &value, S("low"), Json::MakeNumber(data.Low));
        Json::ObjectSet(arena, &value, S("high"), Json::MakeNumber(data.High));
        CaptureRange(arena, &value, data.Min, data.Max, data.Step, data.Track);
        Json::ObjectSet(arena, &value, S("dragging"),
            data.DragThumb >= 0 ? Json::MakeString(arena, data.DragThumb == 0 ? S("low") : S("high")) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("lowPosition"), ThumbPosition(data.Track, data.Track.TargetLow));
        Json::ObjectSet(arena, &value, S("highPosition"), ThumbPosition(data.Track, data.Track.TargetHigh));
        return value;
    }

    Result Build(const SChar* id, f32 value, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const SliderMetrics metrics = GetSliderMetrics(size);
        const SliderRange range = ResolveRange(options);
        value = ClampTo(value, range.Min, range.Max);

        const TrackConfig config = MakeTrackConfig(options, range, metrics, size, false);

        ElementOptions rootOpts = SliderRootOptions(options, size, metrics, LabelSpace(config));
        rootOpts.Behavior.KeyboardActivatable = options.Behavior.KeyboardFocusable.Or(true);
        rootOpts.Style.RenderBackground = RenderTrack<Result>;

        Element& root = MakeElement<Result>(id, rootOpts);
        auto& data = root.DataAs<Result>();
        TrackData& track = data.Track;
        track.Config = config;

        const ElementResult base = ResultFromElement(&root);
        const bool disabled = root.Behavior.Disabled;
        f32 next = value;
        bool dragging = false;
        bool following = false;

        if (!disabled)
        {
            i32 pressCoord = 0;
            if (StartTrackDrag(root, base, track, &pressCoord)) SetDragStartValue(root.ID, DragStartValue(range, track, pressCoord, value));

            if (IsDragActive(root.ID))
            {
                const DragState drag = GetDragState(root.ID);
                const i32 moved = DragDistance(root, drag, config.Vertical);
                next = DraggedValue(range, track, drag.DragStartValue, moved);
                dragging = true;
                following = moved != 0;
            }

            if (base.IsKeyboardActive())
                for (const KeyboardOp& op : base.Keyboard)
                    if (op.Kind == KeyboardOpKind::Navigate) next = NavigatedValue(range, options, next, op.Navigate);
        }

        data.Value = next;
        data.Min = range.Min;
        data.Max = range.Max;
        data.Step = range.Step;
        data.Dragging = dragging && !base.DragEnded();
        track.TargetHigh = FractionOf(range, next);
        track.Snapping = following;
        track.HotThumb = 1;
        track.ThumbIDs[0] = {};
        track.ThumbIDs[1] = root.ID;
        track.Label = (config.LabelWidth || config.LabelHeight) ? FormatLabel(next, next, false, options._Decimals) : SString{};

        Result result = MakeResult<Result>(base);
        result.Value = next;
        result.Changed = next != value;
        return result;
    }

    RangeResult BuildRange(const SChar* id, f32 low, f32 high, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const SliderMetrics metrics = GetSliderMetrics(size);
        const SliderRange range = ResolveRange(options);
        low = ClampTo(low, range.Min, range.Max);
        high = ClampTo(high, range.Min, range.Max);
        Order(&low, &high);

        const TrackConfig config = MakeTrackConfig(options, range, metrics, size, true);

        ElementOptions rootOpts = SliderRootOptions(options, size, metrics, LabelSpace(config));
        rootOpts.Style.RenderBackground = RenderTrack<RangeResult>;

        Element& root = BeginContainer<RangeResult>(id, rootOpts);
        auto& data = root.DataAs<RangeResult>();
        TrackData& track = data.Track;
        track.Config = config;
        const bool disabled = root.Behavior.Disabled;
        const bool focusable = options.Behavior.KeyboardFocusable.Or(true);

        f32 values[2] = { low, high };
        ElementID thumbIDs[2] = {};
        i8 dragThumb = -1;
        bool following = false;
        for (u32 i = 0; i < 2; ++i)
        {
            const u16 offset = (u16)max(0, ThumbCenterAxis(track, FractionOf(range, values[i])) - track.TravelLeft);
            Element& thumb = MakeElement<ThumbResult>(i == 0 ? S("__low") : S("__high"), ThumbOptions(metrics.Thumb, offset, config.Vertical, focusable, disabled));
            thumb.DataAs<ThumbResult>().Value = values[i];
            thumbIDs[i] = thumb.ID;

            const ElementResult thumbResult = ResultFromElement(&thumb);
            if (disabled) continue;

            if (thumbResult.DragStarted() && !GetDragState(thumb.ID).Cancelled)
            {
                SetDragStartValue(thumb.ID, values[i]);
                data.StackedDrag = values[0] == values[1];
            }

            if (IsDragActive(thumb.ID))
            {
                const DragState drag = GetDragState(thumb.ID);
                const f32 start = drag.DragStartValue;
                const f32 dragged = DraggedValue(range, track, start, DragDistance(root, drag, config.Vertical));
                if (data.StackedDrag)
                {
                    values[0] = min(dragged, start);
                    values[1] = max(dragged, start);
                    dragThumb = dragged < start ? 0 : 1;
                }
                else
                {
                    MoveThumb(values, i, dragged);
                    dragThumb = (i8)i;
                }
                following = true;
                if (thumbResult.DragEnded()) dragThumb = -1;
            }
            else if (thumbResult.IsKeyboardActive())
                for (const KeyboardOp& op : thumbResult.Keyboard)
                    if (op.Kind == KeyboardOpKind::Navigate) MoveThumb(values, i, NavigatedValue(range, options, values[i], op.Navigate));
        }

        const ElementResult base = EndContainer();

        if (!disabled)
        {
            i32 pressCoord = 0;
            if (StartTrackDrag(root, base, track, &pressCoord))
            {
                const i32 lowCoord = ThumbCenterAxis(track, FractionOf(range, values[0]));
                const i32 highCoord = ThumbCenterAxis(track, FractionOf(range, values[1]));
                u32 thumb = NearerThumb(pressCoord, lowCoord, highCoord, config.Vertical);
                if (lowCoord == highCoord && pressCoord == lowCoord) thumb = values[1] >= range.Max ? 0 : 1;

                SetDragStartValue(root.ID, DragStartValue(range, track, pressCoord, values[thumb]));
                data.TrackDragThumb = (i8)thumb;
                if (focusable) SetKeyboardFocus(thumbIDs[thumb], KeyboardFocusState::Active);
            }

            if (IsDragActive(root.ID) && data.TrackDragThumb >= 0)
            {
                const DragState drag = GetDragState(root.ID);
                const i32 moved = DragDistance(root, drag, config.Vertical);
                MoveThumb(values, (u32)data.TrackDragThumb, DraggedValue(range, track, drag.DragStartValue, moved));
                following = moved != 0;
                if (!base.DragEnded()) dragThumb = data.TrackDragThumb;
            }
            else data.TrackDragThumb = -1;
        }
        else data.TrackDragThumb = -1;
        data.DragThumb = dragThumb;

        data.Low = values[0];
        data.High = values[1];
        data.Min = range.Min;
        data.Max = range.Max;
        data.Step = range.Step;
        track.TargetLow = FractionOf(range, values[0]);
        track.TargetHigh = FractionOf(range, values[1]);
        track.Snapping = following;
        track.ThumbIDs[0] = thumbIDs[0];
        track.ThumbIDs[1] = thumbIDs[1];
        if (dragThumb >= 0) track.HotThumb = dragThumb;
        else if (base.Hovering())
        {
            const Point32 mouse = GetMousePositionInScrollSpace(&root);
            const i32 mouseAxis = config.Vertical ? mouse.Y : mouse.X;
            track.HotThumb = (i8)NearerThumb(mouseAxis, ThumbCenterAxis(track, track.TargetLow), ThumbCenterAxis(track, track.TargetHigh), config.Vertical);
        }
        track.Label = (config.LabelWidth || config.LabelHeight) ? FormatLabel(values[0], values[1], true, options._Decimals) : SString{};

        RangeResult result = MakeResult<RangeResult>(base);
        result.Low = values[0];
        result.High = values[1];
        result.Changed = values[0] != low || values[1] != high;
        return result;
    }
}