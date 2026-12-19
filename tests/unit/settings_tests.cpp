#include "tests/unit/support.h"
#include "loopui/core/json.h"
#include "loopui/host/settings_internal.h"
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#else
#include <sys/stat.h>
#endif

namespace UnitTests
{
    namespace Settings = Host::Settings;

    struct SettingsFiles
    {
        LoopTest::TempDir Dir{ S("settings") };
        SArena* Arena = SArena_Create({ .Name = "settings" });
        const SChar* Config = FileSystem::JoinPath(Arena, Dir.Path, S("config.json"));
        const SChar* Backup = FileSystem::JoinPath(Arena, Dir.Path, S("config.unreadable.json"));
        const SChar* SecondBackup = FileSystem::JoinPath(Arena, Dir.Path, S("config.unreadable-2.json"));

        ~SettingsFiles()
        {
            Settings::Internal::Bind(nullptr);
            SArena_Release(Arena);
        }

        bool Write(const char* text, u64 length) const
        {
            return Expect(Dir.Ready && Config && Backup && SecondBackup, "create temporary settings paths")
                && Expect(FileSystem::WriteEntireFileAtomic(Config, text, length), "write test config.json");
        }

        void Bind() const { Settings::Internal::Bind(Settings::Internal::Create(Arena, Dir.Path)); }

        bool Load(const char* text) const
        {
            if (!Write(text, strlen(text))) return false;
            Bind();
            return true;
        }

        const char* Read(const SChar* path) const
        {
            byte* bytes = nullptr;
            u64 length = 0;
            return FileSystem::ReadEntireFile(path, Arena, &bytes, &length, 64ull * 1024 * 1024) ? (const char*)bytes : nullptr;
        }

        Json::Value ReadConfig() const
        {
            const char* text = Read(Config);
            if (!text) return Json::MakeNull();
            const SChar* wide = LoopTest::Wide(Arena, text);
            return Json::Parse(Arena, wide, SStr_Length(wide));
        }
    };

    static f64 NumberAt(const Json::Value* root, const SChar* section, const SChar* key)
    {
        return Json::AsNumber(Json::Get(Json::Get(root, section), key), -1.0);
    }

    struct Counter
    {
        f64 Count = 0;
        u32 Loads = 0;
    };

    static void LoadCounter(const Json::Value* section, void* data)
    {
        Counter* counter = (Counter*)data;
        counter->Loads++;
        counter->Count = Json::AsNumber(Json::Get(section, S("count")), counter->Count);
    }

    static Json::Value SaveCounter(SArena* arena, void* data)
    {
        Json::Value section = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &section, S("count"), Json::MakeNumber(((Counter*)data)->Count));
        return section;
    }

    void Settings_RegisterSection_LoadsOnceAndPreservesUnknownSections()
    {
        SettingsFiles files;
        if (!files.Load("{\"app\":{\"count\":5},\"legacy\":{\"x\":1}}")) return;

        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 5 && counter.Loads == 1, "RegisterSection loads the section");

        Counter other;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &other });
        Expect(other.Loads == 0, "a second registration of a name is ignored");

        counter.Count = 6;
        Settings::Save();
        const auto root = files.ReadConfig();
        Expect(NumberAt(&root, S("app"), S("count")) == 6, "Save writes the section");
        Expect(NumberAt(&root, S("legacy"), S("x")) == 1, "Save keeps a section nothing registered");
        Expect(root.Type == Json::Type::Object && root.ObjectValue.Count == 2, "Save writes only the sections");
    }

    void Settings_SaveBeforeRegistration_PreservesAppData()
    {
        SettingsFiles files;
        if (!files.Load("{\"framework\":{\"count\":1},\"app\":{\"count\":42}}")) return;

        Counter framework;
        Settings::RegisterSection({ S("framework"), LoadCounter, SaveCounter, &framework });
        framework.Count = 2;
        Settings::Save();

        const auto root = files.ReadConfig();
        Expect(NumberAt(&root, S("app"), S("count")) == 42, "a save before the app registers keeps the app's data");

        Counter app;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &app });
        Expect(app.Count == 42, "the app then loads its data");
    }

    void Settings_MalformedJson_PreservesOriginalAndLoadsDefaults()
    {
        SettingsFiles files;
        const char* broken = "{\"app\":{\"count\":";
        if (!files.Load(broken)) return;

        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 0 && counter.Loads == 1, "an unreadable file loads as defaults");
        const char* aside = files.Read(files.Backup);
        Expect(aside && strcmp(aside, broken) == 0, "an unreadable file is moved aside unchanged");
        Expect(!FileSystem::Exists(files.Config), "nothing is left at config.json");

        counter.Count = 3;
        Settings::Save();
        const auto root = files.ReadConfig();
        Expect(NumberAt(&root, S("app"), S("count")) == 3, "a save starts a new file");
        aside = files.Read(files.Backup);
        Expect(aside && strcmp(aside, broken) == 0, "the file set aside is kept after a save");

        if (!files.Load("[1, 2, 3]")) return;
        const char* second = files.Read(files.SecondBackup);
        Expect(second && strcmp(second, "[1, 2, 3]") == 0, "a JSON file that isn't an object is moved to the next free name");
    }

    void Settings_OversizedFile_MovesWholeFileAside()
    {
        SettingsFiles files;
        const u64 length = 17ull * 1024 * 1024;
        char* text = SArena_PushArrayRaw<char>(files.Arena, length);
        memset(text, ' ', length);
        text[0] = '{';
        text[length - 1] = '}';
        if (!files.Write(text, length)) return;
        files.Bind();
        Expect(FileSystem::GetSize(files.Backup) == length, "a file over 16 MB is moved aside whole");
    }

    void Settings_EmptyFile_SkipsBackup()
    {
        SettingsFiles files;
        if (!files.Load("")) return;
        Expect(!FileSystem::Exists(files.Backup), "an empty file isn't set aside");
    }

    void Settings_Utf8ByteOrderMark_LoadsWithoutBackup()
    {
        SettingsFiles files;
        if (!files.Load("\xEF\xBB\xBF{\"app\":{\"count\":4}}")) return;
        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        Expect(counter.Count == 4, "a file starting with a byte-order mark loads");
        Expect(!FileSystem::Exists(files.Backup), "a file starting with a byte-order mark isn't set aside");
    }

    void Settings_ReadDenied_DoesNotOverwriteExistingFile()
    {
        SettingsFiles files;
        const char* saved = "{\"app\":{\"count\":8}}";
        if (!files.Write(saved, strlen(saved))) return;

#if S_PLATFORM_WINDOWS
        HANDLE file = ::CreateFileW((const wchar_t*)files.Config, GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (!Expect(file != INVALID_HANDLE_VALUE, "block reads of the settings file")) return;
        files.Bind();
        Expect(::CloseHandle(file), "release the settings file");
#else
        char path[FileSystem::MaxPathLength * 4];
        path[SStr_ToUtf8(files.Config, SStr_Length(files.Config), path, sizeof(path) - 1)] = 0;
        if (!Expect(::chmod(path, 0) == 0, "block reads of the settings file")) return;
        files.Bind();
        Expect(::chmod(path, 0644) == 0, "restore access to the settings file");
#endif
        Counter counter;
        Settings::RegisterSection({ S("app"), LoadCounter, SaveCounter, &counter });
        counter.Count = 1;
        Settings::Save();

        Expect(!FileSystem::Exists(files.Backup), "a file that can't be read isn't set aside");
        const char* after = files.Read(files.Config);
        Expect(after && strcmp(after, saved) == 0, "a file that can't be read isn't overwritten");
    }
}
