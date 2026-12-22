#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"

namespace UI::MarkdownCore
{
    inline constexpr u32 MaxDepth = 8;
    inline constexpr u32 MaxInlineLines = 64;
    inline constexpr u32 MaxColumns = 32;

    enum class ContainerKind : u32 { Quote, Bullet, Ordered };

    struct Container
    {
        ContainerKind Kind : 2 = ContainerKind::Quote;
        u32 Parenthesis : 1 = false;
        u32 Indent : 5 = 0;
        u32 Number : 24 = 0;

        bool operator==(const Container&) const = default;
    };
    static_assert(sizeof(Container) == 4);

    enum class BlockKind : u8
    {
        Blank,
        Paragraph,
        Heading,
        SetextUnderline,
        Rule,
        FenceOpen,
        FenceClose,
        Code,
        TableHeader,
        TableDelimiter,
        TableRow,
        Definition,
        Pending,
    };

    struct Line
    {
        u32 Start = 0;
        u32 Length = 0;
        u32 PrefixEnd = 0;
        u32 TextStart = 0;
        u32 TextEnd = 0;
        Container Containers[MaxDepth] = {};
        u8 Depth = 0;
        u8 FirstOpened = 0;
        BlockKind Kind = BlockKind::Blank;
        u8 Level = 0;
        SChar FenceChar = 0;
        u8 FenceIndent = 0;
        u8 Continues : 1 = false;
        u8 Setext : 1 = false;
        u8 Fenced : 1 = false;
        u8 EmptyItem : 1 = false;
        u8 Task : 1 = false;
        u8 Checked : 1 = false;
        u8 HasBracket : 1 = false;
        u8 Long : 1 = false;
        u8 HardBreak : 1 = false;

        u32 End() const { return Start + Length; }
        bool operator==(const Line&) const = default;
    };

    inline bool IsCode(const Line& line)
    {
        return line.Kind == BlockKind::Code || line.Kind == BlockKind::FenceOpen || line.Kind == BlockKind::FenceClose;
    }

    inline bool IsTable(const Line& line)
    {
        return line.Kind == BlockKind::TableHeader || line.Kind == BlockKind::TableDelimiter || line.Kind == BlockKind::TableRow;
    }

    struct LineRange
    {
        u32 First = 0;
        u32 End = 0;
    };

    struct TextRange
    {
        u32 Start = 0;
        u32 End = 0;

        bool Touches(u32 start, u32 end) const { return start <= End && end >= Start; }
    };

    enum class InlineKind : u8 { Emphasis, Strong, Strike, Code, Link, Image, Escape, Entity };

    struct Inline
    {
        InlineKind Kind = InlineKind::Emphasis;
        SChar Char = 0;
        u32 Start = 0;
        u32 TextStart = 0;
        u32 TextEnd = 0;
        u32 End = 0;
        u32 UrlStart = 0;
        u32 UrlEnd = 0;
    };

    struct InlineBlock
    {
        LineRange Lines = {};
        const Inline* Items = nullptr;
        u32 Count = 0;
    };

    struct Definition
    {
        u64 Label = 0;
        u32 Line = 0;
    };

    struct Document
    {
        SArray<Line> Lines = {};
        SArray<Definition> Definitions = {};
        u64 DefinitionsHash = 0;
        SArena* InlineArena = nullptr;
        InlineBlock Inlines = {};
        bool Streaming = false;
    };

    struct Edit
    {
        u32 Start = 0;
        u32 OldLength = 0;
        u32 NewLength = 0;
    };

    void Release(Document* document);
    LineRange Update(Document* document, const SChar* text, u32 length, Edit edit, bool streaming = false);

    u32 LineAt(const Document& document, u32 offset);
    LineRange ParagraphOf(const Document& document, u32 line);
    const InlineBlock& InlinesOf(Document* document, const SChar* text, u32 line);
    const SChar* UrlOf(const SChar* text, const Inline& link, SArena* arena);

    u32 SplitCells(const SChar* text, const Line& line, TextRange (&cells)[MaxColumns]);
}
