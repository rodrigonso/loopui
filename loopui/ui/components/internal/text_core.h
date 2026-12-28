#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/types/sstring.h"
#include "loopui/renderer/text_internal.h"
#include "loopui/ui/ui.h"

namespace UI::TextCore
{
    struct State;
    struct Run;
    struct Paragraph;
    struct ParagraphCache;
    struct CachedLayout;

    inline constexpr size_t ReflowMetricMemoryBudget = 4u * 1024u * 1024u;
    inline constexpr size_t FullShapeMemoryBudget = 512u * 1024u;
    inline constexpr size_t EditorShapeMemoryBudget = 2u * 1024u * 1024u;
    inline constexpr u32 EditorRunLimit = 128;
    inline constexpr u32 WidthProbeLimit = 256;
    inline constexpr u32 WidthUnitLimit = 16384;
    inline constexpr size_t DocumentBufferReserve = 256ull * 1024ull * 1024ull;
    inline constexpr size_t FieldBufferReserve = 8ull * 1024ull * 1024ull;
    inline constexpr size_t DocumentUndoBudget = 4ull * 1024ull * 1024ull;
    inline constexpr size_t FieldUndoBudget = 256ull * 1024ull;

    struct ShapedRange
    {
        Run* Text = nullptr;
        u32 Start = 0;
        u32 Length = 0;
        f32 Left = 0.0f;
        f32 Width = 0.0f;
        const u32* VisualClusters = nullptr;
        u32 VisualClusterCount = 0;
    };
    struct PreparedRange
    {
        ShapedRange View = {};
    };

    f32 Measure(const Run& run, u32 start, u32 length);
    const SChar* RunText(const Run& run);
    u32 RunLength(const Run& run);

    void Draw(const PreparedRange* range, Physical::Rect rect, Color color,
        Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible, u8 decorations = Renderer::TextDecoration_None,
        Opt<Color> decorationColor = {}, f32 decorationThickness = 0.0f);

    struct LabelMetrics
    {
        Renderer::InlineMetrics Face = {};
        u8 HasBreakOpportunity : 1 = false;
        u8 HasTrailingSpace : 1 = false;
    };
    Run* AcquireLabelRun(const Renderer::Text::ShapeRequest& request, u32* outEpoch, LabelMetrics* outMetrics);
    bool TryReuseLabelRun(Run* run, u32 epoch, const SChar* text, u32 length, LabelMetrics* outMetrics);
    PreparedRange* PrepareLabelWhole(Run* run, Renderer::TextOverflow overflow);

    struct Config
    {
        u8 Editable : 1 = false;
        u8 Multiline : 1 = false;
        u8 ReadOnly : 1 = false;
        u8 Masked : 1 = false;
        u8 DocumentEditor : 1 = false;
        u32 MaxLength = 0;
        u32 InitialCapacity = 64;
        size_t BufferReserve = DocumentBufferReserve;
        size_t UndoBudgetBytes = DocumentUndoBudget;
    };

    State* MakeState(const Config& config = {});
    void ReleaseState(State* state);
    void MarkFrameUsed(State* state);
    void SetConfig(State* state, const Config& config);
    Config GetConfig(const State* state);
    SString GetText(State* state);
    SString PeekText(const State* state);
    u64 GetRevision(const State* state);
    Opt<u32> EditsSince(const State* state, u64 sinceRevision, TextEditDelta* out, u32 capacity);
    void ResetEdits(State* state);
    void SetText(State* state, const SChar* text, u32 length);
    bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length);
    void Clear(State* state);

    struct Line
    {
        u32 Start = 0;
        u32 Length = 0;
        f32 Left = 0.0f;
        f32 Width = 0.0f;
        u32 ParagraphIndex = 0;
        u32 HardBreak : 1 = false;

        u32 VisibleEnd() const { return Start + Length; }
    };
    static_assert(sizeof(Line) == 24);

    struct ParagraphBox
    {
        u16 InsetLeft = 0;
        u16 InsetRight = 0;
        u16 SpaceBefore = 0;
        u16 SpaceAfter = 0;
        u16 LineHeight = 0;
        Opt<u16> FixedHeight = {};
        u16 FixedWidth = 0;
    };

    struct Layout
    {
        const Line* StoredLines = nullptr;
        const ParagraphBox* Boxes = nullptr;
        const u32* RowTops = nullptr;
        u32 LineCount = 0;
        f32 LineHeight = 0.0f;
        mutable f32 ContentWidth = 0.0f;
        const Paragraph* Paragraphs = nullptr;
        ParagraphCache* Cache = nullptr;
        u32 ParagraphCount = 0;
        const SChar* Text = nullptr;
        u32 TextLength = 0;
        Renderer::FontSpec Font = {};
        const Renderer::Text::StyleSpan* Spans = nullptr;
        u32 SpanCount = 0;
        mutable u32 NextWidth = 0;
        mutable u32 UnknownWidths = 0;
        bool ImplicitLines = false;
        bool WidthDirty = false;

        Line LineAt(u32 index) const;
        u32 ParagraphAtLine(u32 index) const { return ImplicitLines ? index : StoredLines[index].ParagraphIndex; }
        bool HasUnmeasuredWidth() const { return UnknownWidths != 0; }

        u32 ConsumedEnd(u32 lineIndex) const;

        ParagraphBox BoxAt(u32 lineIndex) const { return Boxes ? Boxes[StoredLines[lineIndex].ParagraphIndex] : ParagraphBox{}; }
        f32 HeightOf(u32 lineCount, f32 lineHeight) const { return RowTops ? (f32)RowTops[lineCount] : (f32)lineCount * lineHeight; }
        u32 RowAtPixel(u32 pixel) const;
    };

    struct LayoutRequest
    {
        const SChar* Text = nullptr;
        u32 Length = 0;
        Renderer::FontSpec Font = {};
        f32 WrapWidth = 0.0f;
        const Renderer::Text::StyleSpan* Spans = nullptr;
        u32 SpanCount = 0;
    };

    CachedLayout* AcquireLayout(const LayoutRequest& request, SArena* scratch, u32* outEpoch = nullptr);
    bool TryReuseLayoutContent(CachedLayout* cached, u32 epoch, const LayoutRequest& request);
    bool TryReuseLayoutWidth(CachedLayout* cached, u32 epoch, f32 wrapWidth);
    const Layout* LayoutOf(const CachedLayout* cached);

    const Layout* ResolveLayout(State* state, SArena* scratch, f32 wrapWidth, Renderer::FontSpec font,
        const Renderer::Text::StyleSpan* spans = nullptr, u32 spanCount = 0, f32 lineHeightOverride = 0.0f,
        bool deferUnwrapped = false);
    const Layout* GetLayout(const State* state);

    struct ParagraphText
    {
        u32 Index = 0;
        u32 Start = 0;
        u32 Length = 0;
        const SChar* Text = nullptr;
        f32 LineHeight = 0.0f;
    };

    inline constexpr SChar HiddenChar = 0x200B;

    struct TextReplacement
    {
        u32 Start = 0;
        u32 Length = 0;
        SChar Char = HiddenChar;
    };
    void ApplyReplacements(SChar* text, u32 length, const TextReplacement* replacements, u32 count);

    struct ParagraphStyle
    {
        const Renderer::Text::StyleSpan* Spans = nullptr;
        u32 SpanCount = 0;
        const TextReplacement* Replacements = nullptr;
        u32 ReplacementCount = 0;
        ParagraphBox Box = {};
    };

    struct Block;

    struct StyleProvider
    {
        void* Context = nullptr;
        void (*Update)(void* context, f32 wrapWidth) = nullptr;
        void (*Resolve)(void* context, const ParagraphText& paragraph, SArena* arena, ParagraphStyle* style) = nullptr;
        u32 (*OffsetInRow)(void* context, const Block& block, u32 row, Physical::Point point) = nullptr;
    };
    void SetStyleProvider(State* state, const StyleProvider& provider);
    u32 ParagraphAt(State* state, u32 offset);
    void MarkStylesDirty(State* state, u32 firstParagraph, u32 endParagraph);

    bool AdvanceContentWidth(const Layout* layout, f32 target);

    f32 UnwrappedContentWidth(const Layout* layout, u32 maxParagraphs = 0);
    f32 VisibleContentWidth(const Layout* layout, u32 maxLines = 0);

    struct PreparedLines
    {
        const Layout* Layout = nullptr;
        u32 FirstLine = 0;
        u32 LineCount = 0;
        u32 EllipsizedLine = UINT32_MAX;
        PreparedRange** Leases = nullptr;
    };
    void PrepareLines(const Layout* layout, u32 firstLine, u32 lastLine, PreparedLines* prepared, SArena* arena,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible, u32 ellipsizedLine = UINT32_MAX);
    void ReleasePreparedLines(PreparedLines* prepared);
    bool GetShapedRange(const Layout* layout, u32 lineIndex, const PreparedLines* prepared, ShapedRange* range);
    f32 XFromIndex(const ShapedRange& range, u32 lineOffset);
    struct Caret { u32 LineIndex = 0; f32 X = 0.0f; };
    Caret CaretFromIndex(const Layout* layout, u32 index, const PreparedLines* prepared = nullptr);

    struct LineMap
    {
        const Layout* Layout = nullptr;
        const TextLineGap* Gaps = nullptr;
        const u32* GapPrefix = nullptr;
        const u32* GapStartVRow = nullptr;
        u32 GapCount = 0;
        u32 TotalGapRows = 0;

        bool IsIdentity() const { return GapCount == 0; }
        u32 LineCount() const { return Layout ? Layout->LineCount : 0; }
        f32 LineHeight() const { return Layout ? Layout->LineHeight : 0.0f; }
        u32 TotalRows() const { return LineCount() + TotalGapRows; }
        f32 TotalHeight() const { return Layout ? Layout->HeightOf(TotalRows(), LineHeight()) : 0.0f; }
    };

    struct LineHit
    {
        u32 WrappedLine = 0;
        u8 InGap : 1 = false;
        u8 BeforeFirst : 1 = false;
    };

    LineMap BuildLineMap(SArena* arena, const Layout* layout, const TextLineGap* gaps = nullptr, u32 gapCount = 0);
    u32 VisualRowOfLine(const LineMap& map, u32 wrappedLine);
    u32 FirstLineOfParagraph(const Layout* layout, u32 paragraphIndex);
    void VisibleLineRange(const LineMap& map, i64 firstVRow, i64 lastVRow, u32 maxLines, u32* outFirst, u32* outLast);
    LineHit LineAtVisualRow(const LineMap& map, i64 vrow, u32 maxLines);

    struct Block
    {
        const Layout* Layout = nullptr;
        Physical::Rect Content = {};
        Physical::Rect Viewport = {};
        i32 Top = 0;
        u32 FirstLine = 0;
        u32 LineCount = 0;
        f32 LineHeight = 0.0f;
        f32 ScrollX = 0.0f;
        f32 ScrollY = 0.0f;
        Renderer::TextAlign Align = Renderer::TextAlign::MiddleLeft;
        Renderer::TextOverflow Overflow = Renderer::TextOverflow::Hidden;
        u32 EllipsizedLine = UINT32_MAX;
        LineMap Map = {};
    };

    struct VisibleLine
    {
        ShapedRange Range = {};
        f32 Left = 0.0f;
        bool Ellipsized = false;
    };

    struct BackgroundBand
    {
        u32 Start = 0;
        u32 Length = 0;
        Color Fill = {};
        u16 CornerRadius = 0;
        u16 HorizontalPadding = 0;
    };

    struct LinkMark
    {
        u32 Start = 0;
        u32 Length = 0;
        u32 LinkId = 0;
        u32 PaintIndex = UINT32_MAX;
        u16 HorizontalPadding = 0;
    };

    struct LineBand
    {
        u32 LineIndex = 0;
        Color Fill = {};
    };

    struct PaintLayers
    {
        const Renderer::Text::PaintSpan* Paints = nullptr;
        u32 PaintCount = 0;
        const BackgroundBand* Backgrounds = nullptr;
        u32 BackgroundCount = 0;
        const LineBand* LineBands = nullptr;
        u32 LineBandCount = 0;
        u32 SelectionStart = 0;
        u32 SelectionEnd = 0;
        Color SelectionColor = {};
        Opt<Color> DecorationColor = {};
        f32 DecorationThickness = 0.0f;
        bool MarkSelectionNewline = false;
        TextWhitespaceMode Whitespace = TextWhitespaceMode::None;
        Color WhitespaceColor = {};
    };

    using SpanInput = UI::TextSpan;

    struct FlattenedSpans
    {
        Renderer::Text::StyleSpan* Styles = nullptr;
        u32 StyleCount = 0;
        Renderer::Text::PaintSpan* Paints = nullptr;
        u32 PaintCount = 0;
        BackgroundBand* Backgrounds = nullptr;
        u32 BackgroundCount = 0;
        LinkMark* Links = nullptr;
        u32 LinkCount = 0;

        void PaintInto(PaintLayers* layers) const
        {
            layers->Paints = Paints;
            layers->PaintCount = PaintCount;
            layers->Backgrounds = Backgrounds;
            layers->BackgroundCount = BackgroundCount;
        }
    };

    struct HighlightCollector
    {
        TextVisibleRange Range = {};
        SArray<SpanInput> Spans = {};
        SArray<LineBand> Lines = {};

        TextHighlightSink Sink();
    };

    void FlattenSpans(SArena* arena, u32 rangeStart, u32 rangeEnd, const Renderer::FontSpec& baseFont,
        Opt<Color> defaultLinkColor, const SpanInput* spans, u32 spanCount, bool collectStyles, FlattenedSpans* out);

    Block PlaceBlock(const Layout* layout, const Physical::Rect& content, f32 lineHeight, Renderer::TextAlign align,
        const Physical::Rect* viewport = nullptr, u32 maxLines = 0);
    i32 RowTop(const Block& block, i64 visualRow);
    Physical::Rect LineRect(const Block& block, u32 lineIndex);
    Physical::Rect CaretRect(const Block& block, u32 index, const PreparedLines* prepared = nullptr);
    VisibleLine ResolveVisibleLine(const Block& block, u32 lineIndex, const ShapedRange& range);
    void VisibleLines(const Block& block, u32* first, u32* last);
    u32 IndexAt(const Block& block, Physical::Point point);
    Opt<u32> OffsetAtPoint(const Block& block, Physical::Point point, bool clamp = false);
    Opt<u32> LinkAtPoint(const Block& block, const LinkMark* links, u32 linkCount, Physical::Point point);
    void DrawLines(const Block& block, const PreparedLines& prepared, Color color, Renderer::TextOverflow overflow,
        const PaintLayers& layers = {}, u8 decorations = Renderer::TextDecoration_None);
    Physical::Size MeasureBlock(LayoutNode* node, const Layout* layout, u32 lineHeight, u32 baseline, Renderer::TextAlign align,
        Constraints constraints, u32 maxLines = 0);

    struct Selection
    {
        u32 Cursor = 0;
        u32 Mark = 0;
        f32 DesiredX = 0.0f;
        u8 DesiredXValid : 1 = false;

        u32 Low() const { return Cursor < Mark ? Cursor : Mark; }
        u32 High() const { return Cursor < Mark ? Mark : Cursor; }
        bool IsEmpty() const { return Cursor == Mark; }
    };

    struct SelectionText
    {
        const SChar* Text = nullptr;
        u32 Length = 0;
        const Layout* Layout = nullptr;
        f32 ViewportHeight = 0.0f;
        u8 Multiline : 1 = false;
        u8 Masked : 1 = false;
    };

    void Select(Selection* selection, u32 cursor, u32 mark, u32 length);
    void SelectWordAt(Selection* selection, const SelectionText& text, u32 index);
    bool IsWordAt(const SChar* text, u32 length, u32 index);
    u32 StepIndex(const SelectionText& text, u32 index, Input::Unit unit, bool forward);
    void ApplyPointer(Selection* selection, const ElementResult& result, const SelectionText& text, u32 hit,
        bool selectLineOnTripleClick);
    void CopySelection(const Selection& selection, const SelectionText& text);

    u32 GetCursor(const State* state);
    u32 GetMark(const State* state);
    bool CanUndo(const State* state);
    bool CanRedo(const State* state);
    bool Undo(State* state);
    bool Redo(State* state);
    void SetSelection(State* state, u32 cursor, u32 mark);
    void ClampSelection(State* state);

    struct Palette { Color Text = {}; Color Placeholder = {}; Color Selection = {}; Color Caret = {}; };
    struct Frame
    {
        const Layout* Layout = nullptr;
        u32 Cursor = 0;
        u32 Mark = 0;
        const SChar* Placeholder = nullptr;
        f32 ScrollX = 0.0f;
        u32 ScrollLine = 0;
        f32 ScrollOffsetY = 0.0f;
        u64 LastActivityTimeUs = 0;
        u8 Multiline : 1 = false;
        LineMap Map = {};
    };

    struct EditView
    {
        ElementID FocusTarget = {};
        Element* TextElement = nullptr;
        Frame Frame = {};
        Physical::Rect TextRect = {};
        f32 ViewportHeight = 0.0f;
    };

    struct EditHooks
    {
        void* Context = nullptr;
        bool (*Pointer)(void* context, const ElementResult& result, const EditView& view) = nullptr;
        bool (*Key)(void* context, const KeyboardOp& op) = nullptr;
        bool (*Replace)(void* context, u32 start, u32 end, const SChar* text, u32 length) = nullptr;
        void (*Paint)(void* context, const Block& block, u32 firstRow, u32 endRow, PaintLayers* layers) = nullptr;
    };

    struct EditRenderData
    {
        SString Text = {};
        Frame Frame = {};
        Palette Palette = {};
        ElementID EditorIdentity = {};
        u8 Decorations = Renderer::TextDecoration_None;
        Opt<Color> DecorationColor = {};
        f32 DecorationThickness = 0.0f;
        bool ReadOnly = false;
        PaintLayers Highlights = {};
        const EditHooks* Hooks = nullptr;
    };
    Block FrameBlock(const Frame& frame, const Physical::Rect& content);
    void PaintGapBands(const EditRenderData& data, const Physical::Rect& bandBounds, const Physical::Rect& lineOrigin);
    void PaintLineBands(const EditRenderData& data, const Physical::Rect& bandBounds, const Physical::Rect& lineOrigin);
    void PaintEditContent(const EditRenderData& data, const Physical::Rect& content);
    void PaintEdit(const EditRenderData& data, const Physical::Rect& content);
    Palette PaletteFor(Color text);
    void CaptureEditData(SArena* arena, Json::Value* value, const EditRenderData& data, bool masked = false);
    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth);

    bool SubmitSurfaces(const Config& config, u16 modifiers);

    struct EditSession
    {
        u64 LastActivityTimeUs = 0;
        u32 LastFrameBuilt = 0;
        u8 WasKeyboardActive : 1 = false;
        u8 AutoFocusApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 FocusSelectAll : 1 = false;
    };
    void BeginEditFrame(EditSession* session, State* edit, bool multiline, bool readOnly, bool masked, u32 maxLength);
    void RequestEditFocus(EditSession* session, bool selectAll);
    bool ApplyFocusRequests(EditSession* session, State* edit, ElementID target, bool autoFocus);
    void CommitEditFrame(EditRenderData* data, State* edit, const Frame& frame, const SChar* placeholder, const EditSession& session);
    void CollectEditHighlights(EditRenderData* data, const State* edit, f32 viewportHeight,
        TextHighlightCallback callback, void* userData);

    struct EditOutcome
    {
        bool Changed = false;
        bool CaretMoved = false;
        bool BackspaceAtStart = false;
    };
    EditOutcome ProcessEditInput(EditSession* session, State* edit, const ElementResult& result, const EditView& view,
        const EditHooks* hooks = nullptr);
}