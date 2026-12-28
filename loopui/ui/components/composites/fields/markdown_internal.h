#pragma once
#include "loopui/ui/components/composites/fields/markdown.h"
#include "loopui/ui/components/internal/text_core.h"

namespace UI::Markdown
{
    Element* ReaderElement(const State* state);
    TextCore::Selection* ReaderSelection(State* state);
    u32 ReaderLength(const State* state);
    u32 ReaderOffsetAt(State* state, Physical::Point point);
    bool CopiesMarkdown(const State* state);
    TextEditor::TextView CopyOfSelection(State* state, bool markdown, SArena* arena);
}
