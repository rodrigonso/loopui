#include "loopui/pch.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/chrome.h"

namespace UI
{
    u16 DividerThickness()
    {
        return max(c_controlBorderWidth, Sp(c_controlBorderWidth));
    }

    DividerResult Divider(const SChar* id, const DividerOptions& options)
    {
        bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;

        u16 thickness = DividerThickness();

        ElementOptions elementOptions = options;

        elementOptions.Layout.Border = vertical ? Border(0, 0, 0, thickness) : Border(thickness, 0, 0, 0);
        elementOptions.Style.BorderColor =
            elementOptions.Style.BorderColor.Or(options._Color.Or(Chrome::DividerColor()));

        if (vertical)
        {
            elementOptions.Layout.Width = SizePixels(thickness);
            elementOptions.Layout.Height = elementOptions.Layout.Height.Or(SizeFill());
        }
        else
        {
            elementOptions.Layout.Height = SizePixels(thickness);
            elementOptions.Layout.Width = elementOptions.Layout.Width.Or(SizeFill());
        }

        elementOptions.Layout.FlexShrink = elementOptions.Layout.FlexShrink.Or(0.0f);

        Element& element = MakeElement<DividerResult>(id, elementOptions);
        return MakeResult<DividerResult>(ResultFromElement(&element));
    }
}
