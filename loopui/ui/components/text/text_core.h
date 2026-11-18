#pragma once
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/renderer/text_shaper.h"
#include "loopui/ui/ui.h"

namespace UI::TextCore
{
    struct State;
    struct Run;
    struct PreparedRange;
    struct Paragraph;

    inline constexpr size_t ReflowMetricMemoryBudget = 4u * 1024u * 1024u;
    inline constexpr size_t FullShapeMemoryBudget = 512u * 1024u;
    inline constexpr size_t DocumentBufferReserve = 256ull * 1024ull * 1024ull;
    inline constexpr size_t FieldBufferReserve = 8ull * 1024ull * 1024ull;
    inline constexpr size_t DocumentUndoBudget = 4ull * 1024ull * 1024ull;
    inline constexpr size_t FieldUndoBudget = 256ull * 1024ull;

    enum class Mode : u8 { Display, Selectable, Editable };

    struct Config
    {
        Mode Interaction = Mode::Display;
        u8 Multiline : 1 = false;
        u8 ReadOnly : 1 = false;
        // Secret entry: copy and cut are refused, and word motion and selection span the whole text.
        u8 Masked : 1 = false;
        u32 MaxLength = 0;
        u32 InitialCapacity = 64;
        size_t BufferReserve = DocumentBufferReserve;
        size_t UndoBudgetBytes = DocumentUndoBudget;
    };

    State* MakeState(SArena* arena, const Config& config = {});
    // Fails when the state was handed to the renderer this frame and the frame isn't drawn yet.
    void ReleaseState(State* state);
    // For a component, as it hands the state's layout to the renderer for this frame.
    void NotePainted(State* state);
    void SetConfig(State* state, const Config& config);
    Config GetConfig(const State* state);

    // Runs own immutable text and shaping. Retain deduplicates content/font/style, not paint.
    // Borrowed handles last until ClearRuns/ReleaseState or a font metrics generation change.
    Run* Retain(State* state, const Renderer::Text::ShapeRequest& request);
    void ClearRuns(State* state);
    // Managed shaping/layout arenas and run metadata, excluding editing buffers and undo.
    struct RetentionStats
    {
        u32 RunCount = 0;
        size_t UsedBytes = 0;
        size_t CommittedBytes = 0;
    };
    RetentionStats GetRetentionStats(const State* state);
    Renderer::FontMetrics GetRunMetrics(const Run& run);
    f32 Measure(const Run& run, u32 start, u32 length);
    u32 Fit(const Run& run, u32 start, u32 length, f32 width);
    u32 HitTest(const Run& run, u32 start, u32 length, f32 x);
    u32 BoundaryBefore(const Run& run, u32 position);
    u32 BoundaryAfter(const Run& run, u32 position);
    u32 NextBoundary(const Run& run, u32 position);
    void Draw(Run* run, u32 start, u32 length, Rect32 rect, Color color,
        Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);

    // Explicit leases pin native ownership and their own range geometry. They survive other
    // preparation, font invalidation, cache eviction and even ReleaseState; release each once.
    PreparedRange* PrepareRange(Run* run, u32 start, u32 length,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);
    void ReleasePreparedRange(PreparedRange* range);
    void Draw(const PreparedRange* range, Rect32 rect, Color color,
        Renderer::TextAlign align = Renderer::TextAlign::MiddleLeft,
        Renderer::TextOverflow overflow = Renderer::TextOverflow::Visible);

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

    // Read-only layout view. State-owned views last until the next content/layout mutation.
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
        State* TemporaryOwner = nullptr;
    };

    // Programmatic mutations must use SString operations, which advance the content revision.
    SString GetText(State* state);
    // The text as it stands, without creating storage; empty before the first edit or GetText.
    SString PeekText(const State* state);
    void SetText(State* state, const SChar* text, u32 length);
    void Clear(State* state);
    const Layout* ResolveLayout(State* state, SArena* scratch, f32 wrapWidth, const SChar* fontFamily,
        u16 fontSize, u16 styleFlags);
    const Layout* GetLayout(const State* state);

    // Temporary layouts use the stateful engine without editing reservations. Release before
    // resetting dest; prepared leases remain valid after releasing the layout.
    const Layout* Wrap(SArena* dest, SArena* scratch, const SChar* text, u32 length, f32 wrapWidth,
        const SChar* fontFamily, u16 fontSize, u16 styleFlags);
    const Layout* Wrap(SArena* dest, SArena* scratch, SString text, f32 wrapWidth,
        const SChar* fontFamily, u16 fontSize, u16 styleFlags);
    void ReleaseLayout(const Layout* layout);
    f32 UnwrappedContentWidth(const Layout* layout);
    u32 LineIndexFromIndex(const Layout* layout, u32 index);
    u32 LineStart(const Layout* layout, u32 lineIndex);
    u32 LineEnd(const Layout* layout, u32 lineIndex);

    // Borrowed geometry: a prepared lease pins it; otherwise the run's next preparation
    // can overwrite its visual indices. Neither view extends its owner's lifetime.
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
    struct PreparedLines
    {
        const Layout* Layout = nullptr;
        u32 FirstLine = 0;
        u32 LineCount = 0;
        PreparedRange** Leases = nullptr;
    };
    void PrepareLines(const Layout* layout, u32 firstLine, u32 lastLine, PreparedLines* prepared,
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

    struct UndoStorageStats
    {
        size_t BudgetBytes = 0;
        size_t ReservedBytes[2] = {};
        size_t CommittedBytes[2] = {};
        size_t RecordReservedBytes = 0;
        size_t RecordCommittedBytes = 0;
        u32 RecordCount = 0;
        u32 RecordCapacity = 0;
        u8 ActiveArenaIndex = 0;
    };
    UndoStorageStats GetUndoStorageStats(const State* state);
    u32 GetCursor(const State* state);
    u32 GetMark(const State* state);
    void SetSelection(State* state, u32 cursor, u32 mark);
    void PlaceCursor(State* state, u32 index, bool keepMark);
    void SelectAll(State* state);
    void SelectWordAt(State* state, u32 index);
    void ClampSelection(State* state);
    struct LineContext { const TextCore::Layout* Layout = nullptr; f32 ViewportHeight = 0.0f; };
    bool ProcessKeyboard(State* state, const ElementResult& result, const LineContext& lines, SArena* scratch,
        bool insertLineBreak = false);
    struct Palette { Color Text = {}; Color Placeholder = {}; Color Selection = {}; Color Caret = {}; };
    struct Frame
    {
        const TextCore::Layout* Layout = nullptr;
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
}
