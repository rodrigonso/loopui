#include "loopui/pch.h"
#include "harness/cli/gallery/code_highlighter.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace
    {
        constexpr const SChar* c_prompts[] = {
            S("Why does the list jump when I load older messages?"),
            S("Can you add a test for that?"),
            S("What is left before we can ship?"),
        };
        struct Tool
        {
            const SChar* Name;
            const SChar* Output;
        };
        constexpr Tool c_tools[] = {
            { S("Read list_core.cpp"),
              S("void SettleMeasuredRows(State* state)\n"
                "{\n"
                "    state->Metrics.RefreshPending = false;\n"
                "    RefreshMetrics(state);\n"
                "}") },
            { S("Ran loopui test Controls"),
              S("pass collections.test\n"
                "pass inputs.test\n"
                "pass menus.test\n"
                "0 failed") },
            { S("Searched the repository for \"release\""),
              S("CHANGELOG.md\n"
                "docs/contributing.md\n"
                "tools/release.ps1") },
        };
        constexpr const SChar* c_replies[] = {
            S("The rows above are **measured when they are first built**, so their total height changes.\n"
              "\n"
              "1. Remember the first row in view by its key.\n"
              "2. Load the older rows.\n"
              "3. Put that row back where it was.\n"
              "\n"
              "`UI::ChatView` does this for you:\n"
              "\n"
              "```cpp\n"
              "const auto result = UI::ChatView::End(chat);\n"
              "if (result.NearStart) LoadOlderMessages();\n"
              "```\n"
              "\n"
              "Keys have to stay with their message, so *don't use the index*.\n"),
            S("Added. It loads a page of history and checks that nothing moved.\n"
              "\n"
              "```diff\n"
              "@@ -12,2 +12,3 @@\n"
              " Scroll(chat, -400);\n"
              "-CHECK(chat.Count == 30);\n"
              "+CHECK(chat.Count == 60);\n"
              "+CHECK(TopOf(message) == before);\n"
              "```\n"
              "\n"
              "- [x] Older messages arrive\n"
              "- [x] A reply grows at the same time\n"
              "- [ ] The window is resized meanwhile\n"),
            S("Two things, going by the open issues:\n"
              "\n"
              "| Item | State | Tests |\n"
              "|:---|:---|---:|\n"
              "| Release notes | Needs a review | 0 |\n"
              "| Keyboard support | **Done** | 12 |\n"
              "\n"
              "> The notes only need the new screenshots.\n"),
        };

        constexpr u32 c_historyCount = 3 * 400;
        constexpr u32 c_historyPage = 3 * 10;
        constexpr u64 c_toolUs = 900000;
        constexpr u64 c_charactersPerSecond = 220;

        enum class Kind : u8 { Prompt, Tool, Reply };

        struct Message
        {
            const SChar* Text = nullptr;
            const SChar* Output = nullptr;
            UI::Markdown::State* Document = nullptr;
            Kind Type = Kind::Prompt;
        };

        struct State
        {
            UI::ChatView::State* Chat = nullptr;
            UI::Accordion::State* Tools = nullptr;
            UI::DropdownMenu::State* Menu = nullptr;
            UI::TextInput::State* Draft = nullptr;
            SArena* Arena = nullptr;
            SArray<Message> Messages = {};
            u32 First = 0;
            u32 Replies = 0;
            u32 Streamed = 0;
            u64 TurnStartUs = 0;
            bool Working = false;
        };
        State* g = nullptr;

        void Initialize(SArena* arena, GalleryHost*)
        {
            g = SArena_Push<State>(arena);
            g->Chat = UI::ChatView::MakeState();
            g->Tools = UI::Accordion::MakeState();
            g->Menu = UI::DropdownMenu::MakeState();
            g->Draft = UI::TextInput::MakeState();
            g->Arena = SArena_Create({ .Name = "gallery chat" });
            g->Messages = SArray_MakeOwned<Message>(c_historyCount * 2, "gallery chat messages");
            for (u32 i = 0; i < c_historyCount; ++i)
            {
                const u32 turn = i / 3 % LoopUI::ArrayCount(c_replies);
                const Message messages[] = {
                    { .Text = c_prompts[turn], .Type = Kind::Prompt },
                    { .Text = c_tools[turn].Name, .Output = c_tools[turn].Output, .Type = Kind::Tool },
                    { .Text = c_replies[turn], .Type = Kind::Reply },
                };
                SArray_Push(&g->Messages, messages[i % 3]);
            }
            g->First = c_historyCount - c_historyPage;
        }

        void Shutdown()
        {
            for (u32 i = 0; i < g->Messages.Count; ++i) UI::Markdown::ReleaseState(g->Messages.Data[i].Document);
            SArray_ReleaseOwned(&g->Messages);
            SArena_Release(g->Arena);
            UI::TextInput::ReleaseState(g->Draft);
            UI::DropdownMenu::ReleaseState(g->Menu);
            UI::Accordion::ReleaseState(g->Tools);
            UI::ChatView::ReleaseState(g->Chat);
        }

        u64 KeyAt(i64 row, void*) { return g->First + (u64)row + 1; }

        UI::Markdown::State* MarkdownAt(i64 row, void*)
        {
            Message& message = g->Messages.Data[g->First + (u32)row];
            if (message.Type != Kind::Tool && !message.Document)
            {
                message.Document = UI::Markdown::MakeState();
                UI::Markdown::SetText(message.Document, message.Text, SStr_Length(message.Text));
            }
            return message.Document;
        }

        UI::Markdown::Options DocumentOptions()
        {
            return UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly).CodeHeaders().CodeHighlights(CodeHighlighter::Highlight);
        }

        void Send()
        {
            const SString draft = UI::TextInput::Text(g->Draft);
            if (g->Working || SString_IsEmpty(draft)) return;
            SArray_Push(&g->Messages, { .Text = SArena_PushCopy(g->Arena, SString_Cstr(draft), SString_Length(draft) + 1), .Type = Kind::Prompt });
            const Tool& tool = c_tools[g->Replies % LoopUI::ArrayCount(c_tools)];
            SArray_Push(&g->Messages, { .Text = tool.Name, .Output = tool.Output, .Type = Kind::Tool });
            UI::TextInput::Clear(g->Draft);
            UI::ChatView::ScrollToEnd(g->Chat);
            g->TurnStartUs = UI::GetFrameTimeUs();
            g->Working = true;
        }

        void Stop()
        {
            Message& last = g->Messages.Data[g->Messages.Count - 1];
            if (last.Document) UI::Markdown::Finish(last.Document);
            g->Working = false;
        }

        void Work()
        {
            if (!g->Working) return;
            UI::RequestNextFrame(UI::FrameReason::Animation);
            const u64 elapsed = UI::GetFrameTimeUs() - g->TurnStartUs;
            if (elapsed < c_toolUs) return;

            if (g->Messages.Data[g->Messages.Count - 1].Type == Kind::Tool)
            {
                SArray_Push(&g->Messages, { .Text = c_replies[g->Replies++ % LoopUI::ArrayCount(c_replies)],
                    .Document = UI::Markdown::MakeState(), .Type = Kind::Reply });
                g->Streamed = 0;
            }
            const Message& reply = g->Messages.Data[g->Messages.Count - 1];
            const u32 length = SStr_Length(reply.Text);
            const u32 due = min(length, (u32)((elapsed - c_toolUs) * c_charactersPerSecond / 1000000));
            UI::Markdown::Append(reply.Document, reply.Text + g->Streamed, due - g->Streamed);
            g->Streamed = due;
            if (due == length) Stop();
        }

        void BuildPrompt(UI::Markdown::State* document)
        {
            UI::BeginContainer(S("bubble"), UI::ElementOptions{}.MaxWidth(UI::SizePixels(UI::Sp(440)))
                .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M), UI::Sp(UI::Theme::Spacing::L)))
                .BorderRadius(UI::BorderRadius(UI::PanelCornerRadius()))
                .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::AccentSubtle)));
            UI::DropdownMenu::HandleContextMenu(g->Menu, UI::Markdown::Build(S("prompt"), document, DocumentOptions().Width(UI::SizeFit())));
            UI::EndContainer();
        }

        void BuildTool(const Message& message, u64 key, bool running)
        {
            UI::Accordion::Begin(S("tool"), g->Tools, UI::Accordion::Options{}.Bare().Small().AllowMultiple().Padding(UI::Padding(0)));
            UI::Accordion::BeginItem(g->Tools, key);
            UI::Accordion::BeginHeader(g->Tools, UI::Accordion::ItemOptions{}.Static(running));
            const u16 size = UI::Sp(14);
            if (running) UI::Spinner(S("running"), UI::SpinnerOptions{}.Diameter(size));
            else UI::Icon(S("done"), UI::IconId::Checkmark, UI::IconOptions{}.Width(UI::SizePixels(size)).Height(UI::SizePixels(size))
                .FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Success)));
            UI::Text(S("text"), Label(message.Text), SecondaryText());
            if (!running) UI::Accordion::Chevron(g->Tools);
            UI::Accordion::EndHeader(g->Tools);
            if (UI::Accordion::AcceptsContent(g->Tools))
                UI::Text(S("output"), Label(message.Output), SecondaryText().Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap)
                    .FontFamily(UI::Theme::MonoFontFamily()));
            if (UI::Accordion::EndItem(g->Tools).Toggled) UI::ChatView::HoldRow(g->Chat, key);
            UI::Accordion::End(g->Tools);
        }

        void BuildReply(const Message& message, UI::Markdown::State* document, u64 promptKey, bool streaming)
        {
            UI::DropdownMenu::HandleContextMenu(g->Menu, UI::Markdown::Build(S("reply"), document, DocumentOptions()));
            if (streaming) return;
            UI::BeginContainer(S("actions"), RowOptions().Gap(UI::Sp(UI::Theme::Spacing::S)).Margin(UI::Margin(UI::Sp(UI::Theme::Spacing::S), 0, 0, 0)));
            if (UI::Button::Build(S("copy"), Label(S("Copy")), UI::Button::Options{}.Outline().Small()).Activated())
                Clipboard::SetText(message.Text, SStr_Length(message.Text));
            if (UI::Button::Build(S("question"), Label(S("Back to question")), UI::Button::Options{}.Ghost().Small()).Activated())
                UI::ChatView::ScrollToRow(g->Chat, promptKey);
            UI::EndContainer();
        }

        void Copy(UI::TextEditor::TextView text) { Clipboard::SetText(text.Data, text.Length); }

        void BuildMenu()
        {
            UI::DropdownMenu::Begin(S("chat_menu"), g->Menu, {});
            if (UI::DropdownMenu::AcceptsContent(g->Menu))
            {
                const auto copy = UI::DropdownMenu::ItemOptions{}.Disabled(!UI::ChatView::HasSelection(g->Chat));
                if (UI::DropdownMenu::BuildItem(S("chat_copy"), g->Menu, Label(S("Copy")), copy).Activated())
                    Copy(UI::ChatView::SelectedText(g->Chat));
                if (UI::DropdownMenu::BuildItem(S("chat_copy_markdown"), g->Menu, Label(S("Copy as Markdown")), copy).Activated())
                    Copy(UI::ChatView::SelectedMarkdown(g->Chat));
                UI::DropdownMenu::Separator(g->Menu);
                if (UI::DropdownMenu::BuildItem(S("chat_select_all"), g->Menu, Label(S("Select all"))).Activated())
                    UI::ChatView::SelectAll(g->Chat);
            }
            UI::DropdownMenu::End(g->Menu);
        }

        void BuildTranscript()
        {
            const auto margin = UI::Padding(0, UI::Sp(UI::Theme::Spacing::XL));
            const u16 inset = UI::Sp(UI::Theme::Spacing::L);
            UI::ChatView::Begin(S("stage_chat"), g->Chat, { .Count = g->Messages.Count - g->First, .KeyAt = KeyAt, .MarkdownAt = MarkdownAt },
                UI::ChatView::Options{}.ContentPadding(inset, inset));
            for (i64 row; UI::ChatView::NextRow(g->Chat, &row);)
            {
                const u32 index = g->First + (u32)row;
                const Message& message = g->Messages.Data[index];
                UI::Markdown::State* document = MarkdownAt(row, nullptr);
                const bool prompt = message.Type == Kind::Prompt;
                const bool working = g->Working && index + 1 == g->Messages.Count;
                UI::ChatView::BeginRow(g->Chat, row, UI::ElementOptions{}.Padding(margin)
                    .AlignItems(prompt ? UI::AlignItems::End : UI::AlignItems::Stretch));
                if (prompt) BuildPrompt(document);
                else if (message.Type == Kind::Tool) BuildTool(message, KeyAt(row, nullptr), working);
                else BuildReply(message, document, KeyAt(row - 2, nullptr), working);
                UI::ChatView::EndRow(g->Chat);
            }
            const auto result = UI::ChatView::End(g->Chat);
            UI::DropdownMenu::HandleContextMenu(g->Menu, result);
            BuildMenu();
            if (result.NearStart && g->First)
            {
                g->First -= c_historyPage;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            if (result.AtEnd) return;
            UI::BeginContainer(S("latest_layer"), UI::ElementOptions{}.Position(UI::Position::Absolute)
                .Inset(UI::Inset(UI::InsetAuto, 0, UI::Sp(UI::Theme::Spacing::M), 0)).Row().JustifyContent(UI::JustifyContent::Center));
            if (UI::Button::Build(S("chat_latest"), Label(S("Jump to latest")),
                    UI::Button::Options{}.Small().BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised))).Activated())
                UI::ChatView::ScrollToEnd(g->Chat);
            UI::EndContainer();
        }

        void BuildComposer()
        {
            UI::BeginContainer(S("composer"), RowOptions().Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::M))));
            const auto draft = UI::TextInput::Build(S("chat_draft"), g->Draft,
                UI::TextInput::Options{}.Placeholder(S("Ask anything")).Width(UI::SizeFill()));
            if (g->Working)
            {
                if (UI::Button::Build(S("chat_stop"), Label(S("Stop")), UI::Button::Options{}.Outline()).Activated()) Stop();
            }
            else if (UI::Button::Build(S("chat_send"), Label(S("Send")), UI::Button::Options{}.Primary()).Activated() || draft.Submitted) Send();
            UI::EndContainer();
        }

        void BuildPage(PageId)
        {
            StoryHeader(S("A conversation with an agent. It follows a reply as it streams, and loads older messages as you scroll up."));
            Work();

            UI::BeginContainer(S("chat_stage"), PanelOptions().Height(UI::SizePixels(UI::Sp(520))).Padding(UI::Padding(0)).Gap(0)
                .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Background)));
            UI::BeginContainer(S("transcript"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            BuildTranscript();
            UI::EndContainer();
            BuildComposer();
            UI::EndContainer();

            UI::Text(S("chat_loaded"), FormatU32(S("%u messages loaded"), g->Messages.Count - g->First), MutedText());
        }
    }

    const DomainModule ChatModule = {
        .Initialize = Initialize,
        .BuildPage = BuildPage,
        .Shutdown = Shutdown,
    };
}
