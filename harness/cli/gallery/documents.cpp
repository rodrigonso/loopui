#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        constexpr const SChar* c_document = S(
            "# Release notes\n"
            "Headings, *emphasis*, **strong text**, ~~old text~~, `inline code` and [links](https://github.com/rodrigonso/loopui) "
            "all come from plain Markdown source. Only what changes is parsed and laid out again.\n"
            "\n"
            "## Before you ship\n"
            "- [x] Parse one line at a time\n"
            "- [x] Keep the selection while text arrives\n"
            "- [ ] Write the announcement\n"
            "  1. Draft it\n"
            "  2. Ask someone to read it\n"
            "\n"
            "> Quotes can hold other blocks, and **their own formatting**.\n"
            "\n"
            "### Showing a document\n"
            "```cpp\n"
            "// The state outlives the frame.\n"
            "UI::Markdown::SetText(view, text, length);\n"
            "UI::Markdown::Build(S(\"notes\"), view, UI::Markdown::Options{}.ReadOnly());\n"
            "```\n"
            "\n"
            "| Block | While it streams | Rows |\n"
            "|:---|:---|---:|\n"
            "| Table | Shown once its second line has arrived, and *formatted* from then on | 1,024 |\n"
            "| Image | Shown once its address is complete | [1](https://github.com/rodrigonso/loopui) |\n"
            "\n"
            "![A colour gradient](gradient)\n"
            "\n"
            "***\n"
            "Links are reported to the app, which decides what to open.\n");

        constexpr u64 c_charactersPerSecond = 220;

        constexpr u32 c_gradientWidth = 480;
        constexpr u32 c_gradientHeight = 96;

        struct State
        {
            GalleryHost* Host = nullptr;
            ::Image::Handle Gradient = {};
            UI::Markdown::State* Document = nullptr;
            UI::Markdown::Actions Actions = {};
            bool Editing = false;
            bool ShowMarkers = false;
            u64 StreamStartUs = 0;
            u32 Streamed = 0;
            bool Streaming = false;
        };
        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost* host)
        {
            g = SArena_Push<State>(arena);
            g->Host = host;
            g->Document = UI::Markdown::MakeState();
            g->Actions = UI::Markdown::RegisterActions();
            UI::Markdown::SetText(g->Document, c_document, SStr_Length(c_document));
        }

        void Shutdown()
        {
            UI::Markdown::ReleaseState(g->Document);
            ::Image::Release(&g->Gradient);
        }

        UI::Markdown::ImageSource FindImage(void*, const SChar* url)
        {
            if (SStr_Compare(url, S("gradient")) != 0) return {};
            if (!::Image::IsValid(g->Gradient))
            {
                const SArenaTemp scratch = SArena_BeginScratch();
                u32* pixels = SArena_PushArray<u32>(scratch.Arena, c_gradientWidth * c_gradientHeight);
                for (u32 y = 0; y < c_gradientHeight; ++y)
                    for (u32 x = 0; x < c_gradientWidth; ++x)
                        pixels[y * c_gradientWidth + x] = 0xFF000000u | (230 - y) << 16 | (90 + x / 6) << 8 | (60 + x / 3);
                g->Gradient = ::Image::LoadFromPixels({ c_gradientWidth, c_gradientHeight, c_gradientWidth * 4, (const u8*)pixels,
                    ::Image::PixelFormat::RGBA8Premultiplied }).Image;
                SArena_EndScratch(scratch);
            }
            return { .Handle = g->Gradient };
        }

        void Stream()
        {
            if (!g->Streaming) return;
            const u32 length = SStr_Length(c_document);
            const u64 elapsed = UI::GetFrameTimeUs() - g->StreamStartUs;
            const u32 due = min(length, (u32)(elapsed * c_charactersPerSecond / 1000000));
            UI::Markdown::Append(g->Document, c_document + g->Streamed, due - g->Streamed);
            g->Streamed = due;
            g->Streaming = due < length;
            if (g->Streaming) UI::RequestNextFrame(UI::FrameReason::Animation);
            else UI::Markdown::Finish(g->Document);
        }

        void HighlightComments(void*, const UI::Markdown::CodeBlock& code, UI::TextHighlightSink* sink)
        {
            for (u32 i = code.VisibleStart; i + 1 < code.VisibleEnd; ++i)
            {
                if (code.Text[i] != u'/' || code.Text[i + 1] != u'/') continue;
                const u32 start = i;
                while (i < code.VisibleEnd && code.Text[i] != u'\n') ++i;
                sink->Add({ .Start = start, .Length = i - start, .TextColor = UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted) });
            }
        }

        void FormatButtons()
        {
            constexpr const SChar* c_names[] = { S("Bold"), S("Italic"), S("Strikethrough"), S("Code"), S("Link") };
            UI::BeginContainer(S("ctrl_md_formats"), WrapRowOptions());
            for (u32 i = 0; i < LoopUI::ArrayCount(c_names); ++i)
                if (UI::Button::Build(UI::KeyedID(S("ctrl_md_format"), i), Label(c_names[i]), UI::Button::Options{}.Outline().Small()).Activated())
                    UI::Markdown::ToggleFormat(g->Document, (UI::Markdown::Format)i);
            if (UI::Button::Build(S("ctrl_md_heading"), Label(S("Heading")), UI::Button::Options{}.Outline().Small()).Activated())
                UI::Markdown::SetHeading(g->Document, 2);
            UI::EndContainer();
        }

        void BuildMarkdownPage()
        {
            StoryHeader(S("Formatted documents from Markdown source, to read, stream or edit in place."));
            Stream();

            BeginControls();
            if (UI::Toggle::Build(S("ctrl_md_edit"), g->Editing, Label(S("Edit"))).Toggled) g->Editing = !g->Editing;
            if (g->Editing)
            {
                if (UI::Toggle::Build(S("ctrl_md_markers"), g->ShowMarkers, Label(S("Show markers"))).Toggled) g->ShowMarkers = !g->ShowMarkers;
                FormatButtons();
            }
            if (UI::Button::Build(S("ctrl_md_stream"), Label(S("Stream it")), UI::Button::Options{}.Outline().Small()).Activated())
            {
                UI::Markdown::SetText(g->Document, S(""), 0);
                g->StreamStartUs = UI::GetFrameTimeUs();
                g->Streamed = 0;
                g->Streaming = true;
                g->Editing = false;
            }
            EndControls();

            BeginStage(S("md_stage"), 260, false);
            auto options = UI::Markdown::Options{}.ReadOnly(!g->Editing).ShowMarkers(g->ShowMarkers).Shortcuts(g->Actions)
                .CodeHighlights(HighlightComments).Images(FindImage);
            if (g->Editing) options.Height(UI::SizePixels(UI::Sp(440))).AutoFocus();
            const auto document = UI::Markdown::Build(S("stage_markdown"), g->Document, options);
            if (document.ClickedUrl)
                UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Link clicked")), .Message = Label(document.ClickedUrl), .Kind = UI::Toast::Kind::Info });
            EndStage();
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::Markdown: BuildMarkdownPage(); break;
                default: S_FAIL(S("Unknown Documents example"));
            }
        }
    }

    const DomainModule DocumentsModule = {
        .Initialize = Initialize,
        .BuildPage = BuildPage,
        .Shutdown = Shutdown,
    };
}
