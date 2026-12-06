#pragma once
#include "loopui/ui/components/primitives/text.h"

namespace UI::Internal
{
    bool PrepareLabel(TextResult::Data* data, SString string, const ElementOptions& options);
    Size32 MeasureLabel(LayoutNode* node, TextResult::Data* data, Constraints constraints);
    void DrawLabel(TextResult::Data* data, const Rect32& rect);
    void ReleaseTextFrameResources();
    void ShutdownText();
}
