#include "loopui/pch.h"
#include "harness/cli/gallery/code_highlighter.h"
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
            "const auto result = UI::Markdown::Build(S(\"notes\"), view, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly));\n"
            "if (result.ClickedUrl) OpenLink(result.ClickedUrl);\n"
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
            UI::Markdown::Mode ViewMode = UI::Markdown::Mode::ReadOnly;
            bool CopyMarkdown = false;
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

        void FormatButtons()
        {
            const UI::Markdown::ActiveState active = UI::Markdown::Active(g->Document);
            constexpr const SChar* c_names[] = { S("Bold"), S("Italic"), S("Strikethrough"), S("Code"), S("Link") };
            const bool activeFormats[] = { (bool)active.Bold, (bool)active.Italic, (bool)active.Strikethrough, (bool)active.Code, (bool)active.Link };
            UI::BeginContainer(S("ctrl_md_formats"), WrapRowOptions());
            for (u32 i = 0; i < LoopUI::ArrayCount(c_names); ++i)
                if (UI::Button::Build(UI::KeyedID(S("ctrl_md_format"), i), Label(c_names[i]),
                        UI::Button::Options{}.Outline().Small().Toggled(activeFormats[i])).Activated())
                    UI::Markdown::ToggleFormat(g->Document, (UI::Markdown::Format)i);
            if (UI::Button::Build(S("ctrl_md_heading"), Label(S("H2")),
                    UI::Button::Options{}.Outline().Small().Toggled(active.Block == UI::Markdown::BlockKind::Heading && active.HeadingLevel == 2)).Activated())
                UI::Markdown::SetHeading(g->Document, active.HeadingLevel == 2 ? 0 : 2);
            if (g->ViewMode == UI::Markdown::Mode::Wysiwyg)
            {
                if (UI::Button::Build(S("ctrl_md_bullet"), Label(S("List")),
                        UI::Button::Options{}.Outline().Small().Toggled(active.Block == UI::Markdown::BlockKind::BulletList)).Activated())
                    UI::Markdown::ToggleBlock(g->Document, UI::Markdown::BlockKind::BulletList);
                if (UI::Button::Build(S("ctrl_md_task"), Label(S("Task")),
                        UI::Button::Options{}.Outline().Small().Toggled(active.Block == UI::Markdown::BlockKind::TaskList)).Activated())
                    UI::Markdown::ToggleBlock(g->Document, UI::Markdown::BlockKind::TaskList);
                if (UI::Button::Build(S("ctrl_md_quote"), Label(S("Quote")),
                        UI::Button::Options{}.Outline().Small().Toggled(active.QuoteDepth > 0)).Activated())
                    UI::Markdown::ToggleBlock(g->Document, UI::Markdown::BlockKind::Quote);
                if (UI::Button::Build(S("ctrl_md_table"), Label(S("Table")), UI::Button::Options{}.Outline().Small()).Activated())
                    UI::Markdown::InsertTable(g->Document, 3, 2);
            }
            UI::EndContainer();
        }

        void BuildPage(PageId)
        {
            StoryHeader(S("Formatted documents from Markdown source, to read, stream or edit in WYSIWYG or source mode."));
            Stream();

            BeginControls();
            const UI::SegmentedButton::Item modeItems[] = {
                { .Label = Label(S("Read")) },
                { .Label = Label(S("Source")) },
                { .Label = Label(S("WYSIWYG")) },
            };
            const auto modeSeg = UI::SegmentedButton::Build(S("ctrl_md_mode"), modeItems, LoopUI::ArrayCount(modeItems), (i32)g->ViewMode);
            if (modeSeg.ClickedIndex >= 0) g->ViewMode = (UI::Markdown::Mode)modeSeg.ClickedIndex;
            if (g->ViewMode != UI::Markdown::Mode::ReadOnly) FormatButtons();
            else if (UI::Toggle::Build(S("ctrl_md_copy"), g->CopyMarkdown, Label(S("Copy as Markdown"))).Toggled) g->CopyMarkdown = !g->CopyMarkdown;
            if (UI::Button::Build(S("ctrl_md_stream"), Label(S("Stream it")), UI::Button::Options{}.Outline().Small()).Activated())
            {
                UI::Markdown::SetText(g->Document, S(""), 0);
                g->StreamStartUs = UI::GetFrameTimeUs();
                g->Streamed = 0;
                g->Streaming = true;
                g->ViewMode = UI::Markdown::Mode::ReadOnly;
            }
            EndControls();

            BeginStage(S("md_stage"), 260, false);
            auto options = UI::Markdown::Options{}.Mode(g->ViewMode).CopyMarkdown(g->CopyMarkdown).Shortcuts(g->Actions)
                .Images(FindImage).CodeHeaders().CodeHighlights(CodeHighlighter::Highlight);
            if (g->ViewMode != UI::Markdown::Mode::ReadOnly) options.Height(UI::SizePixels(UI::Sp(440))).AutoFocus();
            const auto document = UI::Markdown::Build(S("stage_markdown"), g->Document, options);
            if (document.ClickedUrl)
                UI::Toast::Show(g->Host->Toasts, { .Title = Label(S("Link clicked")), .Message = Label(document.ClickedUrl), .Kind = UI::Toast::Kind::Info });
            EndStage();
        }
    }

    const DomainModule DocumentsModule = {
        .Initialize = Initialize,
        .BuildPage = BuildPage,
        .Shutdown = Shutdown,
    };
}
