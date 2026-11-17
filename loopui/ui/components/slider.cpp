#include "loopui/pch.h"
#include "loopui/ui/components/slider.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        struct SliderMetrics
        {
            u16 Track;
            u16 Thumb;
            u16 Width;
        };

        // The track's thickness, the thumb's diameter and the width a slider takes when the caller
        // gives none move together, so a Large slider is a heavier one rather than only a longer one.
        constexpr SliderMetrics c_sliderDesignMetrics[(u32)ComponentSize::Count] = {
            { 4, 12, 160 }, // Small
            { 4, 16, 200 }, // Medium
            { 6, 20, 240 }, // Large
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

        // Puts the smaller of the two first.
        void Order(f32* lo, f32* hi)
        {
            if (*hi < *lo)
            {
                const f32 swap = *lo;
                *lo = *hi;
                *hi = swap;
            }
        }

        SliderRange ResolveRange(const SliderOptions& options)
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

        i32 TravelExtent(const SliderTrackData& track) { return max(0, track.TravelRight - track.TravelLeft); }

        i32 ThumbCenterX(const SliderTrackData& track, f32 fraction)
        {
            return track.TravelLeft + (i32)(fraction * (f32)TravelExtent(track) + 0.5f);
        }

        f32 ValueAtX(const SliderRange& range, const SliderTrackData& track, i32 x)
        {
            const i32 travel = TravelExtent(track);
            const f32 fraction = travel > 0 ? ClampTo((f32)(x - track.TravelLeft) / (f32)travel, 0.0f, 1.0f) : 0.0f;
            return range.Min + fraction * (range.Max - range.Min);
        }

        f32 ValueForPixels(const SliderRange& range, const SliderTrackData& track, i32 pixels)
        {
            const i32 travel = TravelExtent(track);
            return travel > 0 ? (f32)pixels / (f32)travel * (range.Max - range.Min) : 0.0f;
        }

        // Where a navigation key moves value: a step for an arrow, a page for PageUp, PageDown or a
        // word jump, and an end for Home or End. Right and Up increase.
        f32 NavigatedValue(const SliderRange& range, const SliderOptions& options, f32 value, const Input::NavigateInfo& nav)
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

        // Pointer x in the element's own space, where its geometry and the track's travel live.
        i32 DragX(const Element& element, Point32 windowPoint) { return TransformPoint(windowPoint, element.Geometry.CumulativeScrollTransform).X; }

        // How far the pointer has moved along the track since the press.
        i32 DragDistance(const Element& element, const DragState& drag) { return DragX(element, drag.Position) - DragX(element, drag.PressPosition); }

        // Where a drag that set out from start has taken the value, moved pixels along the track.
        f32 DraggedValue(const SliderRange& range, const SliderTrackData& track, f32 start, i32 moved)
        {
            return SnapToStep(range, start + ValueForPixels(range, track, moved));
        }

        u32 FormatValue(SChar* buffer, u32 capacity, f32 value, u8 decimals)
        {
            SChar format[8];
            SStr_Format(format, S("%%.%uf"), min((u32)decimals, 6u));
            // Adding zero turns a negative zero positive, so the label never reads "-0".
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

        // The widest the value can read, so the track does not shift as the number changes.
        u16 MeasureLabelWidth(const SliderRange& range, bool isRange, u8 decimals, u16 fontSize)
        {
            u16 width = 0;
            const f32 ends[2] = { range.Min, range.Max };
            for (f32 low : ends)
            {
                for (f32 high : ends)
                {
                    const SString label = FormatLabel(low, high, isRange, decimals);
                    width = max(width, Renderer::MeasureString(label, nullptr, fontSize).Width);
                }
            }
            return width;
        }

        // The root and a range slider's thumbs take the pointer themselves. The framework would draw
        // their overlays and ring round the whole element, so PaintThumb draws them round the thumb.
        void TakePointer(ElementOptions* options)
        {
            options->Clickable().Hoverable().Draggable().SuppressInteractionOverlays().SetCursor(Cursor::Hand);
        }

        ElementOptions SliderRootOptions(const SliderOptions& options, ComponentSize size, const SliderMetrics& metrics, u16 labelSpace)
        {
            ElementOptions defaults = ElementOptions{}.Width(SizePixels((u16)(metrics.Width + labelSpace)));
            defaults.Layout.Height = ControlMinHeight(size);

            ElementOptions root = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
            // The value reads in the padding beside the track, so the content box is the track alone.
            Padding padding = options.Layout.Padding.Or(Padding(0));
            padding.Right = (u16)(padding.Right + labelSpace);
            root.Layout.Padding = padding;
            TakePointer(&root);
            return root;
        }

        // A range slider's thumb, placed from the last painted travel. The thumbs paint with the
        // track, so these are the keyboard stops and what the harness sees rather than anything drawn.
        ElementOptions ThumbOptions(u16 diameter, u16 offset, bool focusable, bool disabled)
        {
            ElementOptions thumb = ElementOptions{}
                                       .Position(Position::Absolute)
                                       .Width(SizePixels(diameter))
                                       .Height(SizePixels(diameter))
                                       .Offset(Offset(offset, OffsetAuto, OffsetAuto, OffsetAuto))
                                       .Margin(Margin(0, MarginAuto, 0, MarginAuto))
                                       .KeyboardActivatable(focusable)
                                       .Disabled(disabled);
            TakePointer(&thumb);
            return thumb;
        }

        // Everything the track paints from that the caller decides afresh each frame. It is worked
        // out before the element exists, because the label's slot is part of the element's width.
        SliderTrackConfig MakeTrackConfig(const SliderOptions& options, const SliderRange& range, const SliderMetrics& metrics, ComponentSize size,
            bool isRange)
        {
            SliderTrackConfig config = {};
            config.FillColor = options._FillColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
            config.TrackThickness = metrics.Track;
            config.ThumbDiameter = metrics.Thumb;
            config.Range = isRange;
            if (options._ShowValue)
            {
                config.FontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
                config.LabelWidth = MeasureLabelWidth(range, isRange, options._Decimals, config.FontSize);
                config.LabelGap = ComponentGap(size);
            }
            return config;
        }

        u16 LabelSpace(const SliderTrackConfig& config) { return config.LabelWidth ? (u16)(config.LabelWidth + config.LabelGap) : (u16)0; }

        void PaintThumb(const Element* host, const SliderTrackData& track, u32 index, i32 centerX, i32 centerY, bool rounded)
        {
            const i32 diameter = track.Config.ThumbDiameter;
            Rect32 thumb = {};
            thumb.Left = centerX - diameter / 2;
            thumb.Top = centerY - diameter / 2;
            thumb.Right = thumb.Left + diameter;
            thumb.Bottom = thumb.Top + diameter;
            const u16 cr = rounded ? (u16)(diameter / 2) : (u16)0;

            Renderer::FillRect(thumb, Theme::GetColor(Theme::ColorToken::ControlThumb), cr, cr, cr, cr);
            // A thumb shows its own element's hover and press, and the track's while the pointer is
            // on the track nearer to it than to the other.
            const Element* owner = track.ThumbIDs[index].IsValid() ? GetElement(track.ThumbIDs[index]) : nullptr;
            if (owner && owner != host) Chrome::DrawStateOverlays(owner, thumb, cr);
            if (track.HotThumb == (i8)index) Chrome::DrawStateOverlays(host, thumb, cr);

            // The framework's ring would circle the whole track, so the host suppresses it and the
            // ring goes round the thumb that has the keys instead.
            if (owner) Chrome::DrawFocusRing(thumb, CornerRadius(cr), owner->State.FocusT);
        }

        f32 AdvanceThumb(AnimFloat* anim, f32 target, bool snapping)
        {
            if (!snapping) return Animate(anim, target, Motion::State);
            Snap(anim, target);
            return target;
        }

        void PaintSlider(Element* host, SliderTrackData* track)
        {
            const Rect32 area = host->Geometry.ContentRect;
            const i32 diameter = track->Config.ThumbDiameter;
            const i32 centerY = (area.Top + area.Bottom) / 2;

            // A thumb stays whole inside the track's ends, so its centre runs a thumb short of them.
            const i32 travelLeft = area.Left + diameter / 2;
            const i32 travelRight = max(travelLeft, area.Right - (diameter - diameter / 2));
            if (travelLeft != track->TravelLeft || travelRight != track->TravelRight)
            {
                track->TravelLeft = travelLeft;
                track->TravelRight = travelRight;
                // A range slider's thumbs are focus stops placed from the travel, so they follow it next frame.
                if (track->Config.Range) Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
            }

            const f32 low = track->Config.Range ? AdvanceThumb(&track->Low, track->TargetLow, track->Snapping) : 0.0f;
            const f32 high = AdvanceThumb(&track->High, track->TargetHigh, track->Snapping);
            const i32 lowX = ThumbCenterX(*track, low);
            const i32 highX = ThumbCenterX(*track, high);

            const bool rounded = Theme::UseRoundedCorners();
            const i32 thickness = track->Config.TrackThickness;
            const i32 trackTop = centerY - thickness / 2;
            const u16 trackCR = rounded ? (u16)(thickness / 2) : (u16)0;
            const Rect32 rail = { area.Left, trackTop, area.Right, trackTop + thickness };
            Renderer::FillRect(rail, Theme::GetColor(Theme::ColorToken::ControlTrack), trackCR, trackCR, trackCR, trackCR);

            const Rect32 fill = { track->Config.Range ? lowX : area.Left, trackTop, highX, trackTop + thickness };
            if (fill.Right > fill.Left) Renderer::FillRect(fill, track->Config.FillColor, trackCR, trackCR, trackCR, trackCR);

            if (track->Config.Range) PaintThumb(host, *track, 0, lowX, centerY, rounded);
            PaintThumb(host, *track, 1, highX, centerY, rounded);

            if (track->Config.LabelWidth > 0 && track->Label.Data)
            {
                const Rect32 slot = { area.Right + track->Config.LabelGap, area.Top, area.Right + track->Config.LabelGap + track->Config.LabelWidth, area.Bottom };
                Renderer::DrawString(track->Label, slot, Theme::GetColor(Theme::ColorToken::Text), nullptr, track->Config.FontSize, Renderer::TextAlign::MiddleLeft);
            }
        }

        template <typename TResult> void RenderTrack(Element* element)
        {
            DefaultRenderBackground(element);
            PaintSlider(element, &element->DataAs<TResult>().Track);
        }

        // A press on a thumb keeps the thumb under the pointer; a press on the bare track jumps the
        // thumb there first. Returns the value the drag measures its movement from.
        f32 DragStartValue(const SliderRange& range, const SliderTrackData& track, i32 pressX, f32 value)
        {
            const i32 thumbX = ThumbCenterX(track, FractionOf(range, value));
            const i32 reach = track.Config.ThumbDiameter / 2;
            return pressX < thumbX - reach || pressX > thumbX + reach ? ValueAtX(range, track, pressX) : value;
        }

        // Whether a drag on the track starts this frame, and where it was pressed. A press on the
        // value label beside the track is not a press on the track, so its drag is cancelled.
        bool StartTrackDrag(const Element& root, const ElementResult& base, const SliderTrackData& track, i32* pressX)
        {
            if (!base.DragStarted() || GetDragState(root.ID).Cancelled) return false;
            *pressX = DragX(root, GetDragState(root.ID).PressPosition);
            if (*pressX <= track.TravelRight + track.Config.ThumbDiameter) return true;
            CancelDrag(root.ID);
            return false;
        }

        // Moves one of a range's thumbs to value, as far as the other lets it.
        void MoveThumb(f32 values[2], u32 thumb, f32 value) { values[thumb] = thumb == 0 ? min(value, values[1]) : max(value, values[0]); }

        // The thumb nearer to x: of stacked thumbs, the low one left of them and the high one otherwise.
        u32 NearerThumb(i32 x, i32 lowX, i32 highX) { return abs(x - lowX) < abs(x - highX) || (lowX == highX && x < lowX) ? 0 : 1; }
    } // namespace

    namespace
    {
        void CaptureRange(SArena* arena, Json::Value* value, f32 min, f32 max, f32 step)
        {
            Json::ObjectSet(arena, value, S("min"), Json::MakeNumber(min));
            Json::ObjectSet(arena, value, S("max"), Json::MakeNumber(max));
            Json::ObjectSet(arena, value, S("step"), Json::MakeNumber(step));
        }
    } // namespace

    Json::Value SliderResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(data.Value));
        CaptureRange(arena, &value, data.Min, data.Max, data.Step);
        Json::ObjectSet(arena, &value, S("dragging"), Json::MakeBool(data.Dragging));
        return value;
    }

    Json::Value SliderThumbResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(data.Value));
        return value;
    }

    Json::Value RangeSliderResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("low"), Json::MakeNumber(data.Low));
        Json::ObjectSet(arena, &value, S("high"), Json::MakeNumber(data.High));
        CaptureRange(arena, &value, data.Min, data.Max, data.Step);
        Json::ObjectSet(arena, &value, S("dragging"),
            data.DragThumb >= 0 ? Json::MakeString(arena, data.DragThumb == 0 ? S("low") : S("high")) : Json::MakeNull());
        return value;
    }

    SliderResult Slider(const SChar* id, f32 value, const SliderOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const SliderMetrics metrics = GetSliderMetrics(size);
        const SliderRange range = ResolveRange(options);
        value = ClampTo(value, range.Min, range.Max);

        const SliderTrackConfig config = MakeTrackConfig(options, range, metrics, size, false);

        ElementOptions rootOpts = SliderRootOptions(options, size, metrics, LabelSpace(config));
        rootOpts.Behavior.KeyboardActivatable = options.Behavior.KeyboardFocusable.Or(true);
        rootOpts.Style.RenderBackground = RenderTrack<SliderResult>;

        Element& root = MakeElement<SliderResult>(id, rootOpts);
        auto& data = root.DataAs<SliderResult>();
        SliderTrackData& track = data.Track;
        // The animated fractions, the travel and the hot thumb carry over from the frames before.
        track.Config = config;

        const ElementResult base = ResultFromElement(&root);
        const bool disabled = root.Behavior.Disabled;
        f32 next = value;
        bool dragging = false;
        bool following = false;

        if (!disabled)
        {
            i32 pressX = 0;
            if (StartTrackDrag(root, base, track, &pressX)) SetDragStartValue(root.ID, DragStartValue(range, track, pressX, value));

            if (IsDragActive(root.ID))
            {
                const DragState drag = GetDragState(root.ID);
                const i32 moved = DragDistance(root, drag);
                next = DraggedValue(range, track, drag.DragStartValue, moved);
                dragging = true;
                // The jump to a pressed point animates; once the pointer moves the thumb stays under it.
                following = moved != 0;
            }

            if (base.IsKeyboardActive()) next = NavigatedValue(range, options, next, base.Navigate);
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
        track.Label = config.LabelWidth ? FormatLabel(next, next, false, options._Decimals) : SString{};

        SliderResult result = MakeResult<SliderResult>(base);
        result.Value = next;
        result.Changed = next != value;
        return result;
    }

    RangeSliderResult RangeSlider(const SChar* id, f32 low, f32 high, const SliderOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const SliderMetrics metrics = GetSliderMetrics(size);
        const SliderRange range = ResolveRange(options);
        low = ClampTo(low, range.Min, range.Max);
        high = ClampTo(high, range.Min, range.Max);
        Order(&low, &high);

        const SliderTrackConfig config = MakeTrackConfig(options, range, metrics, size, true);

        ElementOptions rootOpts = SliderRootOptions(options, size, metrics, LabelSpace(config));
        rootOpts.Style.RenderBackground = RenderTrack<RangeSliderResult>;

        Element& root = BeginContainer<RangeSliderResult>(id, rootOpts);
        auto& data = root.DataAs<RangeSliderResult>();
        SliderTrackData& track = data.Track;
        // The animated fractions, the travel and the hot thumb carry over from the frames before.
        track.Config = config;
        const bool disabled = root.Behavior.Disabled;
        const bool focusable = options.Behavior.KeyboardFocusable.Or(true);

        f32 values[2] = { low, high };
        ElementID thumbIDs[2] = {};
        i8 dragThumb = -1;
        bool following = false;
        for (u32 i = 0; i < 2; ++i)
        {
            const u16 offset = (u16)max(0, ThumbCenterX(track, FractionOf(range, values[i])) - track.TravelLeft);
            Element& thumb = MakeElement<SliderThumbResult>(i == 0 ? S("__low") : S("__high"), ThumbOptions(metrics.Thumb, offset, focusable, disabled));
            thumb.DataAs<SliderThumbResult>().Value = values[i];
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
                const f32 dragged = DraggedValue(range, track, start, DragDistance(root, drag));
                if (data.StackedDrag)
                {
                    // Stacked thumbs part the way the pointer goes, whichever of them it took.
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
            else if (thumbResult.IsKeyboardActive()) MoveThumb(values, i, NavigatedValue(range, options, values[i], thumbResult.Navigate));
        }

        const ElementResult base = EndContainer();

        if (!disabled)
        {
            i32 pressX = 0;
            if (StartTrackDrag(root, base, track, &pressX))
            {
                // The nearer thumb takes the press. Stacked thumbs part towards the side pressed,
                // and at an end the one that can still move away from it.
                const i32 lowX = ThumbCenterX(track, FractionOf(range, values[0]));
                const i32 highX = ThumbCenterX(track, FractionOf(range, values[1]));
                u32 thumb = NearerThumb(pressX, lowX, highX);
                if (lowX == highX && pressX == lowX) thumb = values[1] >= range.Max ? 0 : 1;

                SetDragStartValue(root.ID, DragStartValue(range, track, pressX, values[thumb]));
                data.TrackDragThumb = (i8)thumb;
                if (focusable) SetKeyboardFocus(thumbIDs[thumb], KeyboardFocusState::Active);
            }

            if (IsDragActive(root.ID) && data.TrackDragThumb >= 0)
            {
                const DragState drag = GetDragState(root.ID);
                const i32 moved = DragDistance(root, drag);
                MoveThumb(values, (u32)data.TrackDragThumb, DraggedValue(range, track, drag.DragStartValue, moved));
                // The jump to a pressed point animates; once the pointer moves the thumb stays under it.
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
            const i32 mouseX = GetMousePositionInScrollSpace(&root).X;
            track.HotThumb = (i8)NearerThumb(mouseX, ThumbCenterX(track, track.TargetLow), ThumbCenterX(track, track.TargetHigh));
        }
        track.Label = config.LabelWidth ? FormatLabel(values[0], values[1], true, options._Decimals) : SString{};

        RangeSliderResult result = MakeResult<RangeSliderResult>(base);
        result.Low = values[0];
        result.High = values[1];
        result.Changed = values[0] != low || values[1] != high;
        return result;
    }
}