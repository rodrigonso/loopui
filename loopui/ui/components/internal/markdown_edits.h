#pragma once

#include "loopui/ui/components/internal/markdown_core.h"

namespace UI::MarkdownEdits
{
    struct Source
    {
        MarkdownCore::Document* Document = nullptr;
        const SChar* Text = nullptr;
        u32 Length = 0;
    };

    struct Selection
    {
        u32 Cursor = 0;
        u32 Mark = 0;

        u32 Low() const { return Cursor < Mark ? Cursor : Mark; }
        u32 High() const { return Cursor < Mark ? Mark : Cursor; }
        bool IsEmpty() const { return Cursor == Mark; }
    };

    struct Change
    {
        u32 Start = 0;
        u32 End = 0;
        const SChar* Text = nullptr;
        u32 Length = 0;
        Selection After = {};
    };

    u32 ContentStart(const MarkdownCore::Line& line);
    bool IsInList(const MarkdownCore::Line& line);

    Opt<Change> BreakLine(const Source& source, Selection selection, SArena* arena);
    Opt<Change> Delete(const Source& source, Selection selection, bool forward, SArena* arena);

    Opt<Change> Nest(const Source& source, Selection selection, bool inward, SArena* arena);
    Opt<Change> ToggleInline(const Source& source, Selection selection, MarkdownCore::InlineKind kind, SArena* arena);
    Opt<Change> SetHeading(const Source& source, Selection selection, u32 level, SArena* arena);
}
