#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/text/text_core.h"
#include "loopui/core/types/sstring.h"

// A scrolling, wrapping editor for documents rather than fields.
//
// The editor lays out as a row: an optional line-number gutter, the text viewport, then the
// scrollbar. Callers using BeginBuild/EndBuild may emit their own elements before EndBuild; those
// land after the scrollbar, at the outer edge of the row.
//
// TextInput in multiline mode grows to fit its content and suits a few lines of prose. TextEditor
// owns a viewport instead: it scrolls, carries a scrollbar and an optional line-number gutter, and
// paints only the visual lines currently on screen, so the document's size does not set the cost
// of a frame. Its trailing scroll space lets the final visual line reach the top of the viewport;
// ScrollPastEnd(false) stops the scroll with the final line at the bottom instead, which suits
// read-only output. An editor with nothing to scroll leaves the wheel to the elements around it.
//
// The editor's text is unbounded by default, growing until it reaches BufferReserve. Application
// storage that the text is copied into should use the same reservation, or text the editor
// accepted will not fit where it is saved.

namespace UI::TextEditor
{
    inline constexpr size_t BufferReserve = TextCore::DocumentBufferReserve;

    struct Options : ElementOptions
    {
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_TEXT_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS
        const SChar* _Placeholder = nullptr;

        // In UTF-16 code units. 0, the default, means unlimited. Bounds insertions only — it does
        // not truncate text already in the buffer, so seed the editor through SetText with a
        // value that already fits.
        u32 _MaxLength = 0;
        u8 _AutoFocus : 1 = false;
        u8 _WrapText : 1 = true; // unwrapped documents scroll horizontally instead
        u8 _LineNumbers : 1 = false;
        u8 _ReadOnly : 1 = false;
        u8 _RowSnap : 1 = false;
        u8 _ScrollPastEnd : 1 = true;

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
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("textEditor");
        struct Data
        {
            // Read when the frame is captured rather than copied every frame.
            const TextCore::State* Content = nullptr;
            TextCore::Frame Frame = {};
            TextCore::Palette Palette = {};
            ElementID EditorIdentity = {};
            Color GutterColor = {};
            f32 GutterWidth = 0.0f;
            bool LineNumbers = false;
            bool ReadOnly = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Changed : 1 = false;
    };

    struct State;

    // The arena must outlive every frame that builds the editor, until the next frame begins.
    State* MakeState(SArena* arena, u32 initialCapacity = 64 * 1024);
    void ReleaseState(State* state); // frees the editor's own reservations; optional

    SString GetText(State* state);
    void SetText(State* state, const SChar* text, u32 length);
    void Clear(State* state);

    struct Selection
    {
        u32 Start = 0;
        u32 End = 0;
    };

    Selection GetSelection(State* state);

    enum class RevealAlignment : u8
    {
        Nearest,
        Center,
    };
    void SelectRange(State* state, u32 start, u32 end, bool focus = true, RevealAlignment alignment = RevealAlignment::Nearest);

    void RequestFocus(State* state, bool selectAll = false);
    bool IsFocused(State* state);

    struct Viewport
    {
        u32 FirstVisibleLine = 0;
        f32 ScrollOffsetY = 0.0f;
        f32 LineHeight = 0.0f;
    };
    Viewport GetViewport(State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    Result EndBuild(State* state);
}
