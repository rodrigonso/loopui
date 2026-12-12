#include "loopui/pch.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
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

        constexpr ToggleMetrics c_toggleDesignMetrics[(u32)ComponentSize::Count] = {
            { 32, 16, 10 },
            { 36, 18, 12 },
            { 40, 20, 14 },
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

            const bool rounded = Settings::IsRoundedCornersEnabled();
            u16 trackCR = rounded ? ClampCornerRadius((u16)data->TrackHeight, (f32)data->TrackWidth, (f32)data->TrackHeight) : 0;

            Rect32 trackRect = element->Geometry.BorderRect;
            Renderer::FillRect(trackRect, trackColor, trackCR, trackCR, trackCR, trackCR);

            const Color baseEdge = data->IsOn ? Chrome::EdgeColor(Chrome::Edge::Control) : Chrome::EdgeColor(Chrome::Edge::Quiet);
            const Theme::Internal::ForegroundChrome chrome = Theme::Internal::ResolveForegroundChrome(trackColor, baseEdge);
            const bool interactive = outer->Behavior.Hoverable && !outer->Behavior.Disabled;
            const f32 hotT = interactive ? outer->State.SampleHotT() : 0.0f;
            const f32 activeT = interactive ? outer->State.SampleActiveT() : 0.0f;
            const Color trackBorder = hotT > 0.0f ? Color::Lerp(chrome.Border, chrome.HoverBorder, hotT) : chrome.Border;
            Renderer::DrawBorder(trackRect, {}, trackBorder, c_controlBorderWidth, c_controlBorderWidth,
                c_controlBorderWidth, c_controlBorderWidth, trackCR, trackCR, trackCR, trackCR);
            if (hotT > 0.0f) Renderer::FillRect(trackRect, chrome.HoverOverlay.ScaleAlpha(hotT), trackCR, trackCR, trackCR, trackCR);
            if (activeT > 0.0f) Renderer::FillRect(trackRect, chrome.PressedOverlay.ScaleAlpha(activeT), trackCR, trackCR, trackCR, trackCR);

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

            ElementOptions outerOpts = options;
            outerOpts.Layout.Width = outerOpts.Layout.Width.Or(SizeFit());
            outerOpts.Layout.Height = outerOpts.Layout.Height.Or(SizeFit());
            outerOpts.Layout.Direction = FlexDirection::Row;
            outerOpts.Layout.AlignItems = AlignItems::Center;
            outerOpts.Layout.ColumnGap = ComponentGap(size);
            outerOpts.Behavior.MouseClickable = outerOpts.Behavior.MouseClickable.Or(true);
            outerOpts.Behavior.Hoverable = outerOpts.Behavior.Hoverable.Or(true);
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

            MakeElement(S("__toggle_track"), trackOpts);
            buildLabel(ToggleLabelSide::Right);

            ElementResult baseResult = EndContainer();

            ToggleResult result = MakeResult<ToggleResult>(baseResult);
            result.Toggled = baseResult.Activated();
            return result;
        }
    }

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
