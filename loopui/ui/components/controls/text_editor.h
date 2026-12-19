#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/core/types/sstring.h"

namespace UI::TextEditor
{
    inline constexpr size_t BufferReserve = 256ull * 1024ull * 1024ull;

    using LineGap = TextLineGap;
    using EditDelta = TextEditDelta;
    using WhitespaceMode = TextWhitespaceMode;

    enum class GutterSide : u8
    {
        LeftEdge,       // Paints behind line numbers from the editor's left edge; Width == 0 spans the gutter.
        BeforeNumbers,
        AfterNumbers,
    };

    struct GutterDrawContext
    {
        Rect32 LaneRect = {};
        Rect32 BandRect = {};
        u32 FirstLine = 0;
        u32 LastLine = 0;
        u32 LineCount = 0;
        f32 LineHeight = 0.0f;
        Rect32 (*_LineRect)(const void* ctx, u32 line) = nullptr;
        i32 (*_BoundaryY)(const void* ctx, u32 beforeLine) = nullptr;
        const void* _Ctx = nullptr;

        Rect32 LineRect(u32 line) const { return _LineRect ? _LineRect(_Ctx, line) : Rect32{}; }
        i32 BoundaryY(u32 beforeLine) const { return _BoundaryY ? _BoundaryY(_Ctx, beforeLine) : LaneRect.Top; }
    };

    using GutterDrawCallback = void (*)(void* userData, const GutterDrawContext& ctx);

    // Custom column painted inside the editor gutter during the frame's render pass.
    // `Gap` separates adjacent gutter items (trailing for BeforeNumbers, leading for AfterNumbers).
    // `UserData` must remain valid until the current frame finishes rendering.
    struct GutterColumn
    {
        GutterSide Side = GutterSide::AfterNumbers;
        u16 Width = 0;
        u16 Gap = 0;
        GutterDrawCallback Draw = nullptr;
        void* UserData = nullptr;
    };

    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Glyph | OptionCap::Face | OptionCap::LineHeight>
    {
        const SChar* _Placeholder = nullptr;
        TextHighlightCallback _Highlights = nullptr;
        void* _HighlightsUserData = nullptr;
        const GutterColumn* _GutterColumns = nullptr;
        u32 _GutterColumnCount = 0;
        const LineGap* _LineGaps = nullptr;
        u32 _LineGapCount = 0;

        u32 _MaxLength = 0;
        u32 _GutterMinDigits = 1;
        Opt<u16> _GutterLeftPad = {};
        Opt<u16> _GutterRightPad = {};
        FieldStyle _Style = FieldStyle::Outlined;
        Opt<Color> _GutterColor = {};
        Opt<Color> _WhitespaceColor = {};
        WhitespaceMode _WhitespaceMode = WhitespaceMode::None;
        ValidationState _Status = ValidationState::None;
        u8 _AutoFocus : 1 = false;
        u8 _WrapText : 1 = true;
        u8 _LineNumbers : 1 = false;
        u8 _ReadOnly : 1 = false;
        u8 _RowSnap : 1 = false;
        u8 _ScrollPastEnd : 1 = true;
        u8 _HideScrollbar : 1 = false;

        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& MaxLength(u32 v)
        {
            _MaxLength = v;
            return *this;
        }
        Options& AutoFocus(bool v = true)
        {
            _AutoFocus = v;
            return *this;
        }
        Options& WrapText(bool v = true)
        {
            _WrapText = v;
            return *this;
        }
        Options& RenderWhitespace(WhitespaceMode mode)
        {
            _WhitespaceMode = mode;
            return *this;
        }
        Options& WhitespaceColor(Color color)
        {
            _WhitespaceColor = color;
            return *this;
        }
        Options& LineNumbers(bool v = true)
        {
            _LineNumbers = v;
            return *this;
        }
        Options& ReadOnly(bool v = true)
        {
            _ReadOnly = v;
            return *this;
        }
        Options& RowSnap(bool v = true)
        {
            _RowSnap = v;
            return *this;
        }
        Options& ScrollPastEnd(bool v = true)
        {
            _ScrollPastEnd = v;
            return *this;
        }
        Options& HideScrollbar(bool v = true)
        {
            _HideScrollbar = v;
            return *this;
        }
        Options& GutterMinDigits(u32 digits)
        {
            _GutterMinDigits = digits;
            return *this;
        }
        Options& GutterPadding(u16 left, u16 right)
        {
            _GutterLeftPad = left;
            _GutterRightPad = right;
            return *this;
        }
        Options& GutterColor(Color color)
        {
            _GutterColor = color;
            return *this;
        }
        Options& GutterColumns(const GutterColumn* columns, u32 count)
        {
            _GutterColumns = columns;
            _GutterColumnCount = count;
            return *this;
        }
        Options& Highlights(TextHighlightCallback fn, void* userData = nullptr)
        {
            _Highlights = fn;
            _HighlightsUserData = userData;
            return *this;
        }
        Options& LineGaps(const LineGap* gaps, u32 count)
        {
            _LineGaps = gaps;
            _LineGapCount = count;
            return *this;
        }
        Options& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("textEditor");
        struct Data;
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Changed : 1 = false;
    };

    struct State;

    State* MakeState(u32 initialCapacity = 64 * 1024);
    void ReleaseState(State* state);

    struct TextView
    {
        const SChar* Data = LOOPUI_S("");
        u32 Length = 0;
    };

    // Borrowed UTF-16, valid until the next mutation or ReleaseState.
    TextView Text(const State* state);
    u64 Revision(const State* state);
    Opt<u32> EditsSince(const State* state, u64 sinceRevision, EditDelta* out, u32 capacity);
    void SetText(State* state, const SChar* text, u32 length);
    bool ReplaceRange(State* state, u32 start, u32 end, const SChar* text, u32 length);
    void Clear(State* state);

    struct FindOptions
    {
        u8 CaseSensitive : 1 = false;
        u8 WholeWord : 1 = false;
        u8 WrapAround : 1 = true;
    };

    struct Match
    {
        u32 Start = 0;
        u32 End = 0;
        bool Found = false;
    };

    Match FindNext(const State* state, const SChar* query, u32 queryLength, u32 fromOffset = 0, const FindOptions& options = {});
    Match FindPrevious(const State* state, const SChar* query, u32 queryLength, u32 fromOffset, const FindOptions& options = {});
    u32 CountMatches(const State* state, const SChar* query, u32 queryLength, const FindOptions& options = {});
    u32 ReplaceAll(State* state, const SChar* query, u32 queryLength, const SChar* replacement, u32 replacementLength,
        const FindOptions& options = {});

    struct SelectionRange
    {
        u32 Start = 0;
        u32 End = 0;
    };

    SelectionRange Selection(const State* state);

    enum class RevealAlignment : u8
    {
        Nearest,
        Center,
    };
    void SelectRange(State* state, u32 start, u32 end, bool focus = true, RevealAlignment alignment = RevealAlignment::Nearest);

    void RequestFocus(State* state, bool selectAll = false);
    bool IsFocused(const State* state);

    struct ViewportInfo
    {
        u32 FirstVisibleLine = 0;
        f32 ScrollOffsetY = 0.0f;
        f32 LineHeight = 0.0f;
        f32 ScrollY = 0.0f;
        f32 ScrollX = 0.0f;
        f32 ContentHeight = 0.0f;
        f32 ViewportHeight = 0.0f;
        u32 TotalVisualRows = 0;
    };
    ViewportInfo Viewport(const State* state);
    Opt<Rect32> CaretRect(const State* state, u32 offset);
    Opt<u32> OffsetAtPoint(const State* state, Point32 point);
    void SetScroll(State* state, f32 scrollY, f32 scrollX);
    void SetScrollY(State* state, f32 scrollY);
    void SetScrollX(State* state, f32 scrollX);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Result End(State* state);

    struct FindBarOptions : OptionsBase<FindBarOptions, OptionCap::Control>
    {
        u8 _AllowReplace : 1 = true;

        FindBarOptions& AllowReplace(bool v = true)
        {
            _AllowReplace = v;
            return *this;
        }
    };

    struct FindBarResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("findBar");
        struct Data;
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u32 MatchCount = 0;
        u32 CurrentMatch = 0;
        u8 Open : 1 = false;
        u8 Navigated : 1 = false;
        u8 Replaced : 1 = false;
        u8 Closed : 1 = false;
    };

    struct FindBarState;

    FindBarState* MakeFindBarState();
    void ReleaseFindBarState(FindBarState* bar);

    void OpenFindBar(FindBarState* bar, bool showReplace = false);
    void CloseFindBar(FindBarState* bar);
    bool IsFindBarOpen(const FindBarState* bar);
    SString FindBarQuery(const FindBarState* bar);

    FindBarResult BuildFindBar(const SChar* id, State* editor, FindBarState* bar, const FindBarOptions& options = {});
}
