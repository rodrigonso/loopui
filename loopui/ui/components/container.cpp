#include "loopui/pch.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/ui/components/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    // Push inherited style and auto-apply the size's layout defaults.
    // Marks the element so its End knows to pop.
    void Internal::ApplyInheritedStyle(Element& element, const ElementOptions& options)
    {
        {
            InheritedStyle style = {};
            bool pushStyle = false;

            if (options._Size)
            {
                ComponentSize specSize = *options._Size;
                ComponentMetrics metrics = GetComponentMetrics(specSize);

                // The gap along the flow: between columns in a row, between rows in a column.
                const bool row = element.Layout.Direction == FlexDirection::Row;
                if (!(row ? options.Layout.ColumnGap : options.Layout.RowGap)) element.Layout.Gap = metrics.Gap;
                if (!options.Layout.Padding) element.Layout.Padding = metrics.Insets;

                style.Size = *options._Size;
                pushStyle = true;
            }

            // The text style the container's options set, for the texts and icons inside it.
            const ElementText& text = options.Text;
            if (text.FontColor || text.FontFamily || text.FontSize || text.StyleFlags || text.Alignment || text.Wrapping)
            {
                style.FontColor = text.FontColor;
                // Copied for the frame: the family the caller named may not outlive this call.
                if (text.FontFamily) style.FontFamily = SString_Cstr(SString_FromCStr(GetArena(), text.FontFamily));
                style.FontSize = text.FontSize;
                if (text.StyleFlags) style.StyleFlags = (u16)(*text.StyleFlags & InheritedStyleFlags);
                style.TextAlign = text.Alignment;
                style.Wrapping = text.Wrapping;
                pushStyle = true;
            }

            if (pushStyle)
            {
                PushInheritedStyle(style);
            }
            element.PushedInheritedStyle = pushStyle;
        }
    }

    Element& BeginContainer(const SChar* id, const ElementOptions& options, const ElementType& type)
    {
        Element& element = MakeElement(id, options, type);

        // A scrolling container needs nothing wrapped around it. Its bar is an absolute,
        // scroll-exempt child emitted in EndContainer: it takes no layout space, so the
        // element the caller asked for is the element that scrolls and the element the
        // caller's children land in.
        const bool wantsScroll = (*options.Layout.Overflow == Overflow::Auto || *options.Layout.Overflow == Overflow::Scroll);
        if (wantsScroll)
        {
            ResolveScrollInput(&element, !element.Behavior.HideScrollbar);
        }
        BeginParent(&element);

        Internal::ApplyInheritedStyle(element, options);
        return element;
    }

    ElementResult EndContainer()
    {
        Element* el = GetCurrentParent();
        S_FAIL_IF(!el || el == GetRootElement(),
            S("An End call has no matching Begin: no element is open. Look for an End called twice, or a Begin that was skipped."));

        // The style pop comes first: the bar is chrome, not content, and must not inherit
        // the component size the container pushed for its children.
        if (el->PushedInheritedStyle) PopInheritedStyle();

        const bool scrolls = el->Layout.Overflow == Overflow::Auto || el->Layout.Overflow == Overflow::Scroll;
        if (scrolls && !el->Behavior.HideScrollbar)
        {
            Scrollbar(el);
        }

        EndParent();
        return ResultFromElement(el);
    }
}
