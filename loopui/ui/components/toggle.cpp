#include "loopui/pch.h"
#include "loopui/ui/components/toggle.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        struct ToggleMetrics
        {
            u16 TrackWidth;
            u16 TrackHeight;
            u16 KnobDiameter;
        };

        // A toggle's track is a shape, not a control box: its proportions are what make it read
        // as a switch rather than a short pill, so the three numbers move together and none of
        // them is a spacing token. Kept as a ladder here rather than in component.h because no
        // other component has a track.
        constexpr ToggleMetrics c_toggleDesignMetrics[(u32)ComponentSize::Count] = {
            { 32, 16, 10 }, // Small
            { 36, 18, 12 }, // Medium
            { 40, 20, 14 }, // Large
        };

        ToggleMetrics GetToggleMetrics(ComponentSize size)
        {
            const ToggleMetrics& m = c_toggleDesignMetrics[(u32)size];
            return { Sp(m.TrackWidth), Sp(m.TrackHeight), Sp(m.KnobDiameter) };
        }

        void RenderToggleTrack(Element* element)
        {
            Element* outer = VisualParentOf(element);
            if (!outer) return;
            auto* data = &outer->DataAs<ToggleResult>();

            Color targetColor = data->IsOn ? data->OnColor : data->OffColor;
            Color trackColor = Animate(&data->TrackColor, targetColor, Motion::State);

            // A toggle track is a capsule by design, so it takes the full clamp rather than the
            // proportional control radius — but it still has to square off when corners are off.
            const bool rounded = Theme::UseRoundedCorners();
            u16 trackCR = rounded ? ClampCornerRadius((u16)data->TrackHeight, (f32)data->TrackWidth, (f32)data->TrackHeight) : 0;

            Rect32 trackRect = element->Geometry.BorderRect;
            Renderer::FillRect(trackRect, trackColor, trackCR, trackCR, trackCR, trackCR);

            // The row is the interaction target, so the track reacts wherever the pointer is on it.
            Chrome::DrawStateOverlays(outer, trackRect, trackCR);

            // A render callback replaces the default border, so the track draws its own.
            Renderer::DrawBorder(trackRect, {}, Chrome::EdgeColor(Chrome::Edge::Quiet), c_controlBorderWidth, c_controlBorderWidth,
                c_controlBorderWidth, c_controlBorderWidth, trackCR, trackCR, trackCR, trackCR);

            // Animate knob position (0 = off/left, 1 = on/right)
            f32 knobTarget = data->IsOn ? 1.0f : 0.0f;
            f32 knobT = Animate(&data->KnobT, knobTarget, Motion::State);

            f32 knobRadius = data->KnobDiameter / 2.0f;
            f32 trackLeft = (f32)trackRect.Left;
            f32 trackTop = (f32)trackRect.Top;
            f32 trackW = (f32)(trackRect.Right - trackRect.Left);
            f32 trackH = (f32)(trackRect.Bottom - trackRect.Top);

            u16 knobInset = (data->TrackHeight - data->KnobDiameter) / 2;
            f32 leftX = trackLeft + knobInset + knobRadius;
            f32 rightX = trackLeft + trackW - knobInset - knobRadius;
            f32 centerX = leftX + knobT * (rightX - leftX);
            f32 centerY = trackTop + trackH / 2.0f;

            // The thumb rides the off track, and takes the foreground of the fill on the on track.
            Color knobColor = Color::Lerp(Theme::GetColor(Theme::ColorToken::ControlThumb), Chrome::ContentOn(data->OnColor), knobT);

            if (rounded)
            {
                Renderer::FillEllipse(centerX, centerY, knobRadius, knobRadius, knobColor);
            }
            else
            {
                Rect32 knobRect = {};
                knobRect.Left = (i32)(centerX - knobRadius);
                knobRect.Top = (i32)(centerY - knobRadius);
                knobRect.Right = knobRect.Left + data->KnobDiameter;
                knobRect.Bottom = knobRect.Top + data->KnobDiameter;
                Renderer::FillRect(knobRect, knobColor);
            }
        }

        ToggleResult ToggleImpl(const SChar* id, bool isOn, SString* label, const ToggleOptions& options)
        {
            Color onColor = options._OnColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
            Color offColor = options._OffColor.Or(Theme::GetColor(Theme::ColorToken::ControlTrack));

            ComponentSize size = EffectiveComponentSize(options._Size);
            ToggleMetrics metrics = GetToggleMetrics(size);

            // Outer container: horizontal row with track + optional label
            ElementOptions outerOpts = static_cast<const ElementOptions&>(options);
            outerOpts.Layout.Width = outerOpts.Layout.Width.Or(SizeFit());
            outerOpts.Layout.Height = outerOpts.Layout.Height.Or(SizeFit());
            outerOpts.Layout.Direction = FlexDirection::Row;
            outerOpts.Layout.AlignItems = AlignItems::Center;
            outerOpts.Layout.ColumnGap = ComponentGap(size);
            outerOpts.Behavior.MouseClickable = outerOpts.Behavior.MouseClickable.Or(true);
            outerOpts.Behavior.Hoverable = outerOpts.Behavior.Hoverable.Or(true);
            // The row is only an interaction target; the visuals live on the track.
            // Without this the framework paints the Hover/Pressed overlays across the
            // whole row (track + gap + label) in DefaultRenderForeground.
            outerOpts.Behavior.SuppressHoverOverlay = true;
            outerOpts.Behavior.SuppressPressedOverlay = true;
            outerOpts.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
            outerOpts.Style.Cursor = Cursor::Hand;

            Element& outer = BeginContainer<ToggleResult>(id, outerOpts);
            auto& data = outer.DataAs<ToggleResult>();
            data.OnColor = onColor;
            data.OffColor = offColor;
            data.TrackWidth = metrics.TrackWidth;
            data.TrackHeight = metrics.TrackHeight;
            data.KnobDiameter = metrics.KnobDiameter;
            const bool hasLabel = !SString_IsEmpty(label ? *label : SString{});
            data.IsOn = isOn;
            data.Label = hasLabel ? CopyFrameString(*label) : SString{};
            data.LabelSide = options._LabelSide;

            auto buildLabel = [&](ToggleLabelSide side)
            {
                if (!hasLabel || options._LabelSide != side) return;
                Color fontColor = options._Label.Text.FontColor.Or(options.Text.FontColor).Or(Theme::GetColor(Theme::ColorToken::Text));
                u16 fs = options._Label.Text.FontSize.Or(options.Text.FontSize).Or((u16)Theme::FontSize());
                Text(S("__label"), *label, TextOptions::Of(options, options._Label).FontColor(fontColor).FontSize(fs));
            };
            buildLabel(ToggleLabelSide::Left);

            ElementOptions trackOpts = {};
            trackOpts.Layout.Width = SizePixels(metrics.TrackWidth);
            trackOpts.Layout.Height = SizePixels(metrics.TrackHeight);
            trackOpts.Style.RenderBackground = RenderToggleTrack;
            // Deliberately not Hoverable: that would make the track a hover-routing
            // candidate and steal HotID (and the Hand cursor) from the outer row.

            MakeElement(S("__toggle_track"), trackOpts);
            buildLabel(ToggleLabelSide::Right);

            ElementResult baseResult = EndContainer();

            ToggleResult result = MakeResult<ToggleResult>(baseResult);
            result.Toggled = baseResult.Activated();
            return result;
        }
    } // namespace

    Json::Value ToggleResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        Json::ObjectSet(arena, &value, S("on"), Json::MakeBool(data.IsOn));
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("labelSide"), Json::MakeString(arena, data.LabelSide == ToggleLabelSide::Left ? S("left") : S("right")));
        Json::ObjectSet(arena, &value, S("trackWidth"), Json::MakeNumber(data.TrackWidth));
        Json::ObjectSet(arena, &value, S("trackHeight"), Json::MakeNumber(data.TrackHeight));
        Json::ObjectSet(arena, &value, S("knobDiameter"), Json::MakeNumber(data.KnobDiameter));
        Json::ObjectSet(arena, &value, S("onColor"), CaptureColor(arena, data.OnColor));
        Json::ObjectSet(arena, &value, S("offColor"), CaptureColor(arena, data.OffColor));
        return value;
    }

    ToggleResult Toggle(const SChar* id, bool isOn, const ToggleOptions& options) { return ToggleImpl(id, isOn, nullptr, options); }

    ToggleResult Toggle(const SChar* id, bool isOn, SString label, const ToggleOptions& options)
    {
        return ToggleImpl(id, isOn, &label, options);
    }
}
