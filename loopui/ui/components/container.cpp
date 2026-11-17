#include "loopui/pch.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/scrollbar.h"
#include "loopui/ui/components/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        // Push inherited style and auto-apply the size's layout defaults.
        // Marks the element so EndContainer knows to pop.
        void ApplyInheritedStyle(Element& element, const ElementOptions& options)
        {
            InheritedStyle style = {};
            bool pushStyle = false;

            if (options._Size)
            {
                ComponentSize specSize = *options._Size;
                ComponentMetrics metrics = GetComponentMetrics(specSize);

                if (!options.Layout.Gap) element.Layout.Gap = metrics.Gap;
                if (!options.Layout.Padding) element.Layout.Padding = metrics.Insets;

                style.Size = *options._Size;
                pushStyle = true;
            }

            if (pushStyle)
            {
                PushInheritedStyle(style);
            }
            element.PushedInheritedStyle = pushStyle;
        }
    } // namespace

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

        ApplyInheritedStyle(element, options);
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
