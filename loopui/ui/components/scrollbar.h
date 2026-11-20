#pragma once
#include "loopui/ui/ui.h"

namespace UI
{
    static constexpr u16 c_scrollbarWidthDesign = 8;

    static constexpr u16 c_scrollbarOverlayInsetDesign = 2;

    static constexpr u16 c_scrollbarOverlayThinDesign = 3;

    static constexpr u16 c_scrollbarMinThumbDesign = 40;

    u16 CapsuleRadius(f32 thickness);

    struct ScrollbarParams
    {
        f32 ViewportExtent = 0.0f;
        f32 ContentExtent = 0.0f;
        f32 ScrollPixels = 0.0f;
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

        f32 ScrollPixels = 0.0f;
        u8 Changed : 1 = false;
    };

    ScrollbarResult Scrollbar(const SChar* id, const ScrollbarParams& params);

    void ResolveScrollInput(Element* contentElement, bool hasScrollbar);
    ElementResult Scrollbar(Element* contentElement);
}
