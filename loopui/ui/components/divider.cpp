#include "loopui/pch.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

namespace UI
{
    u16 DividerThickness()
    {
        // A rule is the same one design pixel as a control's frame, but unlike that frame it
        // scales: a border is drawn inside a control whose height already grew with the font,
        // where a rule is the only thing on its axis and would read as a hairline crack at a
        // large font if it stayed at one physical pixel. Floored so it survives a font scale
        // below the design size rather than rounding away to nothing.
        return max(c_controlBorderWidth, Sp(c_controlBorderWidth));
    }

    DividerResult Divider(const SChar* id, const DividerOptions& options)
    {
        // A rule arranges no children, so its layout direction is free to mean the only
        // direction a rule has: the one it runs in.
        bool vertical = options.Layout.Direction.Or(Direction::Horizontal) == Direction::Vertical;

        u16 thickness = DividerThickness();

        ElementOptions elementOptions = static_cast<const ElementOptions&>(options);

        // Drawn as a border rather than a background fill. On a box this thin the two produce
        // the same pixels — DrawBorder decomposes into four strips and the three edges with
        // no width emit nothing, leaving exactly the rect a fill would have covered — but a
        // border travels the foreground path, so it is never mistaken for a surface of its
        // own and capped as one when it lands on frost.
        elementOptions.Layout.Border = vertical ? Border(thickness, 0, 0, 0) : Border(0, thickness, 0, 0);
        elementOptions.Style.BorderColor =
            elementOptions.Style.BorderColor.Or(options._Color.Or(Chrome::DividerColor()));

        // The thin axis is the component's to set — a caller-supplied size there would part
        // company with the border and paint a box. The long axis is the caller's.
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

        // A rule is its own thickness or it is not a rule.
        elementOptions.Layout.FlexShrink = elementOptions.Layout.FlexShrink.Or(0.0f);

        Element& element = MakeElement<DividerResult>(id, elementOptions);
        return MakeResult<DividerResult>(ResultFromElement(&element));
    }
}
