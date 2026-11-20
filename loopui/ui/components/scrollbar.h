#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    static constexpr u16 c_scrollbarWidthDesign = 8;

    // Gap an overlay bar keeps from the trailing edge it floats against. Scaled through Sp().
    static constexpr u16 c_scrollbarOverlayInsetDesign = 2;

    // Resting thickness of an overlay bar, before the pointer thickens it. Scaled through Sp().
    static constexpr u16 c_scrollbarOverlayThinDesign = 3;

    // Design-pixel floor for the thumb, so a huge content range still leaves something
    // grabbable. Scaled through Sp() at use.
    static constexpr u16 c_scrollbarMinThumbDesign = 40;

    // Half a thickness, rounded up: the radius that turns a bar of that thickness into a capsule.
    u16 CapsuleRadius(f32 thickness);

    // A scrollbar for components that scroll their own content instead of sitting inside a
    // scrolling Container (list/tree/table views, the text editor).
    //
    // The caller keeps owning the scroll position in whatever unit suits it — rows, scroll
    // points, pixels — and converts to pixels for the round trip: pass the current offset in,
    // and write Result.ScrollPixels back when Changed is set.
    //
    // Extents are along the scroll axis: height for a vertical bar, width for a horizontal one.
    struct ScrollbarParams
    {
        f32 ViewportExtent = 0.0f; // visible extent
        f32 ContentExtent = 0.0f;  // total extent; the scrollable range is the difference
        f32 ScrollPixels = 0.0f;   // current offset, within [0, ContentExtent - ViewportExtent]
        FlexDirection Orientation = FlexDirection::Column;
        u16 MinThumbDesign = c_scrollbarMinThumbDesign;
    };

    struct ScrollbarResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("scrollbar");
        struct Data
        {
            ScrollbarParams Params = {};
            ElementID ContentID = {};
            Rect32 TrackRect = {};
            Transform32 CumulativeScrollTransform = {};
            ElementID ScrollbarID = {};
            u32 Viewport = 0;
            u32 Overflow = 0;
            bool IsHorizontal = false;
            bool HasGeometry = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        f32 ScrollPixels = 0.0f; // requested offset; equals the input when Changed is false
        u8 Changed : 1 = false;
    };

    // Emits the scrollbar element and resolves both click-to-page and thumb dragging.
    // Collapses to zero thickness when the content fits, so it can be emitted unconditionally.
    ScrollbarResult Scrollbar(const SChar* id, const ScrollbarParams& params);

    // Scrollbar for a scrolling Container, driven by the content element's own overflow.
    void ResolveScrollInput(Element* contentElement, bool hasScrollbar);
    ElementResult Scrollbar(Element* contentElement);
}
