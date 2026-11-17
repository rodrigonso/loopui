#include "loopui/pch.h"
#include "loopui/ui/components/progress.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/runtime/runtime.h"

namespace UI
{
    namespace
    {
        constexpr f32 c_twoPi = 6.28318531f;
        constexpr f32 c_top = -c_twoPi / 4.0f;

        // A track is a shape rather than a control box, so these are their own ladders: a bar's
        // thickness, and a ring's diameter and stroke. The ring's diameter is the control height,
        // so a ring sits beside a button of its size and lines up.
        constexpr u16 c_barThicknessDesign[(u32)ComponentSize::Count] = { 4, 6, 8 };
        constexpr u16 c_ringStrokeDesign[(u32)ComponentSize::Count] = { 3, 3, 4 };

        // The indeterminate bar's segment as a fraction of the track, and how long it takes to
        // cross; the indeterminate ring's arc as a fraction of the circle, and its revolution.
        constexpr f32 c_barSegment = 0.35f;
        constexpr f32 c_barPeriodMs = 1600.0f;
        constexpr f32 c_ringSweep = 0.28f;
        constexpr f32 c_ringPeriodMs = 900.0f;

        static_assert((u8)ProgressKind::Danger == (u8)Chrome::Status::Danger && (u8)ProgressKind::Warning == (u8)Chrome::Status::Warning
                      && (u8)ProgressKind::Success == (u8)Chrome::Status::Success);
        Color KindColor(ProgressKind kind)
        {
            return kind == ProgressKind::Accent ? Theme::GetColor(Theme::ColorToken::Accent) : Chrome::StatusColor((Chrome::Status)kind);
        }

        // Where an indeterminate loop is, 0..1. Like the spinner, it holds still under reduced
        // motion: still a sign of work, without the movement.
        f32 LoopPhase(f32 periodMs, f32 heldPhase)
        {
            if (Settings::IsMotionReduced()) return heldPhase;
            const u64 periodUs = (u64)(periodMs * 1000.0f);
            return (f32)(Runtime::GetFrameTimeUs() % periodUs) / (f32)periodUs;
        }

        f32 ClampUnit(f32 value)
        {
            if (!(value > 0.0f)) return 0.0f; // NaN lands here too
            return value < 1.0f ? value : 1.0f;
        }

        void RenderBar(Element* element)
        {
            // The component draws over its own surface, as any element's content does.
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<ProgressBarResult>();
            const Rect32 track = element->Geometry.BorderRect;
            const i32 w = track.Right - track.Left;
            const i32 h = track.Bottom - track.Top;
            if (w <= 0 || h <= 0) return;

            const u16 r = Theme::UseRoundedCorners() ? ClampCornerRadius((u16)h, (f32)w, (f32)h) : (u16)0;
            Renderer::FillRect(track, Theme::GetColor(Theme::ColorToken::ControlTrack), r, r, r, r);

            Rect32 fill = track;
            if (d->Indeterminate)
            {
                // The segment enters from the left edge and leaves past the right one; held, it
                // rests in the middle.
                const f32 segment = (f32)w * c_barSegment;
                const f32 left = -segment + LoopPhase(c_barPeriodMs, 0.5f) * ((f32)w + segment);
                fill.Left = track.Left + (i32)left;
                fill.Right = track.Left + (i32)(left + segment);
            }
            else
            {
                const f32 shown = Animate(&d->Shown, d->Value, Motion::State);
                const i32 filled = (i32)(shown * (f32)w + 0.5f);
                if (filled <= 0) return;
                // At least as wide as it is tall, so a sliver keeps its rounded end; the track's
                // clip trims what hangs off the left.
                fill.Right = track.Left + filled;
                fill.Left = fill.Right - (filled > h ? filled : h);
            }

            Renderer::PushClipRect(track, r, r, r, r);
            Renderer::FillRect(fill, KindColor(d->Kind), r, r, r, r);
            Renderer::PopClipRect();
        }

        void RenderRing(Element* element)
        {
            // The component draws over its own surface, as any element's content does.
            DefaultRenderBackground(element);
            auto* d = &element->DataAs<ProgressRingResult>();
            const Rect32 box = element->Geometry.ContentRect;
            const f32 w = (f32)(box.Right - box.Left);
            const f32 h = (f32)(box.Bottom - box.Top);
            const f32 dim = w < h ? w : h;
            if (dim <= 0.0f) return;

            f32 thickness = (f32)d->Thickness;
            if (thickness < 1.0f) thickness = 1.0f;
            const f32 radius = (dim - thickness) * 0.5f;
            if (radius <= 0.5f) return;
            const f32 cx = (f32)box.Left + w * 0.5f;
            const f32 cy = (f32)box.Top + h * 0.5f;

            Renderer::DrawEllipse(cx, cy, radius, radius, Theme::GetColor(Theme::ColorToken::ControlTrack), thickness);

            f32 start = c_top;
            f32 sweep = 0.0f;
            if (d->Indeterminate)
            {
                start += LoopPhase(c_ringPeriodMs, 0.0f) * c_twoPi;
                sweep = c_ringSweep * c_twoPi;
            }
            else
            {
                sweep = Animate(&d->Shown, d->Value, Motion::State) * c_twoPi;
            }
            if (sweep < 0.001f) return;

            // Square ends when the theme squares its corners.
            const Renderer::PathStrokeCap cap = Theme::UseRoundedCorners() ? Renderer::PathStrokeCap::Round : Renderer::PathStrokeCap::Butt;
            Renderer::PathBuilder path(GetArena(), 2);
            path.Arc(cx, cy, radius, radius, start, sweep);
            Renderer::DrawPath(path.View(), Renderer::PathStyle{}.Stroke(KindColor(d->Kind), thickness).Join(Renderer::PathStrokeJoin::Round).Cap(cap));
        }

        // A bar and a ring differ only in their box and how they paint it.
        template <typename TResult>
        TResult ProgressImpl(const SChar* id, f32 value, const ProgressOptions& options, Size width, Size height, u16 thickness,
            ElementRenderFn render)
        {
            ElementOptions co = static_cast<const ElementOptions&>(options);
            co.Layout.Width = co.Layout.Width.Or(width);
            co.Layout.Height = co.Layout.Height.Or(height);
            co.Style.RenderBackground = render;

            Element& element = MakeElement<TResult>(id, co);
            auto* d = &element.DataAs<TResult>();
            d->Value = ClampUnit(value);
            d->Kind = options._Kind;
            d->Indeterminate = options._Indeterminate;
            d->Thickness = thickness;

            // An indeterminate loop needs a frame for each step; held still, it needs none.
            if (options._Indeterminate && !Settings::IsMotionReduced()) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
            return MakeResult<TResult>(ResultFromElement(&element));
        }
    } // namespace

    Json::Value ProgressBarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        constexpr const SChar* kinds[] = { S("accent"), S("success"), S("warning"), S("danger") };
        Json::ObjectSet(arena, &value, S("indeterminate"), Json::MakeBool(data.Indeterminate));
        // An indeterminate bar has no value to report.
        Json::ObjectSet(arena, &value, S("value"), data.Indeterminate ? Json::MakeNull() : Json::MakeNumber(roundf(data.Value * 10000.0f) / 10000.0));
        Json::ObjectSet(arena, &value, S("kind"), Json::MakeString(arena, kinds[(u8)data.Kind]));
        Json::ObjectSet(arena, &value, S("thickness"), Json::MakeNumber(data.Thickness));
        return value;
    }

    ProgressBarResult ProgressBar(const SChar* id, f32 value, const ProgressOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const u16 thickness = options._Thickness ? options._Thickness : Sp(c_barThicknessDesign[(u32)size]);
        return ProgressImpl<ProgressBarResult>(id, value, options, SizeFill(), SizePixels(thickness), thickness, RenderBar);
    }

    ProgressRingResult ProgressRing(const SChar* id, f32 value, const ProgressOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const u16 diameter = options._Diameter ? options._Diameter : Sp(DesignControlHeight(size));
        const u16 thickness = options._Thickness ? options._Thickness : Sp(c_ringStrokeDesign[(u32)size]);
        return ProgressImpl<ProgressRingResult>(id, value, options, SizePixels(diameter), SizePixels(diameter), thickness, RenderRing);
    }
}
