#pragma once

#include "loopui/ui/components/internal/markdown_core.h"

namespace UI::MarkdownEdits
{
    struct Source
    {
        MarkdownCore::Document* Document = nullptr;
        const SChar* Text = nullptr;
        u32 Length = 0;
        bool HideMarkers = false;
        MarkdownCore::TextRange Opened = {};
    };

    struct Selection
    {
        u32 Cursor = 0;
        u32 Mark = 0;

        u32 Low() const { return Cursor < Mark ? Cursor : Mark; }
        u32 High() const { return Cursor < Mark ? Mark : Cursor; }
        bool IsEmpty() const { return Cursor == Mark; }
    };

    using Formats = u8;
    constexpr Formats FormatOf(MarkdownCore::InlineKind kind) { return (Formats)(1u << (u32)kind); }

    struct Change
    {
        u32 Start = 0;
        u32 End = 0;
        const SChar* Text = nullptr;
        u32 Length = 0;
        Selection After = {};
        Opt<Formats> Typing = {};
    };

    bool IsHidden(const Source& source, const MarkdownCore::InlineBlock& inlines, const MarkdownCore::Inline& item);
    bool IsUnfinished(const Source& source, const MarkdownCore::InlineBlock& inlines, const MarkdownCore::Inline& item);

    u32 ContentStart(const MarkdownCore::Line& line, bool hideMarkers);
    bool IsInList(const MarkdownCore::Line& line);
    bool IsInWord(const Source& source, u32 offset);
    const MarkdownCore::Inline* Enclosing(const MarkdownCore::InlineBlock& inlines, MarkdownCore::InlineKind kind, u32 start, u32 end);

    u32 CaretStop(const Source& source, u32 offset);
    Formats FormatsAt(const Source& source, u32 offset);
    const SChar* Copy(const Source& source, Selection selection, SArena* arena);
    const SChar* Excerpt(const Source& source, Selection selection, SArena* arena);

    Opt<Change> Replace(const Source& source, Selection selection, const SChar* text, u32 length, Opt<Formats> formats, SArena* arena);
    Opt<Change> BreakLine(const Source& source, Selection selection, SArena* arena);
    Opt<Change> Delete(const Source& source, Selection selection, bool forward, SArena* arena);

    Opt<Change> Nest(const Source& source, Selection selection, bool inward, SArena* arena);
    Opt<Change> ToggleInline(const Source& source, Selection selection, MarkdownCore::InlineKind kind, SArena* arena);
    Opt<Change> SetHeading(const Source& source, Selection selection, u32 level, SArena* arena);
}
