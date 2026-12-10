#pragma once
#include "loopui/core/types/schar.h"

struct SArena;

namespace Harness::Platform
{
    struct Arguments
    {
        u32 Count = 0;
        const SChar** Values = nullptr;
    };
    Arguments ReadArguments(SArena* arena, int argc, char** argv);

    bool WriteOutput(const char* bytes, u32 length);
    void WriteError(const char* message);
    bool ReadInput(SArena* arena, u32 maxBytes, char** bytes, u32* length);

    constexpr u32 MaxEndpointLength = 64;
    enum class Result { Success, Waiting, NotFound, AlreadyExists, Timeout, Disconnected, Error };
    struct Connection { void* Value = nullptr; };

    Result Listen(const SChar* endpoint);
    void StopListening();
    Result Accept(Connection* connection, u32 timeoutMs);
    Result Connect(const SChar* endpoint, Connection* connection, u32 timeoutMs);
    Result ReadSome(Connection connection, void* bytes, u32 capacity, u32* count, u32 timeoutMs);
    Result Write(Connection connection, const void* bytes, u32 length, u32 timeoutMs);
    void Close(Connection* connection);

    struct EnvVar
    {
        const SChar* Name = nullptr;
        const SChar* Value = nullptr;
    };
    struct Process
    {
        void* Value = nullptr;
        u64 Id = 0;
    };
    bool Launch(const SChar* const* arguments, u32 count, const SChar* outputPath, Process* process,
        const EnvVar* env = nullptr, u32 envCount = 0);
    bool FindProcess(u64 id, Process* process);
    Result WaitForExit(Process process, u32 timeoutMs, int* exitCode);
    void Terminate(Process process);
    void Release(Process* process);
    u64 CurrentProcessID();

    bool FullPath(const SChar* path, SChar* out, u32 capacity);
    bool ExecutablePath(SChar* out, u32 capacity);
    bool CurrentDirectory(SChar* out, u32 capacity);
    bool TempDirectory(SChar* out, u32 capacity);
    bool HomeDirectory(SChar* out, u32 capacity);
    bool GetEnv(const SChar* name, SChar* out, u32 capacity);
    bool NewestFile(const SChar* directory, const SChar* suffix, SChar* out, u32 capacity);
    bool ListFiles(const SChar* directory, const SChar* suffix, bool recursive, SArena* arena, const SChar*** paths, u32* count);
    bool ListSubdirectories(const SChar* directory, SArena* arena, const SChar*** names, u32* count);
    bool MarkExecutable(const SChar* path);
    bool CopyFileTo(const SChar* source, const SChar* destination);
    bool RenameDirectory(const SChar* from, const SChar* to);
    bool RemoveTree(const SChar* directory);
    bool Sha256File(const SChar* path, SChar* hexOut, u32 capacity);

    struct Library { void* Value = nullptr; };
    bool OpenLibrary(const SChar* path, Library* library);
    void* FindSymbol(Library library, const char* name);
    bool LibraryRange(Library library, void* knownSymbol, void** outBase, u64* outSize);
    void CloseLibrary(Library* library);
    struct Tree
    {
        u64 Stamp = 0;
        u64 Newest = 0;
        SChar NewestPath[1024] = {};
    };
    void ScanTree(const SChar* directory, const SChar* skip, bool (*accept)(const SChar* name), Tree* tree);
    void ScanFile(const SChar* path, Tree* tree);
    u64 ModifiedTime(const SChar* path);
    bool SetModifiedTime(const SChar* path, u64 time);
    u64 FileTimeNow();
    bool ReadTail(const SChar* path, u32 maxBytes, SArena* arena, char** bytes, u32* length);
    bool ReadAt(const SChar* path, u64 offset, u32 maxBytes, SArena* arena, char** bytes, u32* length, u64* size);
    bool AppendFile(const SChar* path, const char* bytes, u32 length);

    struct Symbol
    {
        const SChar* Function = nullptr;
        const SChar* File = nullptr;
        u32 Line = 0;
    };
    void Symbolize(const SChar* module, u64 base, const u64* addresses, u32 count, SArena* arena, Symbol* symbols);

    bool OpenTerminal(const SChar* const* arguments, u32 count);
    bool OpenDetached(const SChar* const* arguments, u32 count);
    bool EnableColors();

    struct MappedFile
    {
        void* View = nullptr;
        u64 Size = 0;
        void* FileHandle = nullptr;
        void* MapHandle = nullptr;
    };
    bool OpenMappedFile(const SChar* path, u64 size, bool create, bool writable, MappedFile* out);
    void CloseMappedFile(MappedFile* file);

    void Pause(u32 milliseconds);
}
