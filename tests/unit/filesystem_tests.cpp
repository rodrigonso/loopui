#include "tests/unit/support.h"
#if S_PLATFORM_WINDOWS
#include "loopui/win32.h"
#include <thread>
#endif

namespace UnitTests
{
    void FileSystem_ParentPath_StopsAtRoot()
    {
        auto parent = [](const SChar* path, const SChar* expected)
        {
            const SChar* value = FileSystem::GetParent(g_arena, path);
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
    }

    void FileSystem_DirectoryAndFileOperations_RespectPathTypes()
    {
        LoopTest::TempDir directory(S("path_types"));
        const auto* parent = FileSystem::JoinPath(g_arena, directory.Path, S("folder"));
        const auto* file = FileSystem::JoinPath(g_arena, parent, S("note.txt"));
        if (!Expect(directory.Ready && parent && file, "create temporary paths")) return;
        Expect(!FileSystem::MakeDirectory(file) && !FileSystem::Exists(parent), "missing parents are not created");
        if (!Expect(FileSystem::MakeDirectory(parent) && FileSystem::MakeDirectory(parent), "directory creation is idempotent")) return;
        if (!Expect(FileSystem::WriteEntireFileAtomic(file, "note", 4), "write a file in the directory")) return;
        Expect(!FileSystem::MakeDirectory(file), "a file cannot stand in for a directory");
        Expect(!FileSystem::RemoveFile(parent) && FileSystem::GetSize(file) == 4, "removing a directory never removes its contents");
        Expect(FileSystem::RemoveFile(file) && !FileSystem::Exists(file) && FileSystem::RemoveFile(file), "file removal is idempotent");
        Expect(!FileSystem::RemoveFile(parent) && FileSystem::Exists(parent), "file removal rejects even an empty directory");
    }

    void FileSystem_ReadEntireFile_DistinguishesEmptyMissingAndOversizedFiles()
    {
        LoopTest::TempDir directory(S("read"));
        const auto* empty = FileSystem::JoinPath(g_arena, directory.Path, S("empty.txt"));
        const auto* missing = FileSystem::JoinPath(g_arena, directory.Path, S("missing.txt"));
        const auto* big = FileSystem::JoinPath(g_arena, directory.Path, S("big.txt"));
        const auto* held = FileSystem::JoinPath(g_arena, directory.Path, S("open.txt"));
        if (!Expect(directory.Ready && empty && missing && big && held, "create temporary file paths")) return;
        Expect(FileSystem::WriteEntireFileAtomic(empty, "", 0), "write empty file");
        byte* data = nullptr;
        u64 size = 1;
        auto read = [&](const SChar* path, u64 limit = 1024) { return FileSystem::ReadEntireFile(path, g_arena, &data, &size, limit); };
        Expect(read(empty) && size == 0 && data && data[0] == 0 && data[1] == 0, "an empty file reads as no bytes, terminated");
        Expect(!read(missing) && !data && size == 0, "a missing file doesn't read");
        Expect(FileSystem::WriteEntireFileAtomic(big, "12345", 5), "write oversized file");
        Expect(!read(big, 4), "a file over maxBytes doesn't read");

        FileSystem::File open = FileSystem::CreateForWrite(held);
        Expect(FileSystem::Write(open, "held", 4), "write through an open handle");
        Expect(FileSystem::Write(open, nullptr, 0) && !FileSystem::Write(open, nullptr, 1), "only empty writes may omit data");
        Expect(read(held) && size == 4, "a file another handle has open for writing still reads");
        byte prefix[8] = {};
        Expect(FileSystem::ReadInto(held, prefix, 2) == 2 && !memcmp(prefix, "he", 2), "read stops at capacity");
        Expect(FileSystem::ReadInto(held, prefix, sizeof(prefix)) == 4 && !memcmp(prefix, "held", 4), "read stops at EOF");
        FileSystem::Close(&open);
        Expect(!FileSystem::Write(open, nullptr, 0), "even empty writes require an open file");

        auto* limited = SArena_Create({ .Name = "limited read", .Reserve = 65536 });
        SArena_AllocRaw(limited, limited->Reserved - 7);
        const size_t used = limited->Used;
        Expect(!FileSystem::ReadEntireFile(held, limited, &data, &size, 4) && !data && !size && limited->Used == used,
            "a read that cannot fit its alignment and terminators leaves the arena unchanged");
        SArena_Release(limited);
    }

#if S_PLATFORM_WINDOWS
    void FileSystem_RenameDirectory_RetriesLocksAndReportsConflicts()
    {
        LoopTest::TempDir directory(S("rename"));
        const auto* staging = FileSystem::JoinPath(g_arena, directory.Path, S("staging"));
        const auto* dest = FileSystem::JoinPath(g_arena, directory.Path, S("sdk"));
        const auto* staged = FileSystem::JoinPath(g_arena, directory.Path, S("staging\\build.ps1"));
        const auto* installed = FileSystem::JoinPath(g_arena, directory.Path, S("sdk\\build.ps1"));
        if (!Expect(directory.Ready && staging && dest && staged && installed, "create temporary rename paths")) return;
        if (!Expect(FileSystem::MakeDirectory(staging), "create staging directory")) return;
        auto file = FileSystem::CreateForWrite(staged);
        if (!Expect(file.IsValid(), "hold a staged file open")) return;

        std::thread release([&file]()
        {
            SThreadSleep(100);
            FileSystem::Close(&file);
        });
        const u32 error = Harness::Platform::RenameDirectory(staging, dest);
        release.join();
        Expect(!error && FileSystem::Exists(installed), "rename succeeds after the file is released");

        Expect(FileSystem::MakeDirectory(staging), "create another staging directory");
        Expect(Harness::Platform::RenameDirectory(staging, dest) == ERROR_ALREADY_EXISTS, "rename reports a destination conflict");
    }
#endif
}
