#include "loopui/pch.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/components/primitives/spinner.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        constexpr f32 c_spinnerDiameterEm[(u32)ComponentSize::Count] = { 0.9f, 1.1f, 1.4f };

        void RenderSpinner(Element* element)
        {
            DefaultRenderBackground(element);
            const auto& data = element->DataAs<SpinnerResult>();
            const Physical::Rect box = element->Geometry.ContentRect;
            const f32 w = (f32)(box.Right - box.Left);
            const f32 h = (f32)(box.Bottom - box.Top);
            const f32 diameter = min(w, h);
            const f32 thickness = data.Thickness > 0.0f ? max(1.0f, ToPhysical(data.Thickness)) : max(ToPhysical(1.25f), diameter * 0.095f);
            const f32 radius = (diameter - thickness) * 0.5f;
            if (radius <= 0.5f) return;

            const f32 cx = (f32)box.Left + w * 0.5f;
            const f32 cy = (f32)box.Top + h * 0.5f;
            const f32 head = (Animation::Phase(data.PeriodMs) - 0.25f) * TWO_PI;
            const f32 sweep = min(max(data.Sweep * TWO_PI, 0.05f), TWO_PI - 0.05f);
            Renderer::DrawRingArc(cx, cy, radius, thickness, head, -sweep, data.ArcColor, data.TrackColor);
        }
    }

    Json::Value SpinnerResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("thickness"), Json::MakeNumber(data.Thickness));
        Json::ObjectSet(arena, &value, S("periodMs"), Json::MakeNumber(data.PeriodMs));
        Json::ObjectSet(arena, &value, S("sweep"), Json::MakeNumber(data.Sweep));
        Json::ObjectSet(arena, &value, S("arcColor"), CaptureColor(arena, data.ArcColor));
        Json::ObjectSet(arena, &value, S("trackColor"), data.TrackColor.A ? CaptureColor(arena, data.TrackColor) : Json::MakeNull());
        return value;
    }

    SpinnerResult Spinner(const SChar* id, const SpinnerOptions& options)
    {
        const u16 diameter = options._Diameter ? options._Diameter : Em(c_spinnerDiameterEm[(u32)EffectiveComponentSize(options._Size)]);

        ElementOptions elementOptions = options;
        elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizePixels(diameter));
        elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizePixels(diameter));
        elementOptions.Style.RenderBackground = RenderSpinner;
        Element& element = MakeElement<SpinnerResult>(id, elementOptions);
        const Color accent = options._Color.Or(Theme::GetColor(Theme::ColorToken::Accent));
        const Color track = options._TrackColor.Or(accent.ScaleAlpha(0.19f));
        const f32 period = options._PeriodMs > 1.0f ? options._PeriodMs : SpinnerOptions::DefaultPeriodMs;
        element.DataAs<SpinnerResult>() = { options._Thickness, period, options._Sweep, accent, track };

        return MakeResult<SpinnerResult>(ResultFromElement(&element));
    }
}
