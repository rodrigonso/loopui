#include "loopui/pch.h"
#include "loopui/ui/components/spinner.h"
#include "loopui/ui/components/component.h"
#include "loopui/runtime/runtime.h"

namespace UI
{
    namespace
    {
        // A spinner stands in for an inline glyph, so it sizes against the font like one, but as a
        // diameter rather than a type size, which is why these are their own multipliers and not
        // Theme::Type tokens.
        inline constexpr f32 c_spinnerDiameterEm[(u32)ComponentSize::Count] = { 0.9f, 1.1f, 1.4f };

        u16 SpinnerDiameter(ComponentSize size) { return Em(c_spinnerDiameterEm[(u32)size]); }

        void RenderSpinner(Element* element)
        {
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<SpinnerResult>();
            Rect32 r = element->Geometry.ContentRect;

            f32 w = (f32)(r.Right - r.Left);
            f32 h = (f32)(r.Bottom - r.Top);
            f32 dim = w < h ? w : h;
            if (dim <= 0.0f) return;

            f32 thickness = d->Thickness > 0.0f ? d->Thickness : dim * 0.12f;
            if (thickness < 1.0f) thickness = 1.0f;

            f32 cx = (f32)r.Left + w * 0.5f;
            f32 cy = (f32)r.Top + h * 0.5f;
            f32 radius = (dim - thickness) * 0.5f;
            if (radius <= 0.5f) return;

            if (d->HasTrack && d->TrackColor.A > 0) Renderer::DrawEllipse(cx, cy, radius, radius, d->TrackColor, thickness);

            f32 period = d->PeriodMs > 1.0f ? d->PeriodMs : 500.0f;
            const u64 periodUs = (u64)(period * 1000.0f);
            // Under reduced motion the arc holds still: still a sign of work, without the movement.
            f32 phase = Settings::IsMotionReduced() ? 0.0f : (f32)(Runtime::GetFrameTimeUs() % periodUs) / (f32)periodUs;
            constexpr f32 c_twoPi = 6.28318531f;
            f32 head = phase * c_twoPi;

            f32 sweep = d->Sweep * c_twoPi;
            if (sweep < 0.05f) sweep = 0.05f;
            if (sweep > c_twoPi - 0.05f) sweep = c_twoPi - 0.05f;

            constexpr i32 c_segments = 40;
            Renderer::PathBuilder path(GetArena(), c_segments + 1);
            path.MoveTo(cx + cosf(head) * radius, cy + sinf(head) * radius);
            for (i32 k = 1; k <= c_segments; k++)
            {
                f32 t = (f32)k / (f32)c_segments;
                f32 a = head - sweep * t;
                path.LineTo(cx + cosf(a) * radius, cy + sinf(a) * radius);
            }
            Renderer::DrawPath(path.View(), Renderer::PathStyle{}
                                                .Stroke(d->ArcColor, thickness)
                                                .Join(Renderer::PathStrokeJoin::Round)
                                                .Cap(Renderer::PathStrokeCap::Round));
        }
    } // namespace

    Json::Value SpinnerResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("thickness"), Json::MakeNumber(data.Thickness));
        Json::ObjectSet(arena, &value, S("periodMs"), Json::MakeNumber(data.PeriodMs));
        Json::ObjectSet(arena, &value, S("sweep"), Json::MakeNumber(data.Sweep));
        Json::ObjectSet(arena, &value, S("arcColor"), CaptureColor(arena, data.ArcColor));
        Json::ObjectSet(arena, &value, S("trackColor"), data.HasTrack ? CaptureColor(arena, data.TrackColor) : Json::MakeNull());
        return value;
    }

    SpinnerResult Spinner(const SChar* id, const SpinnerOptions& options)
    {
        u16 diameter = options._Diameter;
        if (diameter == 0) diameter = SpinnerDiameter(EffectiveComponentSize(options._Size));

        ElementOptions elementOptions = static_cast<const ElementOptions&>(options);
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizePixels(diameter));
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizePixels(diameter));
        elementOptions.Style.RenderBackground = RenderSpinner;
        Element& element = MakeElement<SpinnerResult>(id, elementOptions);
        element.DataAs<SpinnerResult>() = { options._Thickness, options._PeriodMs, options._Sweep,
            options._Color.Or(Theme::GetColor(Theme::ColorToken::Accent)), options._TrackColor.Or(Color{}), (bool)options._TrackColor };

        // Keep the render loop alive so the spinner animates while it's on screen.
        if (!Settings::IsMotionReduced()) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);

        return MakeResult<SpinnerResult>(ResultFromElement(&element));
    }
}
