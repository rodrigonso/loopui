#include "loopui/pch.h"
#include "loopui/ui/components/internal/component.h"

namespace UI
{
    ControlMetrics GetControlMetrics(Opt<ComponentSize> size)
    {
        const ComponentSize resolved = EffectiveComponentSize(size);
        const ComponentMetrics metrics = GetComponentMetrics(resolved);
        return {
            metrics.Insets,
            metrics.Gap,
            ComputeControlHeight(resolved),
            ControlCornerRadius(resolved),
            c_controlBorderWidth,
        };
    }
}
