#include "loopui/pch.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/ui/components/component.h"

namespace UI
{
    u16 CapsuleRadius(f32 thickness)
    {
        if (thickness <= 0.0f) return 0;
        return (u16)((thickness + 1.0f) * 0.5f);
    }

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

        // Extent along the scroll axis; the cross axis is the bar's thickness.
        u32 TrackExtent(Rect32 track, bool isHorizontal)
        {
            return isHorizontal ? (u32)(track.Right - track.Left) : (u32)(track.Bottom - track.Top);
        }

        u16 TrackEndInset(u16 clipRadius, u16 padding) { return clipRadius > padding ? (u16)(clipRadius - padding) : (u16)0; }

        Rect32 TrackRect(const Element* bar, bool isHorizontal)
        {
            Rect32 track = bar->Geometry.BorderRect;

            const Element* parent = VisualParentOf(bar);
            if (!parent || !parent->Internal.ClipChildren) return track;

            const Corners clip = InnerClipRadii(parent);
            const Edges pad = parent->Layout.Padding;

            if (isHorizontal)
            {
                track.Left += TrackEndInset(clip.BottomLeft, pad.Left);
                track.Right -= TrackEndInset(clip.BottomRight, pad.Right);
                if (track.Right < track.Left) track.Right = track.Left;
            }
            else
            {
                track.Top += TrackEndInset(clip.TopRight, pad.Top);
                track.Bottom -= TrackEndInset(clip.BottomRight, pad.Bottom);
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
            u32 thumbSize = max((u32)Sp(params.MinThumbDesign), (u32)(thumbPct * (f32)trackExtent));

            geo.ThumbSize = min(thumbSize, trackExtent);
            geo.TrackTravel = trackExtent - geo.ThumbSize;

            f32 clamped = max(0.0f, min(params.ScrollPixels, geo.MaxScroll));
            f32 fraction = geo.MaxScroll > 0.0f ? clamped / geo.MaxScroll : 0.0f;
            geo.ThumbPos = (u32)(fraction * (f32)geo.TrackTravel);
            return geo;
        }

        Rect32 AxisThumbRect(Rect32 track, const AxisScrollGeometry& geo, bool isHorizontal)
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

        // A thumb press preserves its offset; a bare-track press jumps before dragging.
        Opt<f32> TrackClickScroll(Rect32 track, const AxisScrollGeometry& geo, bool isHorizontal, Point32 pointer)
        {
            const u32 extent = TrackExtent(track, isHorizontal);
            if (!extent || PointInRect(pointer, AxisThumbRect(track, geo, isHorizontal)) || !PointInRect(pointer, track)) return {};
            const i32 origin = isHorizontal ? track.Left : track.Top;
            const i32 position = isHorizontal ? pointer.X : pointer.Y;
            return max(0.0f, min((f32)(position - origin) / (f32)extent * geo.MaxScroll, geo.MaxScroll));
        }

        f32 DraggedScroll(const DragState& drag, const AxisScrollGeometry& geo, bool isHorizontal, Transform32 transform)
        {
            const Point32 pointer = TransformPoint(drag.Position, transform);
            const Point32 press = TransformPoint(drag.PressPosition, transform);
            const i32 delta = isHorizontal ? pointer.X - press.X : pointer.Y - press.Y;
            const f32 scrollDelta = geo.TrackTravel > 0 ? (f32)delta * geo.MaxScroll / (f32)geo.TrackTravel : 0.0f;
            return max(0.0f, min(drag.DragStartValue + scrollDelta, geo.MaxScroll));
        }

        // Only thumb paint shrinks; the track's full-width hit target stays unchanged. An overlay
        // bar is always visible while there is something to scroll; what the pointer changes is
        // only its weight, which follows the bar's hover-and-press blend.
        void PaintScrollbarThumb(Element* element, Rect32 thumbRect, bool isHorizontal)
        {
            const f32 full = (f32)Sp(c_scrollbarWidthDesign);
            const f32 rest = (f32)Sp(c_scrollbarOverlayThinDesign);
            const f32 drawn = rest + (full - rest) * element->State.EngagedT();

            // Grow inward from the trailing edge.
            const i32 trim = (i32)(full - drawn);
            if (isHorizontal) thumbRect.Top += trim;
            else thumbRect.Left += trim;

            Color base = Theme::GetColor(Theme::ColorToken::TextSecondary);
            const u16 cr = min(Theme::ControlRadius(), CapsuleRadius(drawn));

            Renderer::FillRect(thumbRect, base.WithOpacity(0.4f), cr, cr, cr, cr);

            if (element->State.HotT > 0.0f)
            {
                Renderer::FillRect(thumbRect, base.WithOpacity(0.3f).ScaleAlpha(element->State.HotT), cr, cr, cr, cr);
            }
            if (element->State.ActiveT > 0.0f)
            {
                Renderer::FillRect(thumbRect, base.ScaleAlpha(element->State.ActiveT), cr, cr, cr, cr);
            }
        }

        // The bar sits inside its parent's padding, which holds it off the edges: an absolute
        // element is placed against the padding box, so the padding goes into its insets, and
        // insets on both ends of its long axis stretch it the length of the content box.
        ElementOptions ScrollbarOptions(bool isHorizontal)
        {
            const Element* parent = GetCurrentParent();
            const Edges pad = parent ? parent->Layout.Padding : Edges{};
            ElementOptions options = ElementOptions{}.Hoverable().Clickable().SuppressInteractionOverlays();

            const u16 thickness = Sp(c_scrollbarWidthDesign);
            const u16 inset = Sp(c_scrollbarOverlayInsetDesign);

            Inset offset = {};
            if (isHorizontal)
            {
                offset.Left = (i16)pad.Left;
                offset.Right = (i16)pad.Right;
                offset.Top = InsetAuto;
                offset.Bottom = (i16)(inset + pad.Bottom);
            }
            else
            {
                offset.Left = InsetAuto;
                offset.Right = (i16)(inset + pad.Right);
                offset.Top = (i16)pad.Top;
                offset.Bottom = (i16)pad.Bottom;
            }

            return options.Position(Position::Absolute)
                .Inset(offset)
                .Width(isHorizontal ? SizeFit() : SizePixels(thickness))
                .Height(isHorizontal ? SizePixels(thickness) : SizeFit());
        }

        // OverflowSize is the scrollable range, not the total extent.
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
                return ContainerParams(content->Geometry.PaddingRect.Right - content->Geometry.PaddingRect.Left, content->Geometry.OverflowSize.Width, content->Scroll.Transform.TranslateX, true);
            }
            return ContainerParams(content->Geometry.PaddingRect.Bottom - content->Geometry.PaddingRect.Top, content->Geometry.OverflowSize.Height, content->Scroll.Transform.TranslateY, false);
        }

        void WriteScrollPosition(Element* contentElement, bool isHorizontal, i32 newPos)
        {
            if (isHorizontal)
            {
                contentElement->Scroll.Transform.TranslateX = newPos;
                contentElement->Scroll.PositionX = (f32)newPos;
                contentElement->Scroll.TargetX = (f32)newPos;
            }
            else
            {
                contentElement->Scroll.Transform.TranslateY = newPos;
                contentElement->Scroll.PositionY = (f32)newPos;
                contentElement->Scroll.TargetY = (f32)newPos;
            }
        }

        void RenderContainerScrollbar(Element* element)
        {
            auto* data = &element->DataAs<ScrollbarResult>();
            Element* content = GetElement(data->ContentID);
            if (!content) return;

            bool isHorizontal = (content->Layout.Direction == FlexDirection::Row) && content->Geometry.OverflowSize.Width > 0;
            bool hasOverflow = isHorizontal ? content->Geometry.OverflowSize.Width > 0 : content->Geometry.OverflowSize.Height > 0;

            auto* state = data;
            state->TrackRect = TrackRect(element, isHorizontal);
            state->CumulativeScrollTransform = element->Geometry.CumulativeScrollTransform;
            state->ScrollbarID = element->ID;
            state->Viewport = isHorizontal ? (content->Geometry.PaddingRect.Right - content->Geometry.PaddingRect.Left) : (content->Geometry.PaddingRect.Bottom - content->Geometry.PaddingRect.Top);
            state->Overflow = isHorizontal ? content->Geometry.OverflowSize.Width : content->Geometry.OverflowSize.Height;
            state->IsHorizontal = isHorizontal;
            state->HasGeometry = hasOverflow;

            if (!hasOverflow) return;

            Rect32 track = TrackRect(element, isHorizontal);
            ScrollbarParams params = ContainerParams(content, isHorizontal);
            data->Params = params;
            AxisScrollGeometry geo = ComputeAxisGeometry(params, TrackExtent(track, isHorizontal));
            if (geo.ThumbSize == 0) return;

            PaintScrollbarThumb(element, AxisThumbRect(track, geo, isHorizontal), isHorizontal);
        }

        void ApplyAxisScroll(Element* contentElement, const Event& event, bool isHorizontal, f32 delta)
        {
            if (delta == 0.0f) return;

            const u32 overflow = isHorizontal ? contentElement->Geometry.OverflowSize.Width : contentElement->Geometry.OverflowSize.Height;
            f32& position = isHorizontal ? contentElement->Scroll.PositionX : contentElement->Scroll.PositionY;
            f32& target = isHorizontal ? contentElement->Scroll.TargetX : contentElement->Scroll.TargetY;
            i32& translate = isHorizontal ? contentElement->Scroll.Transform.TranslateX : contentElement->Scroll.Transform.TranslateY;

            const bool byPixel = event.ScrollUnit == ::Input::ScrollUnit::Pixel;
            const f32 base = byPixel ? position : target;
            const f32 next = max(0.0f, min(base + delta, (f32)overflow));

            target = next;
            if (byPixel)
            {
                position = next;
                translate = (i32)roundf(next);
            }
        }

        void ApplyScrollEvent(Element* contentElement, const Event& event)
        {
            const WheelDelta delta = ResolveWheelDelta(event, ScrollableAxes(contentElement));
            ApplyAxisScroll(contentElement, event, true, delta.X);
            ApplyAxisScroll(contentElement, event, false, delta.Y);
        }
    } // namespace

    void ResolveScrollInput(Element* contentElement, bool hasScrollbar)
    {
        if (!contentElement) return;

        bool scrollbarChanged = false;

        if (hasScrollbar)
        {
            const ScrollbarResult::Data* state = nullptr;
            Element* source = GetElement(GetDragState().SourceID);
            if (source && source->Is<ScrollbarResult>())
            {
                // Input precedes this frame's scrollbar emission; only retained drag geometry is read.
                auto& data = *static_cast<const ScrollbarResult::Data*>(source->Data);
                if (data.ContentID == contentElement->ID)
                {
                    state = &data;
                }
            }
            if (state && state->HasGeometry && state->Overflow > 0)
            {
                if (IsLeftPointerDragActive(state->ScrollbarID))
                {
                    bool isHorizontal = state->IsHorizontal;
                    i32 currentScroll = isHorizontal ? contentElement->Scroll.Transform.TranslateX : contentElement->Scroll.Transform.TranslateY;
                    currentScroll = max(0, min(currentScroll, (i32)state->Overflow));

                    ScrollbarParams params = ContainerParams(state->Viewport, state->Overflow, currentScroll, isHorizontal);
                    AxisScrollGeometry geo = ComputeAxisGeometry(params, TrackExtent(state->TrackRect, isHorizontal));

                    DragState drag = GetDragState(state->ScrollbarID);
                    if (drag.Started)
                    {
                        const Point32 press = TransformPoint(drag.PressPosition, state->CumulativeScrollTransform);
                        drag.DragStartValue = TrackClickScroll(state->TrackRect, geo, isHorizontal, press).Or(params.ScrollPixels);
                        SetDragStartValue(state->ScrollbarID, drag.DragStartValue);
                    }
                    i32 newPos = (i32)DraggedScroll(drag, geo, isHorizontal, state->CumulativeScrollTransform);
                    WriteScrollPosition(contentElement, isHorizontal, newPos);
                    scrollbarChanged = true;
                }
            }
        }

        if (!scrollbarChanged)
        {
            if (contentElement->Internal.Scrollable)
            {
                for (Event* evt = nullptr; NextEvent(&evt);)
                {
                    if (evt->Kind != EventKind::Scroll) continue;
                    if (evt->TargetID != contentElement->ID) continue;

                    ApplyScrollEvent(contentElement, *evt);
                    ConsumeEvent(evt);
                }
            }
        }
    }

    ElementResult Scrollbar(Element* contentElement)
    {
        bool isHorizontal = (contentElement->Layout.Direction == FlexDirection::Row) && contentElement->Geometry.OverflowSize.Width > 0;
        bool hasOverflow = isHorizontal ? contentElement->Geometry.OverflowSize.Width > 0 : contentElement->Geometry.OverflowSize.Height > 0;

        // Exempt the bar from its parent's scrolling and paint above scrolled content.
        Element& sb = MakeElement<ScrollbarResult>(KeyedID(S("__scrollbar"), contentElement->ID.Value), ScrollbarOptions(isHorizontal).Draggable(hasOverflow).RenderBackground(RenderContainerScrollbar));
        auto* renderData = &sb.DataAs<ScrollbarResult>();
        renderData->ContentID = contentElement->ID;
        renderData->Params = ContainerParams(contentElement, isHorizontal);
        sb.Layout.IgnoresParentScroll = 1;
        if (Element* parent = VisualParentOf(&sb)) parent->HasScrollExemptChild = true;

        ElementResult sbSignal = ResultFromElement(&sb);

        return sbSignal;
    }

    namespace
    {
        void RenderAxisScrollbar(Element* element)
        {
            const auto* data = &element->DataAs<ScrollbarResult>();

            const ScrollbarParams* params = &data->Params;
            if (params->ViewportExtent >= params->ContentExtent) return;

            bool isHorizontal = IsHorizontal(*params);
            Rect32 track = TrackRect(element, isHorizontal);
            AxisScrollGeometry geo = ComputeAxisGeometry(*params, TrackExtent(track, isHorizontal));
            if (geo.ThumbSize == 0) return;

            PaintScrollbarThumb(element, AxisThumbRect(track, geo, isHorizontal), isHorizontal);
        }

    } // namespace

    Json::Value ScrollbarResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("viewportExtent"), Json::MakeNumber(data.Params.ViewportExtent));
        Json::ObjectSet(arena, &value, S("contentExtent"), Json::MakeNumber(data.Params.ContentExtent));
        Json::ObjectSet(arena, &value, S("scrollPixels"), Json::MakeNumber(data.Params.ScrollPixels));
        Json::ObjectSet(arena, &value, S("horizontal"), Json::MakeBool(data.Params.Orientation == FlexDirection::Row));
        return value;
    }

    ScrollbarResult Scrollbar(const SChar* id, const ScrollbarParams& params)
    {
        const bool isHorizontal = IsHorizontal(params);
        const bool hasOverflow = params.ContentExtent > params.ViewportExtent;

        Element& sb = MakeElement<ScrollbarResult>(id, ScrollbarOptions(isHorizontal).Draggable(hasOverflow).RenderBackground(RenderAxisScrollbar));
        auto* renderData = &sb.DataAs<ScrollbarResult>();
        renderData->Params = params;
        renderData->ContentID = {};
        auto* interaction = renderData;

        ScrollbarResult result = MakeResult<ScrollbarResult>(ResultFromElement(&sb));
        result.ScrollPixels = params.ScrollPixels;

        if (result.DragStarted() && !GetDragState(sb.ID).Cancelled && hasOverflow)
        {
            Rect32 track = TrackRect(&sb, isHorizontal);
            u32 trackExtent = TrackExtent(track, isHorizontal);
            AxisScrollGeometry geo = ComputeAxisGeometry(params, trackExtent);
            Point32 mouse = TransformPoint(GetDragState(sb.ID).PressPosition, sb.Geometry.CumulativeScrollTransform);

            const Opt<f32> jump = TrackClickScroll(track, geo, isHorizontal, mouse);
            if (jump)
            {
                result.ScrollPixels = *jump;
                result.Changed = true;
            }

            SetDragStartValue(sb.ID, jump.Or(params.ScrollPixels));

            interaction->TrackRect = track;
            interaction->CumulativeScrollTransform = sb.Geometry.CumulativeScrollTransform;
            interaction->ScrollbarID = sb.ID;
        }

        if (IsLeftPointerDragActive(interaction->ScrollbarID))
        {
            AxisScrollGeometry geo = ComputeAxisGeometry(params, TrackExtent(interaction->TrackRect, isHorizontal));

            if (geo.TrackTravel > 0 && geo.MaxScroll > 0.0f)
            {
                result.ScrollPixels = DraggedScroll(GetDragState(sb.ID), geo, isHorizontal, interaction->CumulativeScrollTransform);
                result.Changed = true;
            }
        }

        renderData->Params.ScrollPixels = result.ScrollPixels;
        return result;
    }
}
