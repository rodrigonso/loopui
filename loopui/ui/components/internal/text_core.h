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

    inline constexpr size_t ReflowMetricMemoryBudget = 4u * 1024u * 1024u;
    inline constexpr size_t FullShapeMemoryBudget = 512u * 1024u;
    inline constexpr size_t DocumentBufferReserve = 256ull * 1024ull * 1024ull;
    inline constexpr size_t FieldBufferReserve = 8ull * 1024ull * 1024ull;
    inline constexpr size_t DocumentUndoBudget = 4ull * 1024ull * 1024ull;
    inline constexpr size_t FieldUndoBudget = 256ull * 1024ull;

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

    State* MakeState(SArena* arena, const Config& config = {});
    void ReleaseState(State* state);
    void NotePainted(State* state);
    void SetConfig(State* state, const Config& config);
    Config GetConfig(const State* state);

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

    Run* Retain(State* state, const Renderer::Text::ShapeRequest& request);
    void ClearRuns(State* state);
    f32 Measure(const Run& run, u32 start, u32 length);
    const SChar* RunText(const Run& run);
    u32 RunLength(const Run& run);

    // A range's geometry, copied into arena, which must outlive it. It keeps the run alive until
    // ReleasePreparedRange, which frees nothing: the arena does.
    PreparedRange* PrepareRange(Run* run, u32 start, u32 length, SArena* arena,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);
    void ReleasePreparedRange(PreparedRange* range);
    void Draw(const PreparedRange* range, Rect32 rect, Color color,
        Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);

    struct LabelMetrics
    {
        Renderer::InlineMetrics Face = {};
        u8 HasBreakOpportunity : 1 = false;
        u8 HasTrailingSpace : 1 = false;
    };
    Run* AcquireLabelRun(const Renderer::Text::ShapeRequest& request, u32* outEpoch, LabelMetrics* outMetrics);
    bool TryReuseLabelRun(Run* run, u32 epoch, const Renderer::Text::ShapeRequest& request, LabelMetrics* outMetrics);
    PreparedRange* PrepareLabelWhole(Run* run, Renderer::TextOverflow overflow);
    State* MakeFrameLabelState();
    void EndLabelFrame();
    void ShutdownLabels();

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
    };

    SString GetText(State* state);
    SString PeekText(const State* state);
    void SetText(State* state, const SChar* text, u32 length);
    void Clear(State* state);
    const Layout* ResolveLayout(State* state, SArena* scratch, f32 wrapWidth, const SChar* fontFamily,
        u16 fontSize, u16 styleFlags);
    const Layout* GetLayout(const State* state);

    f32 UnwrappedContentWidth(const Layout* layout);
    u32 LineIndexFromIndex(const Layout* layout, u32 index);
    u32 LineStart(const Layout* layout, u32 lineIndex);
    u32 LineEnd(const Layout* layout, u32 lineIndex);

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
    void Draw(const ShapedRange& range, Rect32 rect, Color color,
        Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);
    struct Caret { u32 LineIndex = 0; f32 X = 0.0f; };
    Caret CaretFromIndex(const Layout* layout, u32 index, const PreparedLines* prepared = nullptr);
    u32 IndexFromLineX(const Layout* layout, u32 lineIndex, f32 x, const PreparedLines* prepared = nullptr);

    u32 GetCursor(const State* state);
    u32 GetMark(const State* state);
    void SetSelection(State* state, u32 cursor, u32 mark);
    void PlaceCursor(State* state, u32 index, bool keepMark);
    void SelectAll(State* state);
    void SelectWordAt(State* state, u32 index);
    void ClampSelection(State* state);
    struct LineContext { const Layout* Layout = nullptr; f32 ViewportHeight = 0.0f; };
    bool ProcessKeyboard(State* state, const ElementResult& result, const LineContext& lines, SArena* scratch,
        bool insertLineBreak = false);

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
    void VisibleLineRange(const Layout* layout, const Rect32& content, u32 scrollLine, f32 scrollOffsetY, bool multiline,
        u32* first, u32* last);
    Rect32 LineRect(const Rect32& content, u32 lineIndex, u32 baseLine, f32 lineHeight, bool multiline);
    void Paint(const Frame& frame, const Rect32& content, const Palette& palette);

    bool SubmitSurfaces(const Config& config, u16 modifiers);
    bool IsEditorActive(ElementID identity);
    Palette PaletteFor(Color text);
    void CaptureCaret(SArena* arena, Json::Value* value, const Frame& frame);
    f32 ScrollCaretX(f32 caretX, f32 scrollX, f32 contentWidth, f32 viewportWidth);

    struct EditSession
    {
        u64 LastActivityTimeUs = 0;
        u32 LastFrameBuilt = 0;
        u8 WasKeyboardActive : 1 = false;
        u8 AutoFocusApplied : 1 = false;
        u8 FocusRequested : 1 = false;
        u8 FocusSelectAll : 1 = false;
    };
    void BeginEditFrame(EditSession* session);
    void RequestEditFocus(EditSession* session, bool selectAll);
    bool ApplyFocusRequests(EditSession* session, State* edit, ElementID target, bool autoFocus);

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
