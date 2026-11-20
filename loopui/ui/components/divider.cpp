#include "loopui/pch.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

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

        ElementOptions elementOptions = static_cast<const ElementOptions&>(options);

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
