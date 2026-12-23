#pragma once
#include "loopui/renderer/image.h"
#include "loopui/ui/components/controls/text_editor.h"

namespace UI::Markdown
{
    struct CodeBlock
    {
        TextVisibleRange Visible = {};
        TextEditor::TextView Language = {};
        u32 Start = 0;
        u32 End = 0;
        u32 Indent = 0;
    };
    using CodeHighlighter = void (*)(void* userData, const CodeBlock& code, TextHighlightSink* sink);

    struct ImageSource
    {
        ::Image::Handle Handle = {};
        u32 Width = 0;
        u32 Height = 0;
    };
    using ImageLoader = ImageSource (*)(void* userData, const SChar* url);

    struct Actions
    {
        Input::ActionHandle Bold = {};
        Input::ActionHandle Italic = {};
        Input::ActionHandle Strikethrough = {};
        Input::ActionHandle Code = {};
        Input::ActionHandle Link = {};
        Input::ActionHandle Headings[7] = {};
    };
    Actions RegisterActions();

    struct Options : OptionsBase<Options,
        OptionCap::Text | OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        TextHighlightCallback _Highlights = nullptr;
        void* _HighlightsUserData = nullptr;
        CodeHighlighter _CodeHighlights = nullptr;
        void* _CodeHighlightsUserData = nullptr;
        ImageLoader _Images = nullptr;
        void* _ImagesUserData = nullptr;
        const SChar* _Placeholder = nullptr;
        Actions _Actions = {};
        u16 _CodeFontSize = 0;
        u8 _ReadOnly : 1 = false;
        u8 _CopyMarkdown : 1 = false;
        u8 _CodeHeaders : 1 = false;
        u8 _ShowMarkers : 1 = false;
        u8 _AutoFocus : 1 = false;
        u8 _Bare : 1 = false;

        Options& ReadOnly(bool v = true)
        {
            _ReadOnly = v;
            return *this;
        }
        Options& CopyMarkdown(bool v = true)
        {
            _CopyMarkdown = v;
            return *this;
        }
        Options& CodeHeaders(bool v = true)
        {
            _CodeHeaders = v;
            return *this;
        }
        Options& CodeFontSize(u16 size)
        {
            _CodeFontSize = size;
            return *this;
        }

        Options& ShowMarkers(bool v = true)
        {
            _ShowMarkers = v;
            return *this;
        }
        Options& Placeholder(const SChar* text)
        {
            _Placeholder = text;
            return *this;
        }
        Options& AutoFocus(bool v = true)
        {
            _AutoFocus = v;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Bare = v;
            return *this;
        }
        Options& Shortcuts(const Actions& actions)
        {
            _Actions = actions;
            return *this;
        }

        Options& Highlights(TextHighlightCallback highlighter, void* userData = nullptr)
        {
            _Highlights = highlighter;
            _HighlightsUserData = userData;
            return *this;
        }
        Options& CodeHighlights(CodeHighlighter highlighter, void* userData = nullptr)
        {
            _CodeHighlights = highlighter;
            _CodeHighlightsUserData = userData;
            return *this;
        }
        Options& Images(ImageLoader loader, void* userData = nullptr)
        {
            _Images = loader;
            _ImagesUserData = userData;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("markdown");
        struct Data;
        static Json::Value CaptureData(const Data& data, SArena* arena);

        const SChar* HoveredUrl = nullptr;
        const SChar* ClickedUrl = nullptr;
        const SChar* HoveredImageUrl = nullptr;
        const SChar* ClickedImageUrl = nullptr;
        u32 SelectionStart = 0;
        u32 SelectionEnd = 0;
        bool Changed = false;

        bool HasSelection() const { return SelectionStart != SelectionEnd; }
    };

    enum class ScrollAlignment : u8 { Nearest, Start, Center };

    struct State;
    State* MakeState();
    void ReleaseState(State* state);

    void SetText(State* state, const SChar* text, u32 length);
    void Append(State* state, const SChar* text, u32 length);
    void Finish(State* state);
    TextEditor::TextView Text(const State* state);

    void ScrollToOffset(State* state, u32 offset, ScrollAlignment alignment = ScrollAlignment::Nearest);
    Opt<Rect32> OffsetRect(const State* state, u32 offset);

    void SelectAll(State* state);
    void ClearSelection(State* state);
    TextEditor::TextView SelectedText(State* state);
    TextEditor::TextView SelectedMarkdown(State* state);

    TextEditor::State* Editor(State* state);

    enum class Format : u8 { Bold, Italic, Strikethrough, Code, Link };
    void ToggleFormat(State* state, Format format);
    void SetHeading(State* state, u32 level);

    Result Build(const SChar* id, State* state, const Options& options = {});
}
