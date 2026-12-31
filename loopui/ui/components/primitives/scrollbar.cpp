#include "loopui/pch.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    namespace
    {
        struct AxisScrollGeometry
        {
            u32 ThumbSize = 0;
            u32 TrackTravel = 0;
            u32 ThumbPos = 0;
            f32 MaxScroll = 0.0f;
        };

        bool IsHorizontal(const ScrollbarParams& params) { return params.Orientation == FlexDirection::Row; }

        bool IsLeftPointerDragActive(ElementID elementID)
        {
            const DragState drag = GetDragState(elementID);
            return elementID.IsValid() && drag.SourceID == elementID && !drag.Cancelled && (drag.DragID.IsValid() || drag.Released);
        }

        u32 TrackExtent(Physical::Rect track, bool isHorizontal)
        {
            return (u32)max(0, isHorizontal ? (track.Right - track.Left) : (track.Bottom - track.Top));
        }

        Physical::Rect TrackRect(const Element* bar, bool isHorizontal)
        {
            Physical::Rect track = bar->Geometry.BorderRect;

            const Element* parent = VisualParentOf(bar);
            if (!parent || !parent->Internal.ClipChildren) return track;

            const Physical::Corners clip = InnerClipRadii(parent);

            if (isHorizontal)
            {
                track.Left += clip.BottomLeft;
                track.Right -= clip.BottomRight;
                if (track.Right < track.Left) track.Right = track.Left;
            }
            else
            {
                track.Top += clip.TopRight;
                track.Bottom -= clip.BottomRight;
                if (track.Bottom < track.Top) track.Bottom = track.Top;
            }

            return track;
        }

        AxisScrollGeometry ComputeAxisGeometry(const ScrollbarParams& params, u32 trackExtent)
        {
            AxisScrollGeometry geo = {};
            geo.MaxScroll = max(0.0f, params.ContentExtent - params.ViewportExtent);
            if (params.ContentExtent <= 0.0f || params.ViewportExtent <= 0.0f || trackExtent == 0) return geo;

            f32 thumbPct = params.ViewportExtent / params.ContentExtent;
            u32 thumbSize = max((u32)ToPhysical(Sp(params.MinThumbDesign)), (u32)(thumbPct * (f32)trackExtent));

            geo.ThumbSize = min(thumbSize, trackExtent);
            geo.TrackTravel = trackExtent - geo.ThumbSize;

            f32 clamped = max(0.0f, min(params.ScrollPixels, geo.MaxScroll));
            f32 fraction = geo.MaxScroll > 0.0f ? clamped / geo.MaxScroll : 0.0f;
            geo.ThumbPos = (u32)(fraction * (f32)geo.TrackTravel);
            return geo;
        }

        Physical::Rect AxisThumbRect(Physical::Rect track, const AxisScrollGeometry& geo, bool isHorizontal)
        {
            if (isHorizontal)
            {
                return {
                    track.Left + (i32)geo.ThumbPos,
                    track.Top,
                    track.Left + (i32)geo.ThumbPos + (i32)geo.ThumbSize,
                    track.Bottom,
                };
            }
            return {
                track.Left,
                track.Top + (i32)geo.ThumbPos,
                track.Right,
                track.Top + (i32)geo.ThumbPos + (i32)geo.ThumbSize,
            };
        }

        Opt<f32> TrackClickScroll(Physical::Rect track, const AxisScrollGeometry& geo, bool isHorizontal, Physical::Point pointer)
        {
            const u32 extent = TrackExtent(track, isHorizontal);
            if (!extent || PointInRect(pointer, AxisThumbRect(track, geo, isHorizontal)) || !PointInRect(pointer, track)) return {};
            const i32 origin = isHorizontal ? track.Left : track.Top;
            const i32 position = isHorizontal ? pointer.X : pointer.Y;
            return max(0.0f, min((f32)(position - origin) / (f32)extent * geo.MaxScroll, geo.MaxScroll));
        }

        f32 DraggedScroll(const DragState& drag, const AxisScrollGeometry& geo, bool isHorizontal, Physical::Offset offset)
        {
            const Physical::Point pointer = TransformPoint(drag.Position, offset);
            const Physical::Point press = TransformPoint(drag.PressPosition, offset);
            const i32 delta = isHorizontal ? pointer.X - press.X : pointer.Y - press.Y;
            const f32 scrollDelta = geo.TrackTravel > 0 ? (f32)delta * geo.MaxScroll / (f32)geo.TrackTravel : 0.0f;
            return max(0.0f, min(drag.DragStartValue + scrollDelta, geo.MaxScroll));
        }

        void PaintScrollbarThumb(Element* element, Physical::Rect thumbRect, bool isHorizontal)
        {
            const f32 full = (f32)ToPhysical(Sp(ScrollbarWidthDesign));
            const f32 rest = (f32)ToPhysical(Sp(ScrollbarOverlayThinDesign));
            const f32 drawn = rest + (full - rest) * element->State.EngagedT();

            const i32 trim = (i32)(full - drawn);
            if (isHorizontal) thumbRect.Top += trim;
            else thumbRect.Left += trim;

            Color base = Theme::GetColor(Theme::ColorToken::TextSecondary);
            const u16 cr = min(ToPhysical(Theme::ControlRadius()), CapsuleCornerRadius((i32)full - trim));

            Renderer::FillRect(thumbRect, base.WithOpacity(0.4f), cr);

            const f32 hotT = element->State.HotT;
            if (hotT > 0.0f)
            {
                Renderer::FillRect(thumbRect, base.WithOpacity(0.3f).ScaleAlpha(hotT), cr);
            }
            const f32 activeT = element->State.ActiveT;
            if (activeT > 0.0f)
            {
                Renderer::FillRect(thumbRect, base.ScaleAlpha(activeT), cr);
            }
        }

        ElementOptions ScrollbarOptions(bool isHorizontal, bool crossBar = false)
        {
            ElementOptions options = ElementOptions{}.Hoverable().Clickable().SuppressInteractionOverlays();

            const u16 thickness = Sp(ScrollbarWidthDesign);
            const u16 inset = Sp(ScrollbarOverlayInsetDesign);
            const i32 corner = crossBar ? thickness + inset : 0;

            Inset offset = {};
            if (isHorizontal)
            {
                offset.Left = 0;
                offset.Right = corner;
                offset.Top = InsetAuto;
                offset.Bottom = inset;
            }
            else
            {
                offset.Left = InsetAuto;
                offset.Right = inset;
                offset.Top = 0;
                offset.Bottom = corner;
            }

            return options.Position(Position::Absolute)
                .Inset(offset)
                .Width(isHorizontal ? SizeFit() : SizePixels(thickness))
                .Height(isHorizontal ? SizePixels(thickness) : SizeFit());
        }

        ScrollbarParams ContainerParams(u32 viewport, u32 overflow, i32 scrollPos, bool isHorizontal)
        {
            ScrollbarParams params = {};
            params.ViewportExtent = (f32)viewport;
            params.ContentExtent = (f32)(viewport + overflow);
            params.ScrollPixels = (f32)scrollPos;
            params.Orientation = isHorizontal ? FlexDirection::Row : FlexDirection::Column;
            return params;
        }

        ScrollbarParams ContainerParams(const Element* content, bool isHorizontal)
        {
            if (isHorizontal)
            {
                return ContainerParams(content->Geometry.PaddingRect.Right - content->Geometry.PaddingRect.Left, content->Geometry.OverflowSize.Width, content->Scroll.Transform.X, true);
            }
            return ContainerParams(content->Geometry.PaddingRect.Bottom - content->Geometry.PaddingRect.Top, content->Geometry.OverflowSize.Height, content->Scroll.Transform.Y, false);
        }

        void RenderContainerScrollbar(Element* element)
        {
            const auto* data = &element->DataAs<ScrollbarResult>();
            const Element* content = GetElement(data->ContentID);
            if (!content) return;

            const bool isHorizontal = data->IsHorizontal;
            const ScrollbarParams params = ContainerParams(content, isHorizontal);
            if (params.ContentExtent <= params.ViewportExtent) return;

            const Physical::Rect track = TrackRect(element, isHorizontal);
            const AxisScrollGeometry geo = ComputeAxisGeometry(params, TrackExtent(track, isHorizontal));
            if (geo.ThumbSize == 0) return;

            PaintScrollbarThumb(element, AxisThumbRect(track, geo, isHorizontal), isHorizontal);
        }

        ElementResult ContainerBar(Element* content, bool isHorizontal, bool hasOverflow, bool crossBar)
        {
            const SChar* key = isHorizontal ? S("__hscrollbar") : S("__scrollbar");
            Element& sb = MakeElement<ScrollbarResult>(key, content->ID.Value, ScrollbarOptions(isHorizontal, crossBar).Draggable(hasOverflow).TouchAction(TouchAction::None).RenderBackground(RenderContainerScrollbar));
            auto& data = sb.DataAs<ScrollbarResult>();
            data.ContentID = content->ID;
            data.IsHorizontal = isHorizontal;
            data.Params = ContainerParams(content, isHorizontal);
            sb.Layout.IgnoresParentScroll = 1;
            if (Element* parent = VisualParentOf(&sb)) parent->HasScrollExemptChild = true;
            return ResultFromElement(&sb);
        }

        void ApplyAxisScroll(Element* contentElement, const Event& event, bool isHorizontal, f32 delta)
        {
            if (delta == 0.0f) return;

            const u8 axis = isHorizontal ? 0 : 1;
            const u32 overflow = isHorizontal ? contentElement->Geometry.OverflowSize.Width : contentElement->Geometry.OverflowSize.Height;
            const bool byPixel = event.IsPreciseScroll();
            const LayoutScroll& scroll = contentElement->Scroll;
            const f32 base = byPixel ? (isHorizontal ? scroll.PositionX : scroll.PositionY) : (isHorizontal ? scroll.TargetX : scroll.TargetY);
            const f32 next = max(0.0f, min(base + delta, (f32)overflow));

            if (byPixel) contentElement->Scroll.Jump(axis, next);
            else (isHorizontal ? contentElement->Scroll.TargetX : contentElement->Scroll.TargetY) = next;
        }
    }

    void ResolveScrollInput(Element* contentElement)
    {
        if (!contentElement) return;

        bool scrollbarChanged = false;

        Element* source = GetElement(GetDragState().SourceID);
        const auto* bar = source && source->Is<ScrollbarResult>() ? static_cast<const ScrollbarResult::Data*>(source->Data) : nullptr;
        if (bar && bar->ContentID == contentElement->ID && IsLeftPointerDragActive(source->ID))
        {
            const bool isHorizontal = bar->IsHorizontal;
            const ScrollbarParams params = ContainerParams(contentElement, isHorizontal);
            if (params.ContentExtent > params.ViewportExtent)
            {
                const Physical::Rect track = TrackRect(source, isHorizontal);
                const Physical::Offset offset = source->Geometry.CumulativeScrollTransform;
                const AxisScrollGeometry geo = ComputeAxisGeometry(params, TrackExtent(track, isHorizontal));

                DragState drag = GetDragState(source->ID);
                if (drag.Started)
                {
                    drag.DragStartValue = TrackClickScroll(track, geo, isHorizontal, TransformPoint(drag.PressPosition, offset)).Or(params.ScrollPixels);
                    SetDragStartValue(source->ID, drag.DragStartValue);
                }
                contentElement->Scroll.Jump(isHorizontal ? 0 : 1, (f32)(i32)DraggedScroll(drag, geo, isHorizontal, offset));
                scrollbarChanged = true;
            }
        }

        if (!scrollbarChanged && contentElement->Internal.Scrollable)
        {
            ConsumeScrollEvents(contentElement->ID, ScrollableAxes(contentElement), [&](const Event& evt, WheelDelta delta)
            {
                ApplyAxisScroll(contentElement, evt, true, delta.X);
                ApplyAxisScroll(contentElement, evt, false, delta.Y);
            });
        }
    }

    ElementResult Scrollbar(Element* contentElement)
    {
        const bool horizontal = contentElement->Geometry.OverflowSize.Width > 0;
        const bool vertical = contentElement->Geometry.OverflowSize.Height > 0;
        const ElementResult verticalBar = ContainerBar(contentElement, false, vertical, horizontal);
        if (!horizontal) return verticalBar;
        const ElementResult horizontalBar = ContainerBar(contentElement, true, true, vertical);
        return vertical ? verticalBar : horizontalBar;
    }
    namespace
    {
        void RenderAxisScrollbar(Element* element)
        {
            const auto* data = &element->DataAs<ScrollbarResult>();

            const ScrollbarParams* params = &data->Params;
            if (params->ViewportExtent >= params->ContentExtent) return;

            bool isHorizontal = IsHorizontal(*params);
            Physical::Rect track = TrackRect(element, isHorizontal);
            AxisScrollGeometry geo = ComputeAxisGeometry(*params, TrackExtent(track, isHorizontal));
            if (geo.ThumbSize == 0) return;

            PaintScrollbarThumb(element, AxisThumbRect(track, geo, isHorizontal), isHorizontal);
        }

    }

    Json::Value ScrollbarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("viewportExtent"), CaptureLength(data.Params.ViewportExtent));
        Json::ObjectSet(arena, &value, S("contentExtent"), CaptureLength(data.Params.ContentExtent));
        Json::ObjectSet(arena, &value, S("scrollPixels"), CaptureLength(data.Params.ScrollPixels));
        Json::ObjectSet(arena, &value, S("horizontal"), Json::MakeBool(data.Params.Orientation == FlexDirection::Row));
        return value;
    }

    ScrollbarResult Scrollbar(const SChar* id, const ScrollbarParams& params)
    {
        const bool isHorizontal = IsHorizontal(params);
        const bool hasOverflow = params.ContentExtent > params.ViewportExtent;

        Element& sb = MakeElement<ScrollbarResult>(id, ScrollbarOptions(isHorizontal).Draggable(hasOverflow).TouchAction(TouchAction::None).RenderBackground(RenderAxisScrollbar));
        auto* renderData = &sb.DataAs<ScrollbarResult>();
        renderData->Params = params;
        renderData->ContentID = {};
        renderData->IsHorizontal = isHorizontal;

        ScrollbarResult result = MakeResult<ScrollbarResult>(ResultFromElement(&sb));
        result.ScrollPixels = params.ScrollPixels;

        const Physical::Rect track = TrackRect(&sb, isHorizontal);
        const AxisScrollGeometry geo = ComputeAxisGeometry(params, TrackExtent(track, isHorizontal));
        const Physical::Offset offset = sb.Geometry.CumulativeScrollTransform;
        if (result.DragStarted() && !GetDragState(sb.ID).Cancelled && hasOverflow)
        {
            const Opt<f32> jump = TrackClickScroll(track, geo, isHorizontal, TransformPoint(GetDragState(sb.ID).PressPosition, offset));
            if (jump)
            {
                result.ScrollPixels = *jump;
                result.Changed = true;
            }
            SetDragStartValue(sb.ID, jump.Or(params.ScrollPixels));
        }

        if (IsLeftPointerDragActive(sb.ID) && geo.TrackTravel > 0 && geo.MaxScroll > 0.0f)
        {
            result.ScrollPixels = DraggedScroll(GetDragState(sb.ID), geo, isHorizontal, offset);
            result.Changed = true;
        }

        renderData->Params.ScrollPixels = result.ScrollPixels;
        return result;
    }
}
