#pragma once
#include "loopui/renderer/image.h"
#include "loopui/ui/components/controls/text_editor.h"

namespace UI::Markdown
{
    enum class Mode : u8 { ReadOnly, Source, Wysiwyg };
    enum class BlockKind : u8
    {
        Paragraph,
        Heading,
        Quote,
        BulletList,
        OrderedList,
        TaskList,
        CodeBlock,
        Html,
        Rule,
        Image,
        Table,
    };
    enum class TableAlign : u8 { None, Left, Center, Right };

    struct ActiveState
    {
        BlockKind Block = BlockKind::Paragraph;
        u8 HeadingLevel = 0;
        u8 QuoteDepth = 0;
        u8 ListDepth = 0;
        u8 Bold : 1 = false;
        u8 Italic : 1 = false;
        u8 Strikethrough : 1 = false;
        u8 Code : 1 = false;
        u8 Link : 1 = false;
        u8 TaskChecked : 1 = false;
        u8 InTable : 1 = false;
        u8 CanUndo : 1 = false;
        u8 CanRedo : 1 = false;
    };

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
        Markdown::Mode _Mode = Markdown::Mode::ReadOnly;
        u8 _CopyMarkdown : 1 = false;
        u8 _CodeHeaders : 1 = false;
        u8 _AutoFocus : 1 = false;
        u8 _Bare : 1 = false;

        Options& Mode(Markdown::Mode mode)
        {
            _Mode = mode;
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

    struct State;
    State* MakeState();
    void ReleaseState(State* state);

    void SetText(State* state, const SChar* text, u32 length);
    void Append(State* state, const SChar* text, u32 length);
    void Finish(State* state);
    TextEditor::TextView Text(const State* state);

    void ScrollToOffset(State* state, u32 offset, ScrollAlignment alignment = ScrollAlignment::Nearest);
    Opt<Physical::Rect> OffsetRect(const State* state, u32 offset);

    void SelectAll(State* state);
    void ClearSelection(State* state);
    TextEditor::TextView SelectedText(State* state);
    TextEditor::TextView SelectedMarkdown(State* state);

    TextEditor::State* Editor(State* state);

    ActiveState Active(const State* state);

    enum class Format : u8 { Bold, Italic, Strikethrough, Code, Link };
    void ToggleFormat(State* state, Format format);
    void SetHeading(State* state, u32 level);
    void ToggleBlock(State* state, BlockKind kind);
    void Indent(State* state, bool inward);
    void InsertRule(State* state);
    void InsertTable(State* state, u32 columns = 3, u32 rows = 2);
    void InsertImage(State* state, const SChar* url = nullptr, const SChar* alt = nullptr);
    void InsertTableRow(State* state, bool after = true);
    void DeleteTableRow(State* state);
    void InsertTableColumn(State* state, bool after = true);
    void DeleteTableColumn(State* state);
    void SetTableColumnAlign(State* state, TableAlign align);
    void EditLink(State* state);
    void EditImage(State* state);
    void Undo(State* state);
    void Redo(State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});
}
