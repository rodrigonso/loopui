#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/renderer/text_internal.h"
#include "loopui/ui/ui.h"

namespace UI::TextCore
{
    struct State;
    struct Run;
    struct Paragraph;
    struct CachedLayout;

    inline constexpr size_t ReflowMetricMemoryBudget = 4u * 1024u * 1024u;
    inline constexpr size_t FullShapeMemoryBudget = 512u * 1024u;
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

    void Draw(const PreparedRange* range, Rect32 rect, Color color,
        Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible, u16 decorations = 0);

    const SChar* InternFontFamily(const SChar* family);

    struct LabelMetrics
    {
        Renderer::InlineMetrics Face = {};
        u8 HasBreakOpportunity : 1 = false;
        u8 HasTrailingSpace : 1 = false;
    };
    Run* AcquireLabelRun(const Renderer::Text::ShapeRequest& request, u32* outEpoch, LabelMetrics* outMetrics);
    bool TryReuseLabelRun(Run* run, u32 epoch, const Renderer::Text::ShapeRequest& request, LabelMetrics* outMetrics);
    PreparedRange* PrepareLabelWhole(Run* run, Renderer::TextOverflow overflow);

    struct Config
    {
        u8 Editable : 1 = false;
        u8 Multiline : 1 = false;
        u8 ReadOnly : 1 = false;
        u8 Masked : 1 = false;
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
    };
    static_assert(sizeof(Line) == 24);

    struct Layout
    {
        Line* Lines = nullptr;
        u32 LineCount = 0;
        f32 LineHeight = 0.0f;
        f32 ContentWidth = 0.0f;
        Paragraph* Paragraphs = nullptr;
        u32 ParagraphCount = 0;
        const SChar* Text = nullptr;
        u32 TextLength = 0;
        const SChar* FontFamily = nullptr;
        u16 FontSize = 0;
        u16 StyleFlags = 0;
        const Renderer::Text::StyleSpan* Spans = nullptr;
        u32 SpanCount = 0;
    };

    struct LayoutRequest
    {
        const SChar* Text = nullptr;
        u32 Length = 0;
        const SChar* FontFamily = nullptr;
        u16 FontSize = 0;
        u16 StyleFlags = 0;
        f32 WrapWidth = 0.0f;
        const Renderer::Text::StyleSpan* Spans = nullptr;
        u32 SpanCount = 0;
    };

    CachedLayout* AcquireLayout(const LayoutRequest& request, SArena* scratch, u32* outEpoch = nullptr);
    bool TryReuseLayoutContent(CachedLayout* cached, u32 epoch, const LayoutRequest& request);
    bool TryReuseLayoutWidth(CachedLayout* cached, u32 epoch, f32 wrapWidth);
    const Layout* LayoutOf(const CachedLayout* cached);

    const Layout* ResolveLayout(State* state, SArena* scratch, f32 wrapWidth, const SChar* fontFamily,
        u16 fontSize, u16 styleFlags, const Renderer::Text::StyleSpan* spans = nullptr, u32 spanCount = 0,
        f32 lineHeightMultiplier = 0.0f);
    const Layout* GetLayout(const State* state);

    f32 UnwrappedContentWidth(const Layout* layout);

    struct PreparedLines
    {
        const Layout* Layout = nullptr;
        u32 FirstLine = 0;
        u32 LineCount = 0;
        PreparedRange** Leases = nullptr;
    };
    // Prepares each line's range in arena, which must outlive prepared; release with ReleasePreparedLines.
    void PrepareLines(const Layout* layout, u32 firstLine, u32 lastLine, PreparedLines* prepared, SArena* arena,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);
    void ReleasePreparedLines(PreparedLines* prepared);
    bool GetShapedRange(const Layout* layout, u32 lineIndex, const PreparedLines* prepared, ShapedRange* range);
    f32 XFromIndex(const ShapedRange& range, u32 lineOffset);
    struct Caret { u32 LineIndex = 0; f32 X = 0.0f; };
    Caret CaretFromIndex(const Layout* layout, u32 index, const PreparedLines* prepared = nullptr);

    struct Block
    {
        const Layout* Layout = nullptr;
        Rect32 Content = {};
        Rect32 Viewport = {};
        i32 Top = 0;
        u32 FirstLine = 0;
        f32 LineHeight = 0.0f;
        f32 ScrollX = 0.0f;
        f32 ScrollY = 0.0f;
        Renderer::TextAlign Align = Renderer::TextAlign::MiddleLeft;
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
        u32 ParagraphIndex = 0;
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
        bool MarkSelectionNewline = false;
    };

    struct SpanInput
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<Color> BackgroundColor = {};
        Opt<Color> DecorationColor = {};
        Opt<u16> StyleFlags = {};
        const SChar* FontFamily = nullptr;
        u16 FontSize = 0;
        u16 CornerRadius = 0;
        u16 HorizontalPadding = 0;
        Opt<u32> LinkId = {};
    };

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
    };

    void FlattenSpans(SArena* arena, u32 rangeStart, u32 rangeEnd, u16 baseStyleFlags, Opt<Color> defaultLinkColor,
        const SpanInput* spans, u32 spanCount, bool collectStyles, FlattenedSpans* out);

    Block PlaceBlock(const Layout* layout, const Rect32& content, f32 lineHeight, Renderer::TextAlign align,
        const Rect32* viewport = nullptr);
    Rect32 LineRect(const Block& block, u32 lineIndex);
    f32 LineLeft(const Block& block, const ShapedRange& range);
    void VisibleLines(const Block& block, u32* first, u32* last);
    u32 IndexAt(const Block& block, Point32 point);
    void DrawLines(const Block& block, const PreparedLines& prepared, Color color, Renderer::TextOverflow overflow,
        const PaintLayers& layers = {}, u16 decorations = 0);
    Size32 MeasureBlock(LayoutNode* node, const Layout* layout, u32 lineHeight, u32 baseline, Renderer::TextAlign align,
        Constraints constraints);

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
    void ApplyPointer(Selection* selection, const ElementResult& result, const SelectionText& text, u32 hit,
        bool selectLineOnTripleClick);
    void CopySelection(const Selection& selection, const SelectionText& text);

    u32 GetCursor(const State* state);
    u32 GetMark(const State* state);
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
        u8 Focused : 1 = false;
    };
    struct EditRenderData
    {
        SString Text = {};
        Frame Frame = {};
        Palette Palette = {};
        ElementID EditorIdentity = {};
        bool ReadOnly = false;
        PaintLayers Highlights = {};
    };
    Block FrameBlock(const Frame& frame, const Rect32& content);
    void PaintLineBands(const EditRenderData& data, const Rect32& bandBounds, const Rect32& lineOrigin);
    void PaintEditContent(const EditRenderData& data, const Rect32& content);
    void PaintEdit(const EditRenderData& data, const Rect32& content);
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
    void CommitEditFrame(EditRenderData* data, State* edit, const Layout* layout, const SChar* placeholder, f32 scrollX,
        u32 scrollLine, f32 scrollOffsetY, const EditSession& session, bool multiline);
    void CollectEditHighlights(EditRenderData* data, const State* edit, f32 viewportHeight,
        TextHighlightCallback callback, void* userData);

    struct EditView
    {
        ElementID FocusTarget = {};
        Element* TextElement = nullptr;
        const Layout* Layout = nullptr;
        Rect32 TextRect = {};
        f32 ScrollX = 0.0f;
        u32 ScrollLine = 0;
        f32 ScrollOffsetY = 0.0f;
        f32 ViewportHeight = 0.0f;
        bool SelectLineOnTripleClick = false;
    };
    struct EditOutcome
    {
        bool Changed = false;
        bool CaretMoved = false;
    };
    EditOutcome ProcessEditInput(EditSession* session, State* edit, const ElementResult& result, const EditView& view);
}