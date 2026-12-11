#include "loopui/pch.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/scrollbar.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    void Internal::ApplyInheritedStyle(Element& element, const ElementOptionsData& options, bool inheritOverflow)
    {
        const bool hasText = options.Text.HasInherited(inheritOverflow);
        if (!options._Size && !hasText)
        {
            element.PushedInheritedStyle = false;
            return;
        }

        InheritedStyle style = {};
        if (options._Size)
        {
            ComponentSize specSize = *options._Size;
            ComponentMetrics metrics = GetComponentMetrics(specSize);

            const bool row = element.Layout.Direction == FlexDirection::Row;
            if (!(row ? options.Layout.ColumnGap : options.Layout.RowGap)) element.Layout.Gap = metrics.Gap;
            if (!options.Layout.Padding) element.Layout.Padding = metrics.Insets;

            style.Size = *options._Size;
        }

        if (hasText)
        {
            style.Text = options.Text;
            style.Text.MaxLines = 0;
            style.Text.Decorations = Renderer::TextDecoration_None;
            style.Text.DecorationColor = {};
            style.Text.DecorationThickness = 0.0f;
            style.Text.ExtMask &= (u8)~(ElementText::Ext_Decorations | ElementText::Ext_DecorationColor
                                        | ElementText::Ext_DecorationThickness | ElementText::Ext_MaxLines);
            if (!inheritOverflow) style.Text.Overflow = {};
            // Copied for the frame: the family the caller named may not outlive this call.
            if (options.Text.FontFamily) style.Text.FontFamily = SString_Cstr(SString_FromCStr(GetArena(), options.Text.FontFamily));
        }

        PushInheritedStyle(style);
        element.PushedInheritedStyle = true;
    }

    namespace
    {
        Element& FinishBeginContainer(Element& element, const ElementOptionsData& options)
        {
            const bool wantsScroll = element.Layout.Overflow == Overflow::Auto || element.Layout.Overflow == Overflow::Scroll;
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
