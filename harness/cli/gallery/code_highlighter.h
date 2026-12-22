#pragma once
#include "loopui/loopui.h"

namespace CodeHighlighter
{
    void Highlight(void* userData, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink);
}
