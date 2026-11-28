#include "loopui/pch.h"
#include "harness/platform.h"
#include "loopui/core/json.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/image/image.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/settings.h"
#include <stdio.h>
#include <string.h>
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include "loopui/platform/input/win32/win32_input_internal.h"
#else
#include <sys/stat.h>
#endif

namespace
{
    namespace Settings = Runtime::Settings;
    namespace Queue = Runtime::EventQueue;

    int g_failed = 0;
    int g_count = 0;

    void Expect(bool condition, const char* what)
    {
        ++g_count;
        if (condition) return;
        ++g_failed;
        printf("FAIL %s\n", what);
    }

    SChar g_directory[FileSystem::MaxPathLength];

    const SChar* PathOf(const SChar* name)
    {
        static SChar s_paths[4][FileSystem::MaxPathLength];
        static u32 s_next = 0;
        SChar* path = s_paths[s_next++ % 4];
        FileSystem::JoinPath(g_directory, name, path, FileSystem::MaxPathLength);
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
        char* text = (char*)SArena_Alloc(arena, length + 1, 1);
        memcpy(text, bytes, length);
        text[length] = 0;
        return text;
    }

    Json::Value ReadJson(SArena* arena, const SChar* name)
    {
        const char* text = ReadFile(arena, name);
        if (!text) return Json::MakeNull();
        const u32 length = (u32)strlen(text);
        SChar* wide = (SChar*)SArena_Alloc(arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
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

    void Reset()
    {
        Harness::Platform::RemoveTree(g_directory);
        FileSystem::MakeDirectory(g_directory);
    }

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
        Settings::Internal::State* state = Settings::Internal::Create(arena, g_directory);
        Settings::Internal::Bind(state);
        return state;
    }

    void SettingsRegisterLoads()
    {
        Reset();
        WriteFile(S("config.json"), "{\"app\":{\"count\":5},\"legacy\":{\"x\":1}}");
        SArena arena = SArena_MakeSmall();
        Start(&arena);

        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 5 && counter.Loads == 1, "RegisterSection loads the section");

        Counter other;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &other });
        Expect(other.Loads == 0, "a second registration of a name is ignored");

        counter.Count = 6;
        Settings::Save();
        Json::Value root = ReadJson(&arena, S("config.json"));
        Expect(NumberAt(&root, S("app"), S("count")) == 6, "Save writes the section");
        Expect(NumberAt(&root, S("legacy"), S("x")) == 1, "Save keeps a section nothing registered");
        Expect(root.Type == Json::Type::Object && root.ObjectValue.Count == 2, "Save writes only the sections");
        SArena_Release(&arena);
    }

    void SettingsSaveBeforeAppRegisters()
    {
        Reset();
        WriteFile(S("config.json"), "{\"framework\":{\"count\":1},\"app\":{\"count\":42}}");
        SArena arena = SArena_MakeSmall();
        Start(&arena);

        Counter framework;
        Settings::RegisterSection({ S("framework"), LoadCounter, SaveCounter, &framework });
        framework.Count = 2;
        Settings::Save();

        Json::Value root = ReadJson(&arena, S("config.json"));
        Expect(NumberAt(&root, S("app"), S("count")) == 42, "a save before the app registers keeps the app's data");

        Counter app;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &app });
        Expect(app.Count == 42, "the app then loads its data");
        SArena_Release(&arena);
    }

    void SettingsUnreadable()
    {
        Reset();
        const char* broken = "{\"app\":{\"count\":";
        WriteFile(S("config.json"), broken);
        SArena arena = SArena_MakeSmall();
        Start(&arena);

        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 0 && counter.Loads == 1, "an unreadable file loads as defaults");
        const char* aside = ReadFile(&arena, S("config.unreadable.json"));
        Expect(aside && strcmp(aside, broken) == 0, "an unreadable file is moved aside unchanged");
        Expect(!FileSystem::Exists(PathOf(S("config.json"))), "nothing is left at config.json");

        counter.Count = 3;
        Settings::Save();
        Json::Value root = ReadJson(&arena, S("config.json"));
        Expect(NumberAt(&root, S("app"), S("count")) == 3, "a save starts a new file");
        aside = ReadFile(&arena, S("config.unreadable.json"));
        Expect(aside && strcmp(aside, broken) == 0, "the file set aside is kept after a save");

        WriteFile(S("config.json"), "[1, 2, 3]");
        Start(&arena);
        const char* second = ReadFile(&arena, S("config.unreadable-2.json"));
        Expect(second && strcmp(second, "[1, 2, 3]") == 0, "a JSON file that isn't an object is moved to the next free name");
        SArena_Release(&arena);
    }

    void SettingsTooLarge()
    {
        Reset();
        const u64 length = 17ull * 1024 * 1024;
        SArena scratch = SArena_Make();
        char* text = (char*)SArena_Alloc(&scratch, length, 1);
        memset(text, ' ', length);
        text[0] = '{';
        text[length - 1] = '}';
        WriteFile(S("config.json"), text, length);

        SArena arena = SArena_MakeSmall();
        Start(&arena);
        Expect(FileSystem::GetSize(PathOf(S("config.unreadable.json"))) == length, "a file over 16 MB is moved aside whole");
        SArena_Release(&arena);
        SArena_Release(&scratch);
    }

    void SettingsEmpty()
    {
        Reset();
        WriteFile(S("config.json"), "");
        SArena arena = SArena_MakeSmall();
        Start(&arena);
        Expect(!FileSystem::Exists(PathOf(S("config.unreadable.json"))), "an empty file isn't set aside");
        SArena_Release(&arena);
    }

    void SettingsByteOrderMark()
    {
        Reset();
        WriteFile(S("config.json"), "\xEF\xBB\xBF{\"app\":{\"count\":4}}");
        SArena arena = SArena_MakeSmall();
        Start(&arena);
        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 4, "a file starting with a byte-order mark loads");
        Expect(!FileSystem::Exists(PathOf(S("config.unreadable.json"))), "a file starting with a byte-order mark isn't set aside");
        SArena_Release(&arena);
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

        SArena arena = SArena_MakeSmall();
        Start(&arena);
        block.Release();
        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        counter.Count = 1;
        Settings::Save();

        Expect(!FileSystem::Exists(PathOf(S("config.unreadable.json"))), "a file that can't be read isn't set aside");
        const char* after = ReadFile(&arena, S("config.json"));
        Expect(after && strcmp(after, saved) == 0, "a file that can't be read isn't overwritten");
        SArena_Release(&arena);
    }

    void FilesReadEmpty()
    {
        Reset();
        WriteFile(S("empty.txt"), "");
        SArena arena = SArena_MakeSmall();
        byte* data = nullptr;
        u64 size = 1;
        const bool read = FileSystem::ReadEntireFile(PathOf(S("empty.txt")), &arena, &data, &size, 1024);
        Expect(read && size == 0 && data && data[0] == 0 && data[1] == 0, "an empty file reads as no bytes, terminated");
        Expect(!FileSystem::ReadEntireFile(PathOf(S("missing.txt")), &arena, &data, &size, 1024) && !data && size == 0,
            "a missing file doesn't read");
        WriteFile(S("big.txt"), "12345");
        Expect(!FileSystem::ReadEntireFile(PathOf(S("big.txt")), &arena, &data, &size, 4), "a file over maxBytes doesn't read");

        FileSystem::File open = FileSystem::CreateForWrite(PathOf(S("open.txt")));
        FileSystem::Write(open, "held", 4);
        Expect(FileSystem::ReadEntireFile(PathOf(S("open.txt")), &arena, &data, &size, 1024) && size == 4,
            "a file another handle has open for writing still reads");
        FileSystem::Close(&open);
        SArena_Release(&arena);
    }

    u64 g_clock = 0;
    u64 Clock(void*) { return ++g_clock; }

    u32 g_calls = 0;
    void CountCall(void* data) { g_calls += (u32)(uintptr_t)data; }

    void QueueStall()
    {
        SArena arena = SArena_MakeSmall();
        Queue::Queue* queue = Queue::Create(&arena, { nullptr, Clock, nullptr });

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
            if (event.Kind == Queue::EventKind::PointerMove)
            {
                ordered = ordered && event.PointerPosition.X > lastX && buttons == 1;
                lastX = event.PointerPosition.X;
                moves++;
            }
            else if (event.Kind == Queue::EventKind::PointerButton)
            {
                ordered = ordered && (buttons == 0 ? event.PointerDown : !event.PointerDown);
                buttons++;
            }
            else if (event.Kind == Queue::EventKind::Call)
            {
                ordered = ordered && buttons == 2;
                event.Fn(event.Data);
                calls++;
            }
        }
        Expect(buttons == 2 && calls == 1000 && g_calls == 1000, "a long stall keeps every press, release and call");
        Expect(ordered, "a long stall keeps events in order");
        Expect(lastX == 19999, "the last pointer move is kept");
        Expect(moves == 127, "moves are merged once the queue is half full");
        Queue::Destroy(queue);
        SArena_Release(&arena);
    }

    void QueueShort()
    {
        SArena arena = SArena_MakeSmall();
        Queue::Queue* queue = Queue::Create(&arena, { nullptr, Clock, nullptr });
        for (i32 i = 0; i < 50; i++) Queue::PostPointerMove(queue, i, 0);
        u32 moves = 0;
        Queue::Event event;
        while (Queue::Pop(queue, &event)) moves++;
        Expect(moves == 50, "a short queue keeps every move");
        Queue::Destroy(queue);
        SArena_Release(&arena);
    }

    // A decoded image's first row is its top row on every platform; macOS once stored it upside down.
    void ImageRowsTopDown()
    {
        // BGRA: the top row is red, the bottom row blue.
        const u8 pixels[] = { 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
        SArena arena = SArena_MakeSmall();
        u8* png = nullptr;
        u32 size = 0;
        Image::Pixels decoded = {};
        const bool ok = Image::EncodePng(&arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, &png, &size)
            && Image::DecodePixels(&arena, png, size, &decoded) && decoded.Width == 2 && decoded.Height == 2;
        Expect(ok, "a 2x2 image encodes and decodes");
        if (ok)
        {
            const u8* top = decoded.Data;
            const u8* bottom = decoded.Data + decoded.Stride;
            Expect(top[2] > 200 && top[0] < 50 && bottom[0] > 200 && bottom[2] < 50, "a decoded image's first row is its top row");
        }

        u8* untouchedPng = (u8*)1;
        u32 untouchedSize = 42;
        Expect(!Image::EncodePng(&arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, nullptr, &untouchedSize) && untouchedSize == 0,
            "EncodePng rejects null outData and zeroes outSize");
        Expect(!Image::EncodePng(&arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, &untouchedPng, nullptr) && untouchedPng == nullptr,
            "EncodePng rejects null outSize and zeroes outData");
        Expect(!Image::EncodePng(&arena, 2, 2, 8, pixels, Image::PixelFormat::BGRA8Straight, nullptr, nullptr),
            "EncodePng rejects both null outputs");
        SArena_Release(&arena);
    }

#if S_PLATFORM_WINDOWS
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
#endif
}

int main(int, char**)
{
    SChar temp[FileSystem::MaxPathLength], name[64];
    SStr_Format(name, S("loopui-runtime-tests-%llu"), (unsigned long long)Harness::Platform::CurrentProcessID());
    if (!Harness::Platform::TempDirectory(temp, FileSystem::MaxPathLength) || !FileSystem::JoinPath(temp, name, g_directory, FileSystem::MaxPathLength))
    {
        printf("FAIL could not make a directory for the settings\n");
        return 1;
    }

    SettingsRegisterLoads();
    SettingsSaveBeforeAppRegisters();
    SettingsUnreadable();
    SettingsTooLarge();
    SettingsEmpty();
    SettingsByteOrderMark();
    SettingsUnreadableFileIsKept();
    FilesReadEmpty();
    QueueStall();
    QueueShort();
    ImageRowsTopDown();
#if S_PLATFORM_WINDOWS
    KeypadKeys();
#endif

    Harness::Platform::RemoveTree(g_directory);
    printf("%s Runtime: %d of %d checks failed\n", g_failed ? "FAIL" : "pass", g_failed, g_count);
    return g_failed ? 1 : 0;
}
