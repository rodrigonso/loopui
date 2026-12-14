#include "tests/test_common.h"
#include "loopui/core/json.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/desktop/desktop_internal.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/host/host_internal.h"
#include <stdio.h>
#include <string.h>
#include <thread>
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include <shlobj.h>
#include "loopui/platform/input/win32/win32_input_internal.h"
#include "loopui/platform/windowing/win32/win32_windowing_internal.h"
#else
#include <sys/stat.h>
#endif

namespace
{
    namespace Settings = Host::Settings;
    namespace Queue = EventQueue;
    using LoopTest::Expect;

    const LoopTest::TempDir* g_tempDir = nullptr;

    const SChar* PathOf(const SChar* name)
    {
        static SChar s_paths[4][FileSystem::MaxPathLength];
        static u32 s_next = 0;
        SChar* path = s_paths[s_next++ % 4];
        g_tempDir->Join(name, path, FileSystem::MaxPathLength);
        return path;
    }

    void WriteFile(const SChar* name, const char* text, u64 length)
    {
        FileSystem::WriteEntireFileAtomic(PathOf(name), text, length);
    }

    void WriteFile(const SChar* name, const char* text) { WriteFile(name, text, strlen(text)); }

    const char* ReadFile(SArena* arena, const SChar* name)
    {
        byte* bytes = nullptr;
        u64 length = 0;
        if (!FileSystem::ReadEntireFile(PathOf(name), arena, &bytes, &length, 64ull * 1024 * 1024)) return nullptr;
        char* text = SArena_PushArrayRaw<char>(arena, length + 1);
        memcpy(text, bytes, length);
        text[length] = 0;
        return text;
    }

    Json::Value ReadJson(SArena* arena, const SChar* name)
    {
        const char* text = ReadFile(arena, name);
        if (!text) return Json::MakeNull();
        const u32 length = (u32)strlen(text);
        SChar* wide = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
        const u32 units = SStr_FromUtf8(text, length, wide, length);
        wide[units] = 0;
        return Json::Parse(arena, wide, units);
    }

    f64 NumberAt(const Json::Value* root, const SChar* section, const SChar* key)
    {
        const Json::Value* object = Json::Get(root, section);
        const Json::Value* value = object ? Json::Get(object, key) : nullptr;
        return Json::AsNumber(value, -1.0);
    }

    void Reset() { g_tempDir->Reset(); }

    struct Counter
    {
        f64 Count = 0;
        u32 Loads = 0;
    };

    void LoadCounter(const Json::Value* section, void* data)
    {
        Counter* counter = (Counter*)data;
        counter->Loads++;
        const Json::Value* count = section ? Json::Get(section, S("count")) : nullptr;
        counter->Count = Json::AsNumber(count, counter->Count);
    }

    Json::Value SaveCounter(SArena* arena, void* data)
    {
        Json::Value section = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &section, S("count"), Json::MakeNumber(((Counter*)data)->Count));
        return section;
    }

    Settings::Internal::State* Start(SArena* arena)
    {
        Settings::Internal::State* state = Settings::Internal::Create(arena, g_tempDir->Path);
        Settings::Internal::Bind(state);
        return state;
    }

    void SettingsRegisterLoads()
    {
        Reset();
        WriteFile(S("config.json"), "{\"app\":{\"count\":5},\"legacy\":{\"x\":1}}");
        SArena* arena = SArena_Create({ .Name = "settings register" });
        Start(arena);

        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 5 && counter.Loads == 1, "RegisterSection loads the section");

        Counter other;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &other });
        Expect(other.Loads == 0, "a second registration of a name is ignored");

        counter.Count = 6;
        Settings::Save();
        Json::Value root = ReadJson(arena, S("config.json"));
        Expect(NumberAt(&root, S("app"), S("count")) == 6, "Save writes the section");
        Expect(NumberAt(&root, S("legacy"), S("x")) == 1, "Save keeps a section nothing registered");
        Expect(root.Type == Json::Type::Object && root.ObjectValue.Count == 2, "Save writes only the sections");
        SArena_Release(arena);
    }

    void SettingsSaveBeforeAppRegisters()
    {
        Reset();
        WriteFile(S("config.json"), "{\"framework\":{\"count\":1},\"app\":{\"count\":42}}");
        SArena* arena = SArena_Create({ .Name = "settings save" });
        Start(arena);

        Counter framework;
        Settings::RegisterSection({ S("framework"), LoadCounter, SaveCounter, &framework });
        framework.Count = 2;
        Settings::Save();

        Json::Value root = ReadJson(arena, S("config.json"));
        Expect(NumberAt(&root, S("app"), S("count")) == 42, "a save before the app registers keeps the app's data");

        Counter app;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &app });
        Expect(app.Count == 42, "the app then loads its data");
        SArena_Release(arena);
    }

    void SettingsUnreadable()
    {
        Reset();
        const char* broken = "{\"app\":{\"count\":";
        WriteFile(S("config.json"), broken);
        SArena* arena = SArena_Create({ .Name = "settings unreadable" });
        Start(arena);

        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 0 && counter.Loads == 1, "an unreadable file loads as defaults");
        const char* aside = ReadFile(arena, S("config.unreadable.json"));
        Expect(aside && strcmp(aside, broken) == 0, "an unreadable file is moved aside unchanged");
        Expect(!FileSystem::Exists(PathOf(S("config.json"))), "nothing is left at config.json");

        counter.Count = 3;
        Settings::Save();
        Json::Value root = ReadJson(arena, S("config.json"));
        Expect(NumberAt(&root, S("app"), S("count")) == 3, "a save starts a new file");
        aside = ReadFile(arena, S("config.unreadable.json"));
        Expect(aside && strcmp(aside, broken) == 0, "the file set aside is kept after a save");

        WriteFile(S("config.json"), "[1, 2, 3]");
        Start(arena);
        const char* second = ReadFile(arena, S("config.unreadable-2.json"));
        Expect(second && strcmp(second, "[1, 2, 3]") == 0, "a JSON file that isn't an object is moved to the next free name");
        SArena_Release(arena);
    }

    void SettingsTooLarge()
    {
        Reset();
        const u64 length = 17ull * 1024 * 1024;
        SArena* scratch = SArena_Create({ .Name = "settings large scratch" });
        char* text = SArena_PushArrayRaw<char>(scratch, length);
        memset(text, ' ', length);
        text[0] = '{';
        text[length - 1] = '}';
        WriteFile(S("config.json"), text, length);

        SArena* arena = SArena_Create({ .Name = "settings large" });
        Start(arena);
        Expect(FileSystem::GetSize(PathOf(S("config.unreadable.json"))) == length, "a file over 16 MB is moved aside whole");
        SArena_Release(arena);
        SArena_Release(scratch);
    }

    void SettingsEmpty()
    {
        Reset();
        WriteFile(S("config.json"), "");
        SArena* arena = SArena_Create({ .Name = "settings empty" });
        Start(arena);
        Expect(!FileSystem::Exists(PathOf(S("config.unreadable.json"))), "an empty file isn't set aside");
        SArena_Release(arena);
    }

    void SettingsByteOrderMark()
    {
        Reset();
        WriteFile(S("config.json"), "\xEF\xBB\xBF{\"app\":{\"count\":4}}");
        SArena* arena = SArena_Create({ .Name = "settings bom" });
        Start(arena);
        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 4, "a file starting with a byte-order mark loads");
        Expect(!FileSystem::Exists(PathOf(S("config.unreadable.json"))), "a file starting with a byte-order mark isn't set aside");
        SArena_Release(arena);
    }

    // Holds config.json so this process can't read it, as another program can while the app starts;
    // the hold ends before the app saves, the case where saving would have overwritten it.
    struct ReadBlock
    {
#if S_PLATFORM_WINDOWS
        HANDLE File = INVALID_HANDLE_VALUE;
        void Hold(const SChar* path)
        {
            File = ::CreateFileW((const wchar_t*)path, GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        }
        void Release() { ::CloseHandle(File); }
#else
        char Path[FileSystem::MaxPathLength * 4] = {};
        void Hold(const SChar* path)
        {
            Path[SStr_ToUtf8(path, SStr_Length(path), Path, sizeof(Path) - 1)] = 0;
            ::chmod(Path, 0);
        }
        void Release() { ::chmod(Path, 0644); }
#endif
    };

    void SettingsUnreadableFileIsKept()
    {
        Reset();
        const char* saved = "{\"app\":{\"count\":8}}";
        WriteFile(S("config.json"), saved);
        ReadBlock block;
        block.Hold(PathOf(S("config.json")));

        SArena* arena = SArena_Create({ .Name = "settings kept" });
        Start(arena);
        block.Release();
        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        counter.Count = 1;
        Settings::Save();

        Expect(!FileSystem::Exists(PathOf(S("config.unreadable.json"))), "a file that can't be read isn't set aside");
        const char* after = ReadFile(arena, S("config.json"));
        Expect(after && strcmp(after, saved) == 0, "a file that can't be read isn't overwritten");
        SArena_Release(arena);
    }

    void PathRoots()
    {
        const auto scratch = SArena_BeginScratch();
        auto parent = [&](const SChar* path, const SChar* expected)
        {
            const SChar* value = FileSystem::GetParent(scratch.Arena, path);
            Expect(expected ? value && SStr_Compare(value, expected) == 0 : !value, "parent respects filesystem root");
        };
        parent(S("/"), nullptr);
        parent(S("/file"), S("/"));
        parent(S("relative/path/"), S("relative"));
#if S_PLATFORM_WINDOWS
        parent(S("C:/file"), S("C:/"));
        parent(S("//server/share"), nullptr);
        parent(S("//server/share/"), nullptr);
        parent(S("//server/share/file"), S("//server/share"));
        parent(S("//?/C:/"), nullptr);
        parent(S("//?/C:/file"), S("//?/C:/"));
        parent(S("//?/UNC/server/share"), nullptr);
        parent(S("//?/unc/server/share/file"), S("//?/unc/server/share"));
        parent(S("\\\\?\\UNC\\server\\share\\dir\\file"), S("\\\\?\\UNC\\server\\share\\dir"));
        parent(S("\\\\?\\C:\\file"), S("\\\\?\\C:\\"));
        parent(S("\\\\server\\share\\"), nullptr);
        parent(S("//?/Volume{1234}/file"), S("//?/Volume{1234}/"));
#endif
        SArena_EndScratch(scratch);
    }

    void DesktopLimitsAndCancellation()
    {
        namespace Service = Desktop::Internal;
        Service::Context context = {};
        Service::Bind(&context);
        const auto scratch = SArena_BeginScratch();
        const u32 length = Service::MaxInputBytes / sizeof(SChar);
        auto* large = SArena_PushArray<SChar>(scratch.Arena, length + 1);
        for (u32 i = 0; i < length; ++i) large[i] = 'x';
        Expect(!Desktop::ShowMessage({ .Message = large }).IsValid(), "oversized message rejected");
        large[length / 2] = 0;
        Expect(!Desktop::SaveFile({ .Title = large, .SuggestedName = large }, nullptr).IsValid(), "aggregate input bound");
        const SChar* extensions[] = { large, large };
        const Desktop::FileFilter filter = { S("filter"), extensions, 2 };
        Expect(!Desktop::OpenFile({ .Filters = &filter, .FilterCount = 1 }, nullptr).IsValid(), "nested input bound");
        SArena_EndScratch(scratch);
        Expect(!context.Count, "rejections do not consume slots");
        for (u32 i = 0; i < 16; ++i)
        {
            const bool multiple = i % 2 != 0;
            const auto id = Desktop::OpenFile({ .Multiple = multiple }, nullptr);
            Expect(id.IsValid(), "queue capacity");
            auto* arena = context.Last->Arena;
            Expect(arena->Reserved == (multiple ? Service::MultipleReserve : Service::RequestReserve), "bounded desktop arena");
            Expect(!Service::AllocatePath(arena, arena->Reserved / sizeof(SChar)), "result cannot overrun the request arena");
        }
        Expect(!Desktop::OpenFile({}, nullptr).IsValid(), "full queue rejects a request");
        Service::Shutdown();

        // Simulate a native owner without opening a window. Reject a cancellation, then accept its retry.
        Windowing::NativeWork* pending = nullptr;
        context = {};
        context.Window = { &pending };
        context.Post = [](Windowing::Handle owner, Windowing::NativeWork* work)
        {
            auto** slot = (Windowing::NativeWork**)owner.Value;
            if (*slot) return false;
            *slot = work;
            return true;
        };
        Service::Bind(&context);
        Desktop::Status outcome = Desktop::Status::Failed;
        auto id = Desktop::OpenFile({}, [](const Desktop::Result& r) { *(Desktop::Status*)r.UserData = r.Outcome; }, &outcome);
        Service::PresentNext();
        auto* show = pending;
        Expect(!Desktop::Cancel(id), "a failed post does not report cancellation");
        Expect(!context.First->Cancelled && context.First->References == 2, "failed cancellation retains no ownership");
        pending = nullptr;
        Expect(Desktop::Cancel(id), "failed native dismissal can be retried");
        show->Run(show->Data);
        Service::Dispatch();
        Expect(outcome == Desktop::Status::Cancelled, "cancelled callback delivered");
        pending->Run(pending->Data);
        Service::Shutdown();
    }

    void FilesReadEmpty()
    {
        Reset();
        WriteFile(S("empty.txt"), "");
        SArena* arena = SArena_Create({ .Name = "files read" });
        byte* data = nullptr;
        u64 size = 1;
        const bool read = FileSystem::ReadEntireFile(PathOf(S("empty.txt")), arena, &data, &size, 1024);
        Expect(read && size == 0 && data && data[0] == 0 && data[1] == 0, "an empty file reads as no bytes, terminated");
        Expect(!FileSystem::ReadEntireFile(PathOf(S("missing.txt")), arena, &data, &size, 1024) && !data && size == 0,
            "a missing file doesn't read");
        WriteFile(S("big.txt"), "12345");
        Expect(!FileSystem::ReadEntireFile(PathOf(S("big.txt")), arena, &data, &size, 4), "a file over maxBytes doesn't read");

        FileSystem::File open = FileSystem::CreateForWrite(PathOf(S("open.txt")));
        FileSystem::Write(open, "held", 4);
        Expect(FileSystem::ReadEntireFile(PathOf(S("open.txt")), arena, &data, &size, 1024) && size == 4,
            "a file another handle has open for writing still reads");
        FileSystem::Close(&open);
        SArena_Release(arena);
    }

    u64 g_clock = 0;
    u64 Clock(void*) { return ++g_clock; }

    u32 g_calls = 0;
    void CountCall(void* data) { g_calls += (u32)(uintptr_t)data; }

    void QueueStall()
    {
        SArena* arena = SArena_Create({ .Name = "queue stall" });
        Queue::Queue* queue = Queue::Create(arena, { nullptr, Clock, nullptr });

        Queue::PostPointerButton(queue, Input::PointerButton::Left, true, 0);
        for (i32 i = 0; i < 20000; i++) Queue::PostPointerMove(queue, i, i);
        Queue::PostPointerButton(queue, Input::PointerButton::Left, false, 0);
        for (u32 i = 0; i < 1000; i++) Queue::Call(queue, CountCall, (void*)(uintptr_t)1);

        u32 moves = 0, buttons = 0, calls = 0;
        bool ordered = true;
        i32 lastX = -1;
        Queue::Event event;
        while (Queue::Pop(queue, &event))
        {
            if (event.IsCall)
            {
                ordered = ordered && buttons == 2;
                event.Fn(event.Data);
                calls++;
            }
            else if (event.Input.Kind == Input::EventKind::MouseMove)
            {
                ordered = ordered && event.Input.Position.X > lastX && buttons == 1;
                lastX = event.Input.Position.X;
                moves++;
            }
            else if (event.Input.Kind == Input::EventKind::PointerDown || event.Input.Kind == Input::EventKind::PointerUp)
            {
                ordered = ordered && (buttons == 0 ? event.Input.Kind == Input::EventKind::PointerDown
                                                   : event.Input.Kind == Input::EventKind::PointerUp);
                buttons++;
            }
        }
        Expect(buttons == 2 && calls == 1000 && g_calls == 1000, "a long stall keeps every press, release and call");
        Expect(ordered, "a long stall keeps events in order");
        Expect(lastX == 19999, "the last pointer move is kept");
        Expect(moves == 127, "moves are merged once the queue is half full");
        Queue::Destroy(queue);
        SArena_Release(arena);
    }

    void QueueShort()
    {
        SArena* arena = SArena_Create({ .Name = "queue short" });
        Queue::Queue* queue = Queue::Create(arena, { nullptr, Clock, nullptr });
        for (i32 i = 0; i < 50; i++) Queue::PostPointerMove(queue, i, 0);
        u32 moves = 0;
        Queue::Event event;
        while (Queue::Pop(queue, &event)) moves++;
        Expect(moves == 50, "a short queue keeps every move");
        Queue::Destroy(queue);
        SArena_Release(arena);
    }

    void QueueStandaloneCalls()
    {
        const u32 live = SArena_LiveCount();
        SArena* arena = SArena_Create({ .Name = "queue standalone" });

        Queue::Queue* plain = Queue::Create(arena);
        Expect(Queue::Now(plain) > 0, "standalone queue has a live monotonic clock");
        Expect(Queue::DrainCalls(plain) == 0, "empty standalone queue drains zero calls");
        Queue::Destroy(plain);

        struct DispatchState
        {
            Queue::Queue* Queue = nullptr;
            SEvent Wake = {};
            u64 MainThread = 0;
            u32 Order[4] = {};
            u32 Count = 0;
            bool AllOnMain = true;
        } state = {};
        state.MainThread = SCurrentThreadId();

        auto onWake = [](void* user) { SEventSignal((SEvent*)user); };
        Queue::Queue* queue = Queue::Create(arena, onWake, &state.Wake);
        state.Queue = queue;

        struct Item
        {
            DispatchState* State;
            u32 Value;
            Item* Nested;
        };
        Item nestedItem = { &state, 3, nullptr };
        Item items[3] = {
            { &state, 1, nullptr },
            { &state, 2, &nestedItem },
            { &state, 4, nullptr },
        };

        auto run = [](void* data)
        {
            auto* item = (Item*)data;
            DispatchState* s = item->State;
            if (SCurrentThreadId() != s->MainThread) s->AllOnMain = false;
            if (s->Count < 4) s->Order[s->Count] = item->Value;
            s->Count++;
            if (item->Nested)
            {
                Queue::Call(s->Queue, [](void* nested)
                {
                    auto* n = (Item*)nested;
                    if (SCurrentThreadId() != n->State->MainThread) n->State->AllOnMain = false;
                    if (n->State->Count < 4) n->State->Order[n->State->Count] = n->Value;
                    n->State->Count++;
                }, item->Nested);
            }
        };

        std::thread worker([&]()
        {
            Queue::Call(queue, run, &items[0]);
            Queue::Call(queue, run, &items[1]);
            Queue::Call(queue, run, &items[2]);
        });
        worker.join();

        Expect(SEventWaitFor(&state.Wake, 1000), "background Call signals the standalone wake callback");
        Expect(Queue::DrainCalls(queue) == 4, "DrainCalls runs queued and re-entrant Call callbacks");
        Expect(state.AllOnMain, "DrainCalls runs callbacks on the draining thread");
        Expect(state.Count == 4 && state.Order[0] == 1 && state.Order[1] == 2 && state.Order[2] == 4 && state.Order[3] == 3,
            "DrainCalls preserves FIFO order");
        Expect(Queue::DrainCalls(queue) == 0, "second DrainCalls returns zero when empty");
        Expect(Queue::DrainCalls(nullptr) == 0, "DrainCalls tolerates nullptr");

        Queue::Destroy(queue);
        SArena_Release(arena);
        Expect(SArena_LiveCount() == live, "standalone queue leaves no arena behind");
    }

    // A decoded image's first row is its top row on every platform; macOS once stored it upside down.
    void ImageRowsTopDown()
    {
        // BGRA: the top row is red, the bottom row blue.
        const u8 pixels[] = { 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
        SArena* arena = SArena_Create({ .Name = "image rows" });
        u8* png = nullptr;
        u32 size = 0;
        Image::Pixels decoded = {};
        const bool ok = Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, &png, &size)
            && Image::DecodePixels(arena, png, size, &decoded) && decoded.Width == 2 && decoded.Height == 2;
        Expect(ok, "a 2x2 image encodes and decodes");
        if (ok)
        {
            const u8* top = decoded.Data;
            const u8* bottom = decoded.Data + decoded.Stride;
            Expect(top[2] > 200 && top[0] < 50 && bottom[0] > 200 && bottom[2] < 50, "a decoded image's first row is its top row");
        }

        u8* untouchedPng = (u8*)1;
        u32 untouchedSize = 42;
        Expect(!Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, nullptr, &untouchedSize) && untouchedSize == 0,
            "EncodePng rejects null outData and zeroes outSize");
        Expect(!Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, &untouchedPng, nullptr) && untouchedPng == nullptr,
            "EncodePng rejects null outSize and zeroes outData");
        Expect(!Image::EncodePng(arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, nullptr, nullptr),
            "EncodePng rejects both null outputs");
        SArena_Release(arena);
    }

    namespace Drop = Input::Internal::Drop;

    u32 MakeHtmlClip(char* out, u32 capacity, const char* sourceUrl, const char* before, const char* fragment, const char* after)
    {
        static constexpr char format[] =
            "Version:0.9\r\nStartHTML:%010u\r\nEndHTML:%010u\r\nStartFragment:%010u\r\nEndFragment:%010u\r\n%s%s%s";
        char source[256] = {};
        if (sourceUrl) snprintf(source, sizeof(source), "SourceURL:%s\r\n", sourceUrl);
        const u32 header = (u32)snprintf(nullptr, 0, format, 0u, 0u, 0u, 0u, source, "", "");
        const u32 start = header + (u32)strlen(before);
        const u32 end = start + (u32)strlen(fragment);
        const u32 total = end + (u32)strlen(after);
        snprintf(out, capacity, format, header, total, start, end, source, "", "");
        snprintf(out + header, capacity - header, "%s%s%s", before, fragment, after);
        return total;
    }

    bool SameText(const char* data, u32 start, u32 end, const char* expected)
    {
        return end - start == strlen(expected) && !memcmp(data + start, expected, end - start);
    }

    void DropHtmlClips()
    {
        char clip[1024];
        Drop::HtmlClip parsed;
        u32 size = MakeHtmlClip(clip, sizeof(clip), "https://example.com/page", "<html><body><!--StartFragment-->",
            "<img src=\"https://example.com/cat.png\">", "<!--EndFragment--></body></html>");
        Expect(Drop::ParseHtmlClip(clip, size, &parsed), "an HTML clip parses");
        Expect(SameText(clip, parsed.FragmentStart, parsed.FragmentEnd, "<img src=\"https://example.com/cat.png\">"), "the clip's fragment is its offsets'");
        Expect(SameText(clip, parsed.SourceUrlStart, parsed.SourceUrlEnd, "https://example.com/page"), "the clip's SourceURL is read");

        size = MakeHtmlClip(clip, sizeof(clip), nullptr, "<html><body>", "<b>bold</b>", "</body></html>");
        clip[size] = 0;
        Expect(Drop::ParseHtmlClip(clip, size + 1, &parsed) && SameText(clip, parsed.FragmentStart, parsed.FragmentEnd, "<b>bold</b>"),
            "a clip without a SourceURL keeps its fragment");
        Expect(parsed.SourceUrlStart == parsed.SourceUrlEnd, "a missing SourceURL is empty");

        const char* markers = "Version:0.9\r\nStartHTML:-1\r\nEndHTML:-1\r\n<html><!--StartFragment-->hi<!--EndFragment--></html>";
        Expect(Drop::ParseHtmlClip(markers, (u32)strlen(markers), &parsed) && SameText(markers, parsed.FragmentStart, parsed.FragmentEnd, "hi"),
            "without offsets the comments mark the fragment");

        const char* broken = "Version:0.9\r\nStartFragment:0000009999\r\nEndFragment:0000009999\r\n<html>no markers</html>";
        Expect(!Drop::ParseHtmlClip(broken, (u32)strlen(broken), &parsed), "offsets past the end and no markers fail");
        Expect(!Drop::ParseHtmlClip("plain text", 10, &parsed), "text with no header fails");
    }

    void PutLittle32(byte* at, u32 value)
    {
        for (u32 i = 0; i < 4; ++i) at[i] = (byte)(value >> (8 * i));
    }

    void PutDibHeader(byte* dib, u32 headerSize, i32 width, i32 height, u16 bitCount, u32 compression)
    {
        memset(dib, 0, headerSize);
        PutLittle32(dib, headerSize);
        PutLittle32(dib + 4, (u32)width);
        PutLittle32(dib + 8, (u32)height);
        dib[12] = 1;
        dib[14] = (byte)bitCount;
        PutLittle32(dib + 16, compression);
    }

    void DropBitmaps()
    {
        SArena* arena = SArena_Create({ .Name = "drop bitmaps" });
        u32 width = 0, height = 0;
        byte* pixels = nullptr;

        byte rgb[40 + 8 * 2] = {};
        PutDibHeader(rgb, 40, 2, 2, 24, 0);
        const byte rows[16] = { 1, 2, 3, 4, 5, 6, 0, 0, 7, 8, 9, 10, 11, 12, 0, 0 };
        memcpy(rgb + 40, rows, sizeof(rows));
        Expect(Drop::DecodeDib(arena, rgb, sizeof(rgb), &width, &height, &pixels) && width == 2 && height == 2, "a 24 bit DIB decodes");
        const byte expected[16] = { 7, 8, 9, 255, 10, 11, 12, 255, 1, 2, 3, 255, 4, 5, 6, 255 };
        Expect(pixels && !memcmp(pixels, expected, sizeof(expected)), "a bottom-up DIB comes out top-down, opaque, in BGRA");

        byte plain[40 + 4] = {};
        PutDibHeader(plain, 40, 1, -1, 32, 0);
        PutLittle32(plain + 40, 0x00112233);
        Expect(Drop::DecodeDib(arena, plain, sizeof(plain), &width, &height, &pixels) && pixels[0] == 0x33 && pixels[2] == 0x11 && pixels[3] == 255,
            "a 32 bit DIB whose alpha is all zero is opaque");

        byte fields[124 + 4] = {};
        PutDibHeader(fields, 124, 1, 1, 32, 3);
        PutLittle32(fields + 40, 0x00FF0000);
        PutLittle32(fields + 44, 0x0000FF00);
        PutLittle32(fields + 48, 0x000000FF);
        PutLittle32(fields + 52, 0xFF000000);
        PutLittle32(fields + 124, 0x80405060);
        Expect(Drop::DecodeDib(arena, fields, sizeof(fields), &width, &height, &pixels) && pixels[0] == 0x60 && pixels[1] == 0x50
                && pixels[2] == 0x40 && pixels[3] == 0x80,
            "a V5 DIB's masks place each channel and keep alpha");

        byte swapped[40 + 12 + 4] = {};
        PutDibHeader(swapped, 40, 1, 1, 32, 3);
        PutLittle32(swapped + 40, 0x000000FF);
        PutLittle32(swapped + 44, 0x0000FF00);
        PutLittle32(swapped + 48, 0x00FF0000);
        PutLittle32(swapped + 52, 0x00AABBCC);
        Expect(Drop::DecodeDib(arena, swapped, sizeof(swapped), &width, &height, &pixels) && pixels[0] == 0xAA && pixels[2] == 0xCC,
            "an info header's masks follow it");

        Expect(!Drop::DecodeDib(arena, rgb, 50, &width, &height, &pixels), "a DIB cut short fails");
        PutDibHeader(plain, 40, 1, 1, 8, 0);
        Expect(!Drop::DecodeDib(arena, plain, sizeof(plain), &width, &height, &pixels), "a palette DIB is not read");

        PutDibHeader(plain, 40, 1, 1, 32, 0);
        PutLittle32(plain + 32, 0x40000000u);
        Expect(!Drop::DecodeDib(arena, plain, sizeof(plain), &width, &height, &pixels), "a wrapping colorsUsed fails");
        byte badHeader[64] = {};
        PutDibHeader(badHeader, 44, 1, 1, 32, 3);
        Expect(!Drop::DecodeDib(arena, badHeader, sizeof(badHeader), &width, &height, &pixels), "a bitfield header too small for masks fails");

        byte wideMask[40 + 12 + 4] = {};
        PutDibHeader(wideMask, 40, 1, 1, 32, 3);
        PutLittle32(wideMask + 40, 0xFFFFFFFFu);
        PutLittle32(wideMask + 44, 0u);
        PutLittle32(wideMask + 48, 0u);
        PutLittle32(wideMask + 52, 0xFFFFFFFFu);
        Expect(Drop::DecodeDib(arena, wideMask, sizeof(wideMask), &width, &height, &pixels) && pixels[2] == 255,
            "a 32 bit channel mask scales without overflow");
        SArena_Release(arena);
    }

    void DropPayloads()
    {
        SArena* arena = SArena_Create({ .Name = "drop payloads" });
        const SChar* source = Input::FindHtmlImageSource(arena, S("<p>An <IMG alt=\"cat\" SRC='https://a.com/c.png?w=1&amp;h=2'></p>"));
        Expect(source && !SStr_Compare(source, S("https://a.com/c.png?w=1&h=2")), "an img's src is found and its references decoded");
        source = Input::FindHtmlImageSource(arena, S("<imgx src=a.png><img data-src=b.png src = c.png>"));
        Expect(source && !SStr_Compare(source, S("c.png")), "only an img's own src counts");
        Expect(!Input::FindHtmlImageSource(arena, S("<a href=x.png>no image</a>")), "HTML with no img has no source");

        const byte png[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 1, 0, 0, 0, 0, 64 };
        u32 width = 0, height = 0;
        Expect(Drop::ReadPngSize(png, sizeof(png), &width, &height) && width == 256 && height == 64, "a PNG's size comes from its header");

        const u32 live = SArena_LiveCount();
        Input::DropPayload* payload = Drop::Create();
        Expect(Drop::SetImagePng(payload, png, sizeof(png)) && payload->Image.Width == 256, "a payload takes a PNG");
        Input::DropPayload* other = Drop::Create();
        Expect(!Drop::SetImagePng(other, (const byte*)"GIF89a not a png at all.", 24) && !other->Kinds, "a payload refuses what isn't a PNG");
        Drop::Release(other);
        for (u32 i = 0; i <= Input::MaxDropFiles; ++i) Drop::AddFile(payload, S("C:/f.png"), 8);
        Expect(payload->FileCount == Input::MaxDropFiles && payload->Truncated, "files past the cap are left out");
        Drop::AddUrl(payload, S("https://a.com"), 13);
        Drop::AddUrl(payload, S("https://a.com"), 13);
        Expect(payload->UrlCount == 1, "a URL offered twice is kept once");
        byte* bytes = nullptr;
        Expect(!Drop::AddVirtualFile(payload, S("huge.bin"), 8, Input::MaxDropBytes, &bytes) && !bytes, "a file past the byte cap is left out");
        Expect(!Drop::AddVirtualFile(payload, S("wrap.bin"), 8, UINT64_MAX, &bytes) && !bytes, "a huge virtual file size does not wrap");
        Expect(Drop::AddVirtualFile(payload, S("small.txt"), 9, 3, &bytes) && bytes, "a small virtual file has room");
        const Input::DropSummary summary = Drop::Summarize(payload);
        Expect(summary.Has(Input::DropKind::Files) && summary.Has(Input::DropKind::VirtualFiles) && summary.Has(Input::DropKind::Image)
                && summary.FileCount == Input::MaxDropFiles && summary.VirtualFileCount == 1,
            "a summary counts what the payload holds");

        Queue::Queue* queue = Queue::Create(arena, { nullptr, Clock, nullptr });
        Queue::PostDrop(queue, 1, 2, payload);
        Queue::Destroy(queue);
        Expect(SArena_LiveCount() == live, "a queue releases the drops left in it");
        SArena_Release(arena);
    }

#if S_PLATFORM_WINDOWS
    void RenameExtractedDirectory()
    {
        Reset();
        const SChar* staging = PathOf(S("staging"));
        const SChar* dest = PathOf(S("sdk"));
        Expect(FileSystem::MakeDirectory(staging), "create staging directory");
        auto file = FileSystem::CreateForWrite(PathOf(S("staging\\build.ps1")));
        Expect(file.IsValid(), "hold a staged file open");
        if (!file.IsValid()) return;

        std::thread release([&file]()
        {
            Harness::Platform::Pause(100);
            FileSystem::Close(&file);
        });
        const u32 error = Harness::Platform::RenameDirectory(staging, dest);
        release.join();
        Expect(!error && FileSystem::Exists(PathOf(S("sdk\\build.ps1"))), "rename succeeds after the file is released");

        Expect(FileSystem::MakeDirectory(staging), "create another staging directory");
        Expect(Harness::Platform::RenameDirectory(staging, dest) == ERROR_ALREADY_EXISTS, "rename reports a destination conflict");
    }

    void PointerTracking()
    {
        SArena* arena = SArena_Create({ .Name = "pointer tracking" });
        u32 wakes = 0;
        auto onWake = [](void* user) { ++*(u32*)user; };
        Queue::Queue* queue = Queue::Create(arena, { &wakes, Clock, onWake });

        Windowing::Internal::PointerTracker tracker = {};
        Queue::Event evt = {};

        Expect(tracker.PostMove(queue, 10, 20) && wakes == 1, "first pointer move posts and wakes once");
        Expect(Queue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::MouseMove && evt.Input.Position.X == 10 && evt.Input.Position.Y == 20,
            "first pointer move queues its coordinates");

        Expect(!tracker.PostMove(queue, 10, 20) && wakes == 1 && Queue::IsEmpty(queue),
            "same-coordinate pointer move is suppressed without waking");

        Expect(tracker.PostMove(queue, 11, 20) && wakes == 2 && Queue::Pop(queue, &evt) && evt.Input.Position.X == 11,
            "changed pointer coordinates post and wake");

        tracker.TrackingClientLeave = true;
        Expect(!tracker.PostLeave(queue, false, true) && !tracker.TrackingClientLeave && wakes == 2 && Queue::IsEmpty(queue),
            "leave while captured clears tracking without posting or waking");

        tracker.TrackingClientLeave = true;
        Expect(tracker.PostLeave(queue, false, false) && !tracker.TrackingClientLeave && wakes == 3,
            "first uncaptured leave posts outside and wakes once");
        Expect(Queue::Pop(queue, &evt) && evt.Input.Kind == Input::EventKind::MouseMove
                && evt.Input.Position.X == Windowing::Internal::c_pointerOutside
                && evt.Input.Position.Y == Windowing::Internal::c_pointerOutside,
            "uncaptured leave queues c_pointerOutside");

        tracker.TrackingNonClientLeave = true;
        Expect(!tracker.PostLeave(queue, true, false) && !tracker.TrackingNonClientLeave && wakes == 3 && Queue::IsEmpty(queue),
            "duplicate leave while already outside clears tracking without posting or waking");

        Expect(tracker.PostMove(queue, 11, 20) && wakes == 4 && Queue::Pop(queue, &evt) && evt.Input.Position.X == 11,
            "re-entering at the prior coordinate after leave posts and wakes");

        tracker.Invalidate();
        Expect(tracker.PostMove(queue, 11, 20) && wakes == 5 && Queue::Pop(queue, &evt) && evt.Input.Position.X == 11,
            "invalidation (touch/DPI) lets the same coordinate post again");

        Queue::Destroy(queue);
        SArena_Release(arena);
    }

    Input::Key TranslateKeypad(UINT virtualKey, u16 scanCode, bool extended)
    {
        return Input::Internal::TranslateKeyCode({ (u16)virtualKey, scanCode, extended });
    }

    // The keypad's scan codes are its navigation keys' whatever NumLock says, so its digits are told
    // apart by the virtual key Windows reports, and the dedicated navigation keys by being extended.
    void KeypadKeys()
    {
        Expect(TranslateKeypad(VK_NUMPAD4, 0x4B, false) == Input::Key::FromCode(Input::KeyCode::Numpad4), "NumLock on: keypad 4 is Numpad4");
        Expect(TranslateKeypad(VK_DECIMAL, 0x53, false) == Input::Key::FromCode(Input::KeyCode::NumpadDecimal), "NumLock on: keypad . is NumpadDecimal");
        Expect(TranslateKeypad(VK_LEFT, 0x4B, false) == Input::Keys::ArrowLeft, "NumLock off: keypad 4 is Left");
        Expect(TranslateKeypad(VK_HOME, 0x47, false) == Input::Keys::Home, "NumLock off: keypad 7 is Home");
        Expect(TranslateKeypad(VK_DELETE, 0x53, false) == Input::Keys::Delete, "NumLock off: keypad . is Delete");
        Expect(TranslateKeypad(VK_CLEAR, 0x4C, false) == Input::Key::FromCode(Input::KeyCode::Numpad5), "NumLock off: keypad 5 stays Numpad5");
        Expect(TranslateKeypad(VK_LEFT, 0x4B, true) == Input::Keys::ArrowLeft, "the dedicated Left key is Left");
        Expect(TranslateKeypad(VK_RETURN, 0x1C, true) == Input::Key::FromCode(Input::KeyCode::NumpadEnter), "keypad Enter is NumpadEnter");
    }

    void SetData(IDataObject* data, const wchar_t* formatName, CLIPFORMAT format, const void* bytes, size_t size, LONG index = -1)
    {
        if (formatName) format = (CLIPFORMAT)::RegisterClipboardFormatW(formatName);
        HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
        memcpy(::GlobalLock(memory), bytes, size);
        ::GlobalUnlock(memory);
        FORMATETC query = { format, nullptr, DVASPECT_CONTENT, index, TYMED_HGLOBAL };
        STGMEDIUM medium = {};
        medium.tymed = TYMED_HGLOBAL;
        medium.hGlobal = memory;
        if (data->SetData(&query, &medium, TRUE) != S_OK) ::GlobalFree(memory);
    }

    void SetStream(IDataObject* data, const wchar_t* formatName, const void* bytes, u32 size, LONG index = -1)
    {
        FORMATETC query = { (CLIPFORMAT)::RegisterClipboardFormatW(formatName), nullptr, DVASPECT_CONTENT, index, TYMED_ISTREAM };
        STGMEDIUM medium = {};
        medium.tymed = TYMED_ISTREAM;
        HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
        memcpy(::GlobalLock(memory), bytes, size);
        ::GlobalUnlock(memory);
        ::CreateStreamOnHGlobal(memory, TRUE, &medium.pstm);
        if (data->SetData(&query, &medium, TRUE) != S_OK) medium.pstm->Release();
    }

    void SetVirtualFile(IDataObject* data, const wchar_t* name, u32 size)
    {
        FILEGROUPDESCRIPTORW group = {};
        group.cItems = 1;
        group.fgd[0].dwFlags = FD_FILESIZE;
        group.fgd[0].nFileSizeLow = size;
        wcscpy_s(group.fgd[0].cFileName, name);
        SetData(data, CFSTR_FILEDESCRIPTORW, 0, &group, sizeof(group));
    }

    void DropDataObjects()
    {
        const HRESULT ole = ::OleInitialize(nullptr);
        const u32 live = SArena_LiveCount();

        IDataObject* data = nullptr;
        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        const wchar_t c_paths[] = L"C:\\photos\\cat.png\0D:\\dog.jpg\0";
        byte drop[sizeof(DROPFILES) + sizeof(c_paths) + sizeof(wchar_t)] = {};
        ((DROPFILES*)drop)->pFiles = sizeof(DROPFILES);
        ((DROPFILES*)drop)->fWide = TRUE;
        memcpy(drop + sizeof(DROPFILES), c_paths, sizeof(c_paths));
        SetData(data, nullptr, CF_HDROP, drop, sizeof(drop));
        SetData(data, CFSTR_INETURLW, 0, L"https://example.com/cat.png\r\n", 30 * sizeof(wchar_t));
        SetData(data, nullptr, CF_UNICODETEXT, L"dragged text", 13 * sizeof(wchar_t));
        char clip[512];
        const u32 clipSize = MakeHtmlClip(clip, sizeof(clip), "https://example.com/", "<html><body><!--StartFragment-->",
            "<img src=\"https://example.com/caf\xC3\xA9.png\">", "<!--EndFragment--></body></html>");
        SetData(data, L"HTML Format", 0, clip, clipSize);
        byte dib[40 + 4] = {};
        PutDibHeader(dib, 40, 1, 1, 32, 0);
        PutLittle32(dib + 40, 0x00102030);
        SetData(data, nullptr, CF_DIB, dib, sizeof(dib));

        const Input::DropSummary summary = Windowing::Internal::SummarizeDropData(data);
        Expect(summary.FileCount == 2 && summary.Has(Input::DropKind::Urls) && summary.Has(Input::DropKind::Text) && summary.Has(Input::DropKind::Html)
                && summary.Has(Input::DropKind::Image) && !summary.Has(Input::DropKind::VirtualFiles),
            "a drag's summary names what it offers");
        Input::DropPayload* payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->FileCount == 2 && !SStr_Compare(payload->Files[0], S("C:\\photos\\cat.png")) && !SStr_Compare(payload->Files[1], S("D:\\dog.jpg")),
            "a file manager's paths are read");
        Expect(payload->UrlCount == 1 && !SStr_Compare(payload->Urls[0], S("https://example.com/cat.png")), "a link is read, without its line break");
        Expect(payload->Text && !SStr_Compare(payload->Text, S("dragged text")), "text is read");
        Expect(payload->Html && !SStr_Compare(payload->Html, S("<img src=\"https://example.com/caf\u00e9.png\">"))
                && payload->HtmlSourceUrl && !SStr_Compare(payload->HtmlSourceUrl, S("https://example.com/")),
            "HTML's fragment and source are read from UTF-8");
        u32 width = 0, height = 0;
        Expect(payload->Has(Input::DropKind::Image) && Drop::ReadPngSize(payload->Image.Png, payload->Image.PngSize, &width, &height) && width == 1
                && height == 1,
            "a bitmap is encoded as PNG");
        Drop::Release(payload);

        payload = Windowing::Internal::ReadDropData(data, Input::DropKind::Files);
        Expect(payload->Kinds == Input::DropKind::Files && payload->FileCount == 2 && !payload->Text && !payload->Html && !payload->Image.Png,
            "wantedKinds reads only the kinds the target accepts");
        Drop::Release(payload);
        data->Release();

        struct FailingStream final : IStream
        {
            ULONG Refs = 1;
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
            {
                if (!out) return E_POINTER;
                if (id == __uuidof(IUnknown) || id == __uuidof(ISequentialStream) || id == __uuidof(IStream))
                {
                    *out = static_cast<IStream*>(this);
                    AddRef();
                    return S_OK;
                }
                *out = nullptr;
                return E_NOINTERFACE;
            }
            ULONG STDMETHODCALLTYPE AddRef() override { return ++Refs; }
            ULONG STDMETHODCALLTYPE Release() override
            {
                const ULONG r = --Refs;
                if (!r) delete this;
                return r;
            }
            HRESULT STDMETHODCALLTYPE Read(void*, ULONG, ULONG* read) override
            {
                if (read) *read = 0;
                return E_FAIL;
            }
            HRESULT STDMETHODCALLTYPE Write(const void*, ULONG, ULONG*) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER*) override { return S_OK; }
            HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Stat(STATSTG*, DWORD) override { return E_NOTIMPL; }
            HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }
        };
        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        SetVirtualFile(data, L"broken.bin", 16);
        {
            FORMATETC query = { (CLIPFORMAT)::RegisterClipboardFormatW(CFSTR_FILECONTENTS), nullptr, DVASPECT_CONTENT, 0, TYMED_ISTREAM };
            STGMEDIUM medium = {};
            medium.tymed = TYMED_ISTREAM;
            medium.pstm = new FailingStream();
            if (data->SetData(&query, &medium, TRUE) != S_OK) medium.pstm->Release();
        }
        payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->VirtualFileCount == 0 && !payload->Has(Input::DropKind::VirtualFiles), "a failing virtual file stream is skipped");
        Drop::Release(payload);
        data->Release();

        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        {
            FILEGROUPDESCRIPTORW group = {};
            group.cItems = 1;
            group.fgd[0].dwFlags = FD_FILESIZE;
            group.fgd[0].nFileSizeHigh = 1;
            wcscpy_s(group.fgd[0].cFileName, L"huge.iso");
            SetData(data, CFSTR_FILEDESCRIPTORW, 0, &group, sizeof(group));
        }
        payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->VirtualFileCount == 0 && payload->Truncated, "an oversized FD_FILESIZE is skipped and marks Truncated");
        Drop::Release(payload);
        data->Release();

        ::SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data));
        const byte c_contents[] = { 'G', 'I', 'F', '8', '9', 'a', 1, 2, 3 };
        SetVirtualFile(data, L"cat.gif", sizeof(c_contents));
        SetStream(data, CFSTR_FILECONTENTS, c_contents, sizeof(c_contents), 0);
        const byte png[24] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 7, 0, 0, 0, 9 };
        SetStream(data, L"PNG", png, sizeof(png));
        SetData(data, L"text/x-moz-url", 0, L"https://example.com/cat.gif\nA cat", 34 * sizeof(wchar_t));
        payload = Windowing::Internal::ReadDropData(data);
        Expect(payload->VirtualFileCount == 1 && !SStr_Compare(payload->VirtualFiles[0].Name, S("cat.gif"))
                && payload->VirtualFiles[0].Size == sizeof(c_contents) && !memcmp(payload->VirtualFiles[0].Bytes, c_contents, sizeof(c_contents)),
            "a virtual file's name and streamed bytes are read");
        Expect(payload->Image.Width == 7 && payload->Image.Height == 9, "a PNG offered as such is kept as it is");
        Expect(payload->UrlCount == 1 && !SStr_Compare(payload->Urls[0], S("https://example.com/cat.gif")), "Firefox's URL is its first line");
        Drop::Release(payload);
        data->Release();

        Expect(SArena_LiveCount() == live, "reading a drag leaves no memory behind");
        if (SUCCEEDED(ole)) ::OleUninitialize();
    }
#endif
}

void RunRuntimeTests()
{
    LoopTest::TempDir dir(S("runtime"));
    Expect(dir.Ready, "make a directory for the settings");
    if (!dir.Ready) return;
    g_tempDir = &dir;

    SettingsRegisterLoads();
    SettingsSaveBeforeAppRegisters();
    SettingsUnreadable();
    SettingsTooLarge();
    SettingsEmpty();
    SettingsByteOrderMark();
    SettingsUnreadableFileIsKept();
    PathRoots();
    DesktopLimitsAndCancellation();
    FilesReadEmpty();
    QueueStall();
    QueueShort();
    QueueStandaloneCalls();
    ImageRowsTopDown();
    DropHtmlClips();
    DropBitmaps();
    DropPayloads();
#if S_PLATFORM_WINDOWS
    RenameExtractedDirectory();
    PointerTracking();
    KeypadKeys();
    DropDataObjects();
#endif
    g_tempDir = nullptr;
}
