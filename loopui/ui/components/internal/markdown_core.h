#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/types/sstring.h"
#include "loopui/renderer/image.h"
#include "loopui/ui/components/internal/text_core.h"

#include <bit>
#include <compare>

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
        Html,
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

    enum class InlineKind : u8 { Emphasis, Strong, Strike, Code, Link, Image, Html, Escape, Entity };

    struct Inline
    {
        InlineKind Kind = InlineKind::Emphasis;
        u32 CodePoint = 0;
        u32 Start = 0;
        u32 TextStart = 0;
        u32 TextEnd = 0;
        u32 End = 0;
        u32 UrlStart = 0;
        u32 UrlEnd = 0;
        u32 TitleStart = 0;
        u32 TitleEnd = 0;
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
    const SChar* TitleOf(const SChar* text, const Inline& link, SArena* arena);

    u32 LanguageLength(const SChar* info, u32 length);
    u32 SplitCells(const SChar* text, const Line& line, TextRange (&cells)[MaxColumns]);
    const SChar* Excerpt(Document* document, const SChar* text, u32 start, u32 end, SArena* arena);

    struct Typography
    {
        Renderer::FontSpec Font = {};
        Font::Family CodeFont = {};
        u16 CodeSize = 0;
        u16 CodeHeader = 0;

        u16 FontSize(f32 multiplier) const { return (u16)(Font.Size * multiplier + 0.5f); }
        u16 Em(f32 multiplier) const { return (u16)RoundToPixel(ToPhysical((f32)Font.Size * multiplier)); }
        f32 LineHeight() const { return (f32)UI::LineHeight::Multiplier(1.5f).Resolve(Font); }
        u16 CodeSizeAt(u16 fontSize) const;
        bool operator==(const Typography&) const = default;
    };

    namespace Style
    {
        inline constexpr f32 HeadingLineHeight = 1.3f;
        inline constexpr f32 CodePadding = 0.75f;
        inline constexpr f32 QuoteIndent = 1.0f;
        inline constexpr f32 ListIndent = 1.75f;

        f32 HeadingSize(u32 level);
        f32 SpaceAbove(bool heading, bool belowHeading, bool apart, bool nested);

        void ApplyCode(TextSpan* span, const Typography& type, u16 fontSize);
        void ApplyLink(TextSpan* span, bool active = false);

        Physical::Rect TaskBox(const Physical::Rect& indent, const Typography& type);
        void DrawMarker(const Container& item, Opt<bool> checked, Physical::Rect indent, const Typography& type);
        void DrawQuoteBar(i32 left, i32 top, i32 bottom);
        void DrawRule(const Physical::Rect& row);
        void DrawCodePanel(const Physical::Rect& rect, const Typography& type, const SChar* language, u32 length);
        void DrawPicture(::Image::Handle image, const Physical::Rect& rect, const Typography& type, const SChar* label, u32 length, bool selected);
    }

    namespace Wysiwyg
    {
        enum class NodeKind : u8
        {
            Paragraph,
            Heading,
            BulletItem,
            OrderedItem,
            TaskItem,
            CodeBlock,
            Html,
            Rule,
            Image,
            Table,
        };

        enum class Align : u8 { None, Left, Center, Right };

        namespace Mark
        {
            inline constexpr u8 None = 0;
            inline constexpr u8 Bold = 1u << 0;
            inline constexpr u8 Italic = 1u << 1;
            inline constexpr u8 Strike = 1u << 2;
            inline constexpr u8 Code = 1u << 3;
            inline constexpr u8 Link = 1u << 4;
            inline constexpr u8 Image = 1u << 5;
            inline constexpr u8 Html = 1u << 6;
        }

        struct TextStyle
        {
            u8 Marks = 0;
            u32 LinkId = UINT32_MAX;
            u32 ImageId = UINT32_MAX;

            bool operator==(const TextStyle&) const = default;
        };

        struct Span
        {
            u32 Start = 0;
            u32 End = 0;
            TextStyle Style = {};
        };

        namespace CharOrigin
        {
            inline constexpr u32 None = UINT32_MAX;
            inline constexpr u32 Restyled = 1u << 31;
            inline constexpr u32 Opaque = 1u << 30;
            inline constexpr u32 Coded = 1u << 29;
            inline constexpr u32 Offset = Coded - 1;
        }

        struct RichText
        {
            const SChar* Text = LOOPUI_S("");
            u32 Length = 0;
            const Span* Spans = nullptr;
            u32 SpanCount = 0;
            const u32* Origins = nullptr;
        };

        struct CellOrigin
        {
            TextRange Text = {};
            u32 Length = 0;
        };

        struct TableData
        {
            u32 ColumnCount = 0;
            u32 RowCount = 0;
            Align Aligns[MaxColumns] = {};
            const RichText* Cells = nullptr;
            const CellOrigin* Origins = nullptr;

            const RichText& Cell(u32 row, u32 col) const { return Cells[row * ColumnCount + col]; }
        };

        struct TextView
        {
            const SChar* Data = LOOPUI_S("");
            u32 Length = 0;
        };

        struct Resource
        {
            TextView Url = {};
            TextView Title = {};
            TextView Label = {};
        };

        struct Nesting
        {
            u8 Depth = 0;
            u8 ListBits = 0;

            bool operator==(const Nesting&) const = default;
            bool IsList(u32 level) const { return (ListBits >> level) & 1; }
            u32 ListDepth() const { return (u32)std::popcount(ListBits); }
            u32 QuoteDepth() const { return Depth - ListDepth(); }
            void Push(bool list) { ListBits |= (u8)(list << Depth++); }
            Nesting Outer(u32 depth) const { return { (u8)depth, (u8)(ListBits & ((1u << depth) - 1)) }; }
            Nesting OuterQuotes() const;
            u32 SharedDepth(const Nesting& other) const;
            void InsertQuote(u32 level);
            void RemoveQuote(u32 level);
        };
        static_assert(MaxDepth <= 8);

        struct InlineOrigin
        {
            u32 Start = 0;
            u32 End = 0;
            u32 First = 0;
            u32 Count = 0;
            TextStyle Outer = {};
            u8 Mark = 0;
            bool Reference = false;
            bool Delimited = false;
        };

        struct BlockOrigin
        {
            u32 Start = 0;
            u32 End = 0;
            CellOrigin Content = {};
            u32 Number = 1;
            Nesting Path = {};
            u8 Indents[MaxDepth] = {};
            NodeKind Kind = NodeKind::Paragraph;
            u8 Level = 0;
            SChar Fence = 0;
            u8 FenceLength = 0;
            u8 Checked : 1 = false;
            u8 Parenthesis : 1 = false;
            u8 Setext : 1 = false;
            u8 Patchable : 1 = false;
            u8 Leads : 1 = false;
            u8 Follows : 1 = false;
            u8 Open : 1 = false;
        };

        struct DefinitionOrigin
        {
            u64 Label = 0;
            TextRange Text = {};
        };

        struct Block
        {
            u32 Id = 0;
            u64 ContentRevision = 1;
            NodeKind Kind = NodeKind::Paragraph;
            u8 Level = 0;
            Nesting Path = {};
            u8 Checked : 1 = false;
            u8 Parenthesis : 1 = false;
            u8 Untouched : 1 = false;
            SChar Bullet = u'-';
            u32 StartNumber = 1;
            u32 Number = 1;
            RichText Content = {};
            TextView Info = {};
            Resource Image = {};
            TextView ImageAlt = {};
            TableData Table = {};
            u32 Origin = UINT32_MAX;
            mutable u8 Escaping = 0;
            mutable u64 EscapingRevision = 0;

            TextView Language() const { return { Info.Data, LanguageLength(Info.Data, Info.Length) }; }
        };

        struct Pos
        {
            u32 Block = 0;
            u32 Row = 0;
            u32 Col = 0;
            u32 Offset = 0;

            auto operator<=>(const Pos&) const = default;
        };

        struct Selection
        {
            Pos Anchor = {};
            Pos Focus = {};
            f32 DesiredX = 0.0f;
            u8 DesiredXValid : 1 = false;

            bool IsEmpty() const { return Anchor == Focus; }
        };

        struct HistoryEntry
        {
            u32 FirstBlock = 0;
            const Block* Before = nullptr;
            u32 BeforeCount = 0;
            const Block* After = nullptr;
            u32 AfterCount = 0;
            Selection BeforeSel = {};
            Selection AfterSel = {};
            u64 TimeUs = 0;
            bool Coalescable = false;
        };

        struct TextLayout
        {
            TextCore::CachedLayout* Cached = nullptr;
            u32 Epoch = 0;
        };

        struct BlockLayout
        {
            u32 BlockId = 0;
            u64 ContentRevision = 0;
            f32 Top = 0.0f;
            f32 Height = 0.0f;
            f32 ContentLeft = 0.0f;
            f32 ContentWidth = 0.0f;
            f32 ContentTop = 0.0f;
            TextLayout Text = {};
            const f32* RowTops = nullptr;
            u32 RowCount = 0;
            const f32* ColLefts = nullptr;
            u32 ColCount = 0;
            const TextLayout* Cells = nullptr;
            bool Measured = false;
        };

        struct Doc
        {
            SArena* DataArena = nullptr;
            SArena* LayoutArena = nullptr;
            SArray<Block> Blocks = {};
            SArray<Resource> Resources = {};
            SArray<SChar> Source = {};
            u32 SourceLength = 0;
            bool CrlfEndings = false;
            bool Fragment = false;
            SArray<BlockOrigin> Origins = {};
            SArray<InlineOrigin> Inlines = {};
            SArray<DefinitionOrigin> Definitions = {};
            u32 NextBlockId = 1;
            u64 Revision = 0;
            size_t LiveDataBytes = 0;
            size_t LiveLayoutBytes = 0;
            Selection Sel = {};
            TextStyle Typing = {};
            u8 HasTypingMarks : 1 = false;
            SArray<HistoryEntry> UndoStack = {};
            u32 UndoPos = 0;
            SString CachedMarkdown = {};
            u64 CachedMarkdownRevision = UINT64_MAX;
            SArray<BlockLayout> Layouts = {};
            f32 TotalHeight = 0.0f;
            f32 LayoutWidth = 0.0f;
            Typography LayoutType = {};
            u32 FontGen = 0;
            u32 MetricsGen = 0;
            u64 LayoutRevision = UINT64_MAX;
            u32 LayoutDirtyFrom = UINT32_MAX;
            u32 LayoutDirtyTo = 0;
            f32 LayoutVisTop = 0.0f;
            f32 LayoutVisBottom = -1.0f;
        };

        struct PaintOptions
        {
            Color TextColor = {};
            const SChar* Placeholder = nullptr;
            bool Editable = false;
            bool Focused = false;
            bool ShowCaret = false;
        };

        struct ImageInfo
        {
            ::Image::Handle Handle = {};
            u32 Width = 0;
            u32 Height = 0;
        };
        using ImageResolver = ImageInfo (*)(void* userData, const SChar* url);
        using CodeHighlightFn = void (*)(void* userData, const SChar* lang, u32 langLen,
            const SChar* text, u32 textLen, u32 blockStart, TextHighlightSink* sink);

        struct RenderCallbacks
        {
            ImageResolver ResolveImage = nullptr;
            void* ImageUserData = nullptr;
            CodeHighlightFn HighlightCode = nullptr;
            void* CodeUserData = nullptr;
            TextHighlightCallback HighlightText = nullptr;
            void* TextUserData = nullptr;
        };

        struct ActiveInfo
        {
            NodeKind Block = NodeKind::Paragraph;
            u8 HeadingLevel = 0;
            u8 QuoteDepth = 0;
            u8 ListDepth = 0;
            u8 Marks = 0;
            u32 LinkId = UINT32_MAX;
            bool TaskChecked = false;
            bool InTable = false;
        };

        struct HitResult
        {
            Pos Position = {};
            bool HitTaskCheckbox = false;
            u32 TaskBlock = UINT32_MAX;
            const SChar* LinkUrl = nullptr;
            const SChar* ImageUrl = nullptr;
            u32 ImageBlock = UINT32_MAX;
        };

        void Init(Doc* doc);
        void Release(Doc* doc);

        const SChar* UrlOf(const Doc& doc, u32 linkId);

        void Parse(Doc* doc, const SChar* markdown, u32 length);
        void Append(Doc* doc, const SChar* text, u32 length);
        SString Serialize(const Doc& doc, SArena* arena);
        const SChar* CachedMarkdown(Doc* doc, u32* outLength = nullptr);

        SString PlainText(const Doc& doc, SArena* arena);
        SString SelectedPlainText(const Doc& doc, SArena* arena);
        SString SelectedMarkdown(const Doc& doc, SArena* arena);

        u32 VisibleLength(const Doc& doc);
        u32 PosToOffset(const Doc& doc, Pos pos);
        Pos OffsetToPos(const Doc& doc, u32 offset);

        bool CanUndo(const Doc& doc);
        bool CanRedo(const Doc& doc);
        bool Undo(Doc* doc);
        bool Redo(Doc* doc);

        ActiveInfo QueryActive(const Doc& doc);

        bool InsertText(Doc* doc, const SChar* text, u32 length, bool applyInputRules = true);
        bool InsertNewline(Doc* doc, bool shift = false);
        bool Delete(Doc* doc, bool forward, Input::Unit unit = Input::Unit::Char, const Typography* type = nullptr);
        bool HandleTab(Doc* doc, bool shift);
        bool ToggleMark(Doc* doc, u8 mark);
        bool SetLink(Doc* doc, const SChar* url, u32 urlLen, const SChar* text = nullptr, u32 textLen = 0);
        bool RemoveLink(Doc* doc);
        bool SetHeading(Doc* doc, u32 level);
        bool ToggleBlock(Doc* doc, NodeKind kind, bool toggleQuote = false);
        bool Indent(Doc* doc, bool inward);
        bool ToggleTask(Doc* doc, u32 blockIndex);
        bool SetCodeLanguage(Doc* doc, u32 blockIndex, const SChar* lang, u32 length);
        bool InsertRule(Doc* doc);
        bool InsertTable(Doc* doc, u32 columns, u32 rows);
        bool InsertImage(Doc* doc, const SChar* url, u32 urlLen, const SChar* alt, u32 altLen);
        bool UpdateImage(Doc* doc, u32 blockIndex, const SChar* url, u32 urlLen, const SChar* alt, u32 altLen);
        bool InsertTableRow(Doc* doc, bool after);
        bool DeleteTableRow(Doc* doc);
        bool InsertTableColumn(Doc* doc, bool after);
        bool DeleteTableColumn(Doc* doc);
        bool SetTableColumnAlign(Doc* doc, Align align);
        void SelectAll(Doc* doc);
        void ClearSelection(Doc* doc);
        bool PasteText(Doc* doc, const SChar* text, u32 length);

        void RescaleLayout(Doc* doc, f32 ratio);
        f32 LayoutDocument(Doc* doc, f32 width, const Typography& type, const RenderCallbacks& callbacks, f32 scrollY, f32 viewportHeight);
        void VisibleBlockRange(const Doc& doc, f32 scrollY, f32 viewportHeight, u32* outFirst, u32* outLast);
        Physical::Rect BlockRect(const Doc& doc, u32 blockIndex, Physical::Rect contentOrigin, f32 scrollY);
        Physical::Rect CaretRect(Doc* doc, Pos pos, const Typography& type, Physical::Rect contentOrigin, f32 scrollY);
        HitResult HitTest(Doc* doc, Physical::Point point, const Typography& type, Physical::Rect contentOrigin, f32 scrollY);
        void Navigate(Doc* doc, const Input::NavigateInfo& nav, const Typography& type, f32 viewportHeight);
        void SelectWordAt(Doc* doc, Pos pos);
        void SelectBlockAt(Doc* doc, u32 blockIndex);
        void Paint(Doc* doc, const Typography& type, const PaintOptions& options, const RenderCallbacks& callbacks,
            Physical::Rect contentOrigin, Physical::Rect clipRect, f32 scrollY);
    }
}
