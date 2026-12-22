#pragma once
#include "loopui/ui/components/controls/text_editor.h"

namespace UI::Markdown
{
    struct CodeBlock
    {
        const SChar* Text = nullptr;
        u32 TextLength = 0;
        u32 LanguageStart = 0;
        u32 LanguageLength = 0;
        u32 Start = 0;
        u32 VisibleStart = 0;
        u32 VisibleEnd = 0;
    };
    using CodeHighlighter = void (*)(void* userData, const CodeBlock& code, TextHighlightSink* sink);

    struct Options : OptionsBase<Options,
        OptionCap::Text | OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        CodeHighlighter _CodeHighlights = nullptr;
        void* _CodeHighlightsUserData = nullptr;

        Options& CodeHighlights(CodeHighlighter highlighter, void* userData = nullptr)
        {
            _CodeHighlights = highlighter;
            _CodeHighlightsUserData = userData;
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
        u32 SelectionStart = 0;
        u32 SelectionEnd = 0;

        bool HasSelection() const { return SelectionStart != SelectionEnd; }
    };

    struct State;
    State* MakeState();
    void ReleaseState(State* state);

    void SetText(State* state, const SChar* text, u32 length);
    void Append(State* state, const SChar* text, u32 length);
    void Finish(State* state);
    TextEditor::TextView Text(const State* state);

    Result Build(const SChar* id, State* state, const Options& options = {});
}
