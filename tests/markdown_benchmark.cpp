#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"
#include "loopui/core/types/arena_internal.h"
#include "loopui/ui/components/composites/collections/chat_view.h"
#include "loopui/ui/components/composites/fields/markdown.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include <algorithm>
#include <vector>

namespace
{
    using namespace UiTests;

    constexpr Logical::Size c_window = { 1280, 800 };

    void AppendReply(std::u16string* out, u32 number)
    {
        SChar text[2048];
        const u32 length = SStr_Format(text, S(
            "## Answer %u\n"
            "\n"
            "The rows above are **measured when they are first built**, so the total height of answer %u changes. That is why a "
            "position in pixels is *not enough* to find the way back, and [the documentation](https://example.com/%u) says so.\n"
            "\n"
            "1. Remember the first row in view by its key, not by its index.\n"
            "2. Load the older rows, which can take %u milliseconds.\n"
            "   - They arrive in pages of `%u`.\n"
            "   - Each page has its own ~~number~~ key.\n"
            "3. Put that row back where it was.\n"
            "\n"
            "```cpp\n"
            "const auto result%u = UI::ChatView::End(chat);\n"
            "if (result%u.NearStart && !loading)\n"
            "{\n"
            "    LoadOlderMessages(%u); // asks the server, and returns at once\n"
            "    loading = true;\n"
            "}\n"
            "```\n"
            "\n"
            "| Item | State | Tests |\n"
            "|:---|:---|---:|\n"
            "| Release notes %u | Needs a review | %u |\n"
            "| Keyboard support | **Done** | 12 |\n"
            "\n"
            "> Keys have to stay with their message, so don't use the index of row %u.\n"
            "\n"
            "Everything else follows from that. Tell me if you want the long version of answer %u, with the numbers.\n"
            "\n"),
            number, number, number, number % 900, number % 77, number, number, number, number, number % 13, number, number);
        out->append((const char16_t*)text, length);
    }

    std::u16string MakeText(u32 length)
    {
        std::u16string text;
        text.reserve((size_t)length + 2048);
        for (u32 i = 1; text.size() < length; ++i) AppendReply(&text, i);
        return text;
    }

    const SChar* Data(const std::u16string& text) { return (const SChar*)text.data(); }

    struct Stopwatch
    {
        u64 Start = Time::GetHighResTicks();
        f64 Ms() const { return (f64)(Time::GetHighResTicks() - Start) * 1000.0 / (f64)Time::GetHighResTickFrequency(); }
    };

    void Title(const char* name) { printf("\n== %s\n", name); }

    f64 At(std::vector<f32>& values, f64 part)
    {
        if (values.empty()) return 0.0;
        std::sort(values.begin(), values.end());
        return values[(size_t)((f64)(values.size() - 1) * part)];
    }

    void Frames(const char* what)
    {
        static std::vector<Perf::FrameTiming> timings(4096);
        const u32 count = Perf::GetTimings(timings.data(), (u32)timings.size());
        std::vector<f32> cpu, build, layout, render;
        for (u32 i = 0; i < count; ++i)
        {
            cpu.push_back(timings[i].CpuMs);
            build.push_back(timings[i].BuildMs);
            layout.push_back(timings[i].LayoutMs);
            render.push_back(timings[i].RenderMs);
        }
        const f64 frames = count ? count : 1;
        printf("%-34s %5u frames  p50 %7.3f  p99 %7.3f  max %8.3f ms | build %7.3f layout %6.3f render %6.3f | shaped %6.1f md lines %6.1f elements %5.0f | frame arena %6llu KB\n",
            what, count, At(cpu, 0.5), At(cpu, 0.99), At(cpu, 1.0), At(build, 0.5), At(layout, 0.5), At(render, 0.5),
            (f64)Perf::Get(Perf::Counter::TextShaped) / frames, (f64)Perf::Get(Perf::Counter::MarkdownLines) / frames,
            (f64)Perf::Get(Perf::Counter::ElementsBuilt) / frames, (unsigned long long)Perf::GetFrameArenaPeak() / 1024);
    }

    void Run(Session* app, const SChar* command)
    {
        const Json::Value& reply = Automation::Run(app->Engine, command);
        if (Automation::Succeeded(reply)) return;
        char text[256];
        SStr_ToUtf8(command, SStr_Length(command) + 1, text, sizeof(text));
        printf("  %s failed: ", text);
        Print(reply);
        LoopTest::g_failures++;
    }

    void Repeat(Session* app, const char* what, u32 count, const SChar* command)
    {
        Perf::Reset();
        for (u32 i = 0; i < count; ++i) Run(app, command);
        Frames(what);
    }

    void Frame(Session* app) { Run(app, S("step 1")); }
    void Settle(Session* app) { Run(app, S("wait")); }
    Input::Sink Events(Session* app) { return EventQueue::Sink(Host::GetEvents(app->Host)); }

    void Scroll(Session* app, const char* what, u32 count, f32 pixels)
    {
        Perf::Reset();
        for (u32 i = 0; i < count; ++i)
        {
            Events(app).PointerMove(300, 300);
            Events(app).Scroll({ .Y = -pixels, .Unit = Input::ScrollUnit::Pixel }, 0);
            Frame(app);
        }
        Frames(what);
    }

    struct Memory
    {
        struct Kind
        {
            const char* Name = nullptr;
            u32 Count = 0;
            size_t Used = 0;
            size_t Committed = 0;
        };
        std::vector<Kind> Kinds;
        u64 Committed = 0;
        u32 Arenas = 0;

        static Memory Now()
        {
            Memory memory;
            SArena_ForEachLive([](const SArenaStats& stats, void* user)
            {
                auto* all = (Memory*)user;
                if (stats.Name && !strcmp(stats.Name, "perf")) return;
                all->Committed += stats.Committed;
                all->Arenas++;
                const char* name = stats.Name ? stats.Name : "?";
                for (Kind& kind : all->Kinds)
                    if (!strcmp(kind.Name, name))
                    {
                        kind.Count++;
                        kind.Used += stats.Used;
                        kind.Committed += stats.Committed;
                        return;
                    }
                all->Kinds.push_back({ name, 1, stats.Used, stats.Committed });
            }, &memory);
            return memory;
        }
    };

    void Added(const char* what, const Memory& before, u32 items = 0)
    {
        const Memory now = Memory::Now();
        const f64 added = (f64)now.Committed - (f64)before.Committed;
        printf("%-34s +%.2f MB in %d arenas", what, added / 1048576.0, (i32)now.Arenas - (i32)before.Arenas);
        if (items) printf(", %.1f KB each", added / 1024.0 / items);
        printf("\n");
        std::vector<Memory::Kind> kinds;
        for (Memory::Kind kind : now.Kinds)
        {
            for (const Memory::Kind& old : before.Kinds)
                if (!strcmp(old.Name, kind.Name))
                {
                    kind.Count -= old.Count;
                    kind.Used -= old.Used;
                    kind.Committed -= old.Committed;
                }
            if ((i64)kind.Committed >= 64 * 1024) kinds.push_back(kind);
        }
        std::sort(kinds.begin(), kinds.end(), [](const auto& a, const auto& b) { return a.Committed > b.Committed; });
        for (size_t i = 0; i < kinds.size() && i < 9; ++i)
            printf("    %-28s %6d arenas  %9.1f KB committed  %9.1f KB used\n", kinds[i].Name, (i32)kinds[i].Count,
                (f64)kinds[i].Committed / 1024.0, (f64)kinds[i].Used / 1024.0);
    }

    enum class View { Reader, Editor, Wysiwyg, PlainEditor };

    struct DocumentApp
    {
        static inline UI::Markdown::State* Document = nullptr;
        static inline UI::TextEditor::State* Plain = nullptr;
        static inline View Shown = View::Reader;
        static inline u16 Width = 900;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Document = UI::Markdown::MakeState();
            Plain = UI::TextEditor::MakeState();
            Width = 900;
        }
        static void Shutdown()
        {
            UI::Markdown::ReleaseState(Document);
            UI::TextEditor::ReleaseState(Plain);
        }
        static void Build()
        {
            const bool reads = Shown == View::Reader;
            UI::BeginContainer(S("scroll"), UI::ElementOptions{}.Width(UI::SizePixels(Width)).Height(UI::SizeFill())
                .Overflow(reads ? UI::Overflow::Scroll : UI::Overflow::Hidden));
            if (Shown == View::PlainEditor)
                UI::TextEditor::Build(S("doc"), Plain, UI::TextEditor::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            else
            {
                const UI::Markdown::Mode mode = reads ? UI::Markdown::Mode::ReadOnly
                    : (Shown == View::Wysiwyg ? UI::Markdown::Mode::Wysiwyg : UI::Markdown::Mode::Source);
                UI::Markdown::Build(S("doc"), Document, UI::Markdown::Options{}.Mode(mode).CodeHeaders());
            }
            UI::EndContainer();
        }
        static UI::TextEditor::State* Editor() { return Shown == View::PlainEditor ? Plain : UI::Markdown::Editor(Document); }
    };

    void Resize(Session* app, u32 count)
    {
        Perf::Reset();
        for (u32 i = 0; i < count; ++i)
        {
            DocumentApp::Width -= 2;
            Frame(app);
        }
        Frames("resize, 2 px per frame");
    }

    void Document(View view, u32 length)
    {
        using App = DocumentApp;
        const char* names[] = { "Markdown, reading", "Markdown, editing", "Markdown, wysiwyg", "TextEditor, same text (baseline)" };
        char title[96];
        snprintf(title, sizeof(title), "%s, %u K characters", names[(u32)view], length / 1000);
        Title(title);

        const std::u16string text = MakeText(length);
        App::Shown = view;
        Session* app = OpenFor<App>(c_window);
        Settle(app);
        const Memory before = Memory::Now();

        Perf::Reset();
        const Stopwatch watch;
        if (view == View::PlainEditor) UI::TextEditor::SetText(App::Plain, Data(text), (u32)text.size());
        else UI::Markdown::SetText(App::Document, Data(text), (u32)text.size());
        const f64 set = watch.Ms();
        Frame(app);
        printf("SetText                            %.3f ms, %.3f ms with the first frame\n", set, watch.Ms());
        Repeat(app, "until settled", 1, S("wait"));
        Repeat(app, "idle", 120, S("step 1"));
        Scroll(app, "scroll 120 px per frame", 200, 120);
        Scroll(app, "scroll 10000 px per frame", 60, 10000);
        if (view == View::Reader)
        {
            Settle(app);
            const std::u16string tail = MakeText(200 * 25);
            Perf::Reset();
            for (u32 i = 0; i < 200; ++i)
            {
                UI::Markdown::Append(App::Document, Data(tail) + i * 25, 25);
                Frame(app);
            }
            Frames("append 25 characters per frame");
            UI::Markdown::Finish(App::Document);
        }
        else if (view == View::Wysiwyg)
        {
            Run(app, S("click doc --offset 300,300"));
            Settle(app);
            Perf::Reset();
            for (u32 k = 0; k < 100; ++k)
            {
                Events(app).Text(k % 6 == 5 ? ' ' : 'a');
                Frame(app);
            }
            Frames("type in view");
            Repeat(app, "new lines in view", 50, S("key enter"));
            Repeat(app, "undo", 50, S("key --action edit.undo"));
            const Stopwatch ser;
            const UI::TextEditor::TextView serialized = UI::Markdown::Text(App::Document);
            printf("Text() serialize                   %.3f ms (%u chars)\n", ser.Ms(), serialized.Length);
        }
        else
        {
            Run(app, S("click doc --offset 300,300"));
            const u32 places[] = { 0, (u32)text.size() / 2, (u32)text.size() };
            const char* what[] = { "type at the start", "type in the middle", "type at the end" };
            for (u32 i = 0; i < 3; ++i)
            {
                UI::TextEditor::SelectRange(App::Editor(), places[i], places[i]);
                Settle(app);
                Perf::Reset();
                for (u32 k = 0; k < 100; ++k)
                {
                    Events(app).Text(k % 6 == 5 ? ' ' : 'a');
                    Frame(app);
                }
                Frames(what[i]);
            }
            UI::TextEditor::SelectRange(App::Editor(), places[1], places[1]);
            Settle(app);
            Repeat(app, "new lines in the middle", 50, S("key enter"));
            Repeat(app, "undo", 50, S("key --action edit.undo"));
        }
        Settle(app);
        Resize(app, 40);
        Settle(app);
        Added("memory", before);

        const Stopwatch closing;
        Close(app);
        printf("close                              %.3f ms\n", closing.Ms());
    }

    struct ChatApp
    {
        struct Message
        {
            std::u16string Text;
            UI::Markdown::State* Document = nullptr;
        };
        static inline std::vector<Message> Messages;
        static inline UI::ChatView::State* Chat = nullptr;
        static inline u32 First = 0;

        static void Initialize(SArena*, SArena*, const SChar*) { Chat = UI::ChatView::MakeState(); }
        static void Shutdown()
        {
            for (Message& message : Messages) UI::Markdown::ReleaseState(message.Document);
            UI::ChatView::ReleaseState(Chat);
        }
        static u64 KeyAt(i64 row, void*) { return First + (u64)row + 1; }
        static UI::Markdown::State* MarkdownAt(i64 row, void*)
        {
            Message& message = Messages[First + (size_t)row];
            if (!message.Document && !message.Text.empty())
            {
                message.Document = UI::Markdown::MakeState();
                UI::Markdown::SetText(message.Document, Data(message.Text), (u32)message.Text.size());
            }
            return message.Document;
        }
        static void Build()
        {
            UI::ChatView::Begin(S("chat"), Chat, { .Count = (i64)(Messages.size() - First), .KeyAt = KeyAt, .MarkdownAt = MarkdownAt },
                UI::ChatView::Options{}.ContentPadding(16, 16));
            for (i64 row; UI::ChatView::NextRow(Chat, &row);)
            {
                UI::ChatView::BeginRow(Chat, row, UI::ElementOptions{}.Padding(UI::Padding(0, 24)));
                if (UI::Markdown::State* document = MarkdownAt(row, nullptr))
                    UI::Markdown::Build(S("text"), document, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly).CopyMarkdown().CodeHeaders());
                else UI::Text(S("tool"), SString_Literal(UI::GetArena(), S("Read list_core.cpp")));
                UI::ChatView::EndRow(Chat);
            }
            UI::ChatView::End(Chat);
        }
        static u32 Documents()
        {
            u32 count = 0;
            for (const Message& message : Messages) count += message.Document != nullptr;
            return count;
        }
    };

    void FillChat(u32 count)
    {
        ChatApp::Messages.clear();
        ChatApp::Messages.resize(count);
        ChatApp::First = 0;
        for (u32 i = 0; i < count; ++i)
        {
            if (i % 3 == 0) ChatApp::Messages[i].Text = u"Why does the list *jump* when I load older messages, and can you fix it in number " + std::u16string(1 + i % 7, u'x') + u"?";
            if (i % 3 == 2) AppendReply(&ChatApp::Messages[i].Text, i);
        }
    }

    void Chat(u32 count)
    {
        using App = ChatApp;
        char title[96];
        snprintf(title, sizeof(title), "ChatView, %u messages", count);
        Title(title);
        FillChat(count);
        const Memory before = Memory::Now();
        Session* app = OpenFor<App>(c_window);
        Perf::Reset();
        Frame(app);
        Frames("first frame");
        Repeat(app, "until settled", 1, S("wait"));
        Added("memory when opened, with the app", before);
        Repeat(app, "idle", 120, S("step 1"));
        Scroll(app, "scroll 120 px per frame", 300, -120);
        Scroll(app, "scroll 10000 px per frame", 60, -10000);

        Perf::Reset();
        UI::ChatView::ScrollToRow(App::Chat, count / 2);
        Frame(app);
        Settle(app);
        Frames("jump to the middle");

        App::First = count / 10;
        Settle(app);
        Perf::Reset();
        for (u32 i = 0; i < 10; ++i)
        {
            App::First -= count / 100;
            Frame(app);
        }
        Frames("load older messages, 1% per frame");
        UI::ChatView::ScrollToEnd(App::Chat);
        Frame(app);
        Settle(app);

        const std::u16string reply = MakeText(100000);
        App::Messages.push_back({ .Text = u" " });
        for (u32 part = 0; part < 4; ++part)
        {
            Perf::Reset();
            for (u32 at = 0; at < 1000; ++at)
            {
                UI::Markdown::State* document = App::MarkdownAt((i64)(App::Messages.size() - App::First) - 1, nullptr);
                UI::Markdown::Append(document, Data(reply) + (part * 1000 + at) * 25, 25);
                Frame(app);
            }
            char what[64];
            snprintf(what, sizeof(what), "stream, reply is %u K long", (part + 1) * 25);
            Frames(what);
        }
        UI::Markdown::Finish(App::Messages.back().Document);
        Close(app);
        App::Messages.clear();
    }

    void ChatMemory(u32 count)
    {
        using App = ChatApp;
        char title[96];
        snprintf(title, sizeof(title), "ChatView memory, %u messages read from end to start", count);
        Title(title);
        FillChat(count);
        Session* app = OpenFor<App>(c_window);
        Settle(app);
        const Memory before = Memory::Now();
        const u32 documents = App::Documents();
        size_t characters = 0;
        for (const auto& message : App::Messages) characters += message.Text.size();
        printf("text                               %.2f MB in %u documents\n", (f64)characters * 2 / 1048576.0, count / 3 * 2);
        Perf::Reset();
        for (u32 key = count; key > 1; key -= key > 2 ? 2 : 1)
        {
            UI::ChatView::ScrollToRow(App::Chat, key);
            Frame(app);
        }
        Settle(app);
        Frames("read all");
        Added("kept for the documents", before, App::Documents() - documents);
        Repeat(app, "idle afterwards", 60, S("step 1"));
        Close(app);

        FillChat(count);
        app = OpenFor<App>(c_window);
        Settle(app);
        const Memory unread = Memory::Now();
        const u32 opened = App::Documents();
        Run(app, S("click chat --offset 4,4"));
        Run(app, S("key --action edit.selectAll"));
        const Stopwatch copying;
        Run(app, S("key --action edit.copy"));
        printf("select all and copy                %.2f ms\n", copying.Ms());
        Added("kept for documents never shown", unread, App::Documents() - opened);
        Repeat(app, "idle with everything selected", 60, S("step 1"));
        const Stopwatch closing;
        Close(app);
        printf("close                              %.3f ms\n", closing.Ms());
        App::Messages.clear();
    }

    struct Benchmark
    {
        const char* Name;
        void (*Run)();
    };

    constexpr Benchmark c_benchmarks[] = {
        { "warm-up", [] { Document(View::Reader, 10000); } },
        { "read-10K", [] { Document(View::Reader, 10000); } },
        { "read-100K", [] { Document(View::Reader, 100000); } },
        { "read-1M", [] { Document(View::Reader, 1000000); } },
        { "read-10M", [] { Document(View::Reader, 10000000); } },
        { "edit-10K", [] { Document(View::Editor, 10000); } },
        { "edit-100K", [] { Document(View::Editor, 100000); } },
        { "edit-1M", [] { Document(View::Editor, 1000000); } },
        { "edit-10M", [] { Document(View::Editor, 10000000); } },
        { "wysiwyg-10K", [] { Document(View::Wysiwyg, 10000); } },
        { "wysiwyg-100K", [] { Document(View::Wysiwyg, 100000); } },
        { "wysiwyg-1M", [] { Document(View::Wysiwyg, 1000000); } },
        { "plain-100K", [] { Document(View::PlainEditor, 100000); } },
        { "plain-1M", [] { Document(View::PlainEditor, 1000000); } },
        { "plain-10M", [] { Document(View::PlainEditor, 10000000); } },
        { "chat-1K", [] { Chat(1000); } },
        { "chat-10K", [] { Chat(10000); } },
        { "chat-100K", [] { Chat(100000); } },
        { "chat-memory-1K", [] { ChatMemory(1000); } },
        { "chat-memory-10K", [] { ChatMemory(10000); } },
    };
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const char* only = nullptr;
    if (!LoopTest::ReadOption(argc, argv, "--only", only)) return 1;
    Host::InitializeProcess({ S("LoopUIMarkdownBenchmark"), nullptr, nullptr, true });
    for (const Benchmark& benchmark : c_benchmarks)
        if (LoopTest::MatchesFilter(benchmark.Name, only)) benchmark.Run();
    Host::ShutdownProcess();
    return LoopTest::g_failures ? 1 : 0;
}
