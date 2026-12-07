#include "loopui/pch.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    void Internal::ApplyInheritedStyle(Element& element, const ElementOptionsData& options, bool inheritOverflow)
    {
        {
            InheritedStyle style = {};
            bool pushStyle = false;

            if (options._Size)
            {
                ComponentSize specSize = *options._Size;
                ComponentMetrics metrics = GetComponentMetrics(specSize);

                const bool row = element.Layout.Direction == FlexDirection::Row;
                if (!(row ? options.Layout.ColumnGap : options.Layout.RowGap)) element.Layout.Gap = metrics.Gap;
                if (!options.Layout.Padding) element.Layout.Padding = metrics.Insets;

                style.Size = *options._Size;
                pushStyle = true;
            }

            const ElementText& text = options.Text;
            if (text.FontColor || text.FontFamily || text.FontSize || text.StyleFlags || text.Alignment || text.Wrapping
                || (inheritOverflow && text.Overflow))
            {
                style.FontColor = text.FontColor;
                // Copied for the frame: the family the caller named may not outlive this call.
                if (text.FontFamily) style.FontFamily = SString_Cstr(SString_FromCStr(GetArena(), text.FontFamily));
                style.FontSize = text.FontSize;
                if (text.StyleFlags) style.StyleFlags = (u16)(*text.StyleFlags & InheritedStyleFlags);
                style.TextAlign = text.Alignment;
                style.Wrapping = text.Wrapping;
                if (inheritOverflow) style.Overflow = text.Overflow;
                pushStyle = true;
            }

            if (pushStyle)
            {
                PushInheritedStyle(style);
            }
            element.PushedInheritedStyle = pushStyle;
        }
    }

    namespace
    {
        Element& FinishBeginContainer(Element& element, const ElementOptionsData& options)
        {
            const bool wantsScroll = (*options.Layout.Overflow == Overflow::Auto || *options.Layout.Overflow == Overflow::Scroll);
            if (wantsScroll)
            {
                element.OwnsScroll = 1;
                ResolveScrollInput(&element);
            }
            BeginParent(&element);

            Internal::ApplyInheritedStyle(element, options);
            return element;
        }
    }

    Element& BeginContainer(const SChar* id, const ElementOptionsData& options, const ElementType& type)
    {
        return FinishBeginContainer(MakeElement(id, options, type), options);
    }

    Element& BeginContainer(const SChar* prefix, u64 key, const ElementOptionsData& options, const ElementType& type)
    {
        return FinishBeginContainer(MakeElement(prefix, key, options, type), options);
    }

    ElementResult EndContainer()
    {
        Element* el = GetCurrentParent();
        S_FAIL_IF(!el || el == GetRootElement(),
            S("An End call has no matching Begin: no element is open. Look for an End called twice, or a Begin that was skipped."));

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
