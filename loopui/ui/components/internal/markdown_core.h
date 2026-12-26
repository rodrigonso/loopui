#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/types/sstring.h"
#include "loopui/renderer/image.h"
#include "loopui/ui/components/internal/text_core.h"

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

    u32 SplitCells(const SChar* text, const Line& line, TextRange (&cells)[MaxColumns]);
    const SChar* Excerpt(Document* document, const SChar* text, u32 start, u32 end, SArena* arena);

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

        struct RichText
        {
            const SChar* Text = LOOPUI_S("");
            u32 Length = 0;
            const Span* Spans = nullptr;
            u32 SpanCount = 0;
        };

        struct TableData
        {
            u32 ColumnCount = 0;
            u32 RowCount = 0;
            Align Aligns[MaxColumns] = {};
            const RichText* Cells = nullptr;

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
        };

        struct Block
        {
            u32 Id = 0;
            u64 ContentRevision = 1;
            NodeKind Kind = NodeKind::Paragraph;
            u8 Level = 0;
            u8 QuoteDepth = 0;
            u8 ListDepth = 0;
            u8 Checked : 1 = false;
            u8 Parenthesis : 1 = false;
            u32 StartNumber = 1;
            u32 Number = 1;
            RichText Content = {};
            TextView Language = {};
            Resource Image = {};
            TextView ImageAlt = {};
            TableData Table = {};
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

        struct BlockLayout
        {
            u32 BlockId = 0;
            u64 ContentRevision = 0;
            f32 Top = 0.0f;
            f32 Height = 0.0f;
            f32 ContentLeft = 0.0f;
            f32 ContentWidth = 0.0f;
            f32 ContentTop = 0.0f;
            TextCore::CachedLayout* Cached = nullptr;
            u32 CachedEpoch = 0;
            const f32* RowTops = nullptr;
            u32 RowCount = 0;
            const f32* ColLefts = nullptr;
            u32 ColCount = 0;
            TextCore::CachedLayout** CellLayouts = nullptr;
            u32* CellEpochs = nullptr;
            bool Measured = false;
        };

        struct Doc
        {
            SArena* DataArena = nullptr;
            SArena* LayoutArena = nullptr;
            SArray<Block> Blocks = {};
            SArray<Resource> Resources = {};
            u32 NextBlockId = 1;
            u64 Revision = 0;
            size_t LiveDataBytes = 0;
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
            u32 LayoutThemeKey = 0;
            u32 FontGen = 0;
            u32 MetricsGen = 0;
            u64 LayoutRevision = UINT64_MAX;
            u32 LayoutDirtyFrom = UINT32_MAX;
            u32 LayoutDirtyTo = 0;
            f32 LayoutVisTop = 0.0f;
            f32 LayoutVisBottom = -1.0f;
        };

        struct Theme
        {
            Renderer::FontSpec BodyFont = {};
            Renderer::FontSpec CodeFont = {};
            Renderer::FontSpec CodeHeaderFont = {};
            f32 LineHeight = 0.0f;
            f32 CodeLineHeight = 0.0f;
            f32 BlockGap = 0.0f;
            f32 ListGap = 0.0f;
            f32 IndentStep = 0.0f;
            f32 QuoteGap = 0.0f;
            f32 QuoteBarWidth = 0.0f;
            f32 QuoteBarInset = 0.0f;
            f32 CodePadX = 0.0f;
            f32 CodePadY = 0.0f;
            f32 CodeHeaderHeight = 0.0f;
            f32 CodeHeaderReserve = 0.0f;
            f32 TableCellPadX = 0.0f;
            f32 TableCellPadY = 0.0f;
            f32 ImageMaxHeight = 0.0f;
            f32 Radius = 0.0f;
            u16 InlineCodePadX = 0;
            u16 InlineCodeRadius = 0;
            Color TextColor = {};
            Color MutedColor = {};
            Color AccentColor = {};
            Color LinkUnderlineColor = {};
            Color CodeBg = {};
            Color CodeBorder = {};
            Color CodeText = {};
            Color InlineCodeBg = {};
            Color QuoteBarColor = {};
            Color RuleColor = {};
            Color TableBorder = {};
            Color TableHeaderBorder = {};
            Color TableHeaderBg = {};
            Color TableActiveCellBg = {};
            Color SelectionColor = {};
            Color CaretColor = {};
            Color PlaceholderColor = {};
            Color CheckboxBorder = {};
            Color CheckboxFill = {};
            Color CheckboxMark = {};
            bool ShowCodeHeaders = false;
            u32 Key = 0;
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
        bool Delete(Doc* doc, bool forward, Input::Unit unit = Input::Unit::Char, const Theme* theme = nullptr);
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

        void LayoutDocument(Doc* doc, f32 width, const Theme& theme, const RenderCallbacks& callbacks, f32 scrollY, f32 viewportHeight);
        void VisibleBlockRange(const Doc& doc, f32 scrollY, f32 viewportHeight, u32* outFirst, u32* outLast);
        Rect32 BlockRect(const Doc& doc, u32 blockIndex, Rect32 contentOrigin, f32 scrollY);
        Rect32 CaretRect(Doc* doc, Pos pos, const Theme& theme, Rect32 contentOrigin, f32 scrollY);
        HitResult HitTest(Doc* doc, Point32 point, const Theme& theme, Rect32 contentOrigin, f32 scrollY);
        void Navigate(Doc* doc, const Input::NavigateInfo& nav, const Theme& theme, f32 viewportHeight);
        void SelectWordAt(Doc* doc, Pos pos);
        void SelectBlockAt(Doc* doc, u32 blockIndex);
        void Paint(Doc* doc, const Theme& theme, const RenderCallbacks& callbacks, Rect32 contentOrigin, Rect32 clipRect, f32 scrollY,
            bool focused, bool showCaret, const SChar* placeholder);
    }
}
