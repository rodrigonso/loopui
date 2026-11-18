#pragma once
#include "loopui/core/types/schar.h"

struct SArena;

// Operating-system services shared by the in-app harness and the loopui CLI.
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
    // Reads standard input to its end, failing if it holds maxBytes or more.
    bool ReadInput(SArena* arena, u32 maxBytes, char** bytes, u32* length);

    // An endpoint is a user-only local channel named by the CLI: a named pipe on Windows and a
    // Unix socket on macOS. A process listens on at most one.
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

    struct Process
    {
        void* Value = nullptr;
        u64 Id = 0;
    };
    // Starts a process that outlives the caller, with standard output and error appended to outputPath.
    // The first argument is a path to the program, or the name of one to find on the PATH.
    bool Launch(const SChar* const* arguments, u32 count, const SChar* outputPath, Process* process);
    bool FindProcess(u64 id, Process* process);
    // Success once the process has exited. The exit code is 0 when the platform cannot read it.
    Result WaitForExit(Process process, u32 timeoutMs, int* exitCode);
    void Terminate(Process process);
    void Release(Process* process);
    u64 CurrentProcessID();

    bool FullPath(const SChar* path, SChar* out, u32 capacity);
    bool ExecutablePath(SChar* out, u32 capacity);
    bool TempDirectory(SChar* out, u32 capacity);
    // The most recently modified file in directory whose name ends with suffix.
    bool NewestFile(const SChar* directory, const SChar* suffix, SChar* out, u32 capacity);
    // The full paths of the files in directory whose names end with suffix, in no particular order:
    // those directly in it or, when recursive, at any depth, without following links to
    // directories. False when directory cannot be listed, as when it is a file.
    bool ListFiles(const SChar* directory, const SChar* suffix, bool recursive, SArena* arena, const SChar*** paths, u32* count);
    // Lets a file run as a program, on a platform that asks for that.
    bool MarkExecutable(const SChar* path);
    // Deletes a directory and everything in it, without following links out of it.
    bool RemoveTree(const SChar* directory);
    // What ScanTree finds in the files under one or more directories. Times are in the platform's
    // own unit: they compare only with each other.
    struct Tree
    {
        // Changes when a file is added, removed or modified.
        u64 Stamp = 0;
        // The most recently modified file, and when.
        u64 Newest = 0;
        SChar NewestPath[1024] = {};
    };
    // Adds the files under directory, at any depth, to tree. It leaves out the directory skip, when
    // given, directories whose names start with a dot, and what the build doesn't read: tests
    // directories, which hold .test files, fixtures and scripts that loopui test runs, .test
    // files anywhere, and Markdown. Both paths are full paths.
    void ScanTree(const SChar* directory, const SChar* skip, Tree* tree);
    // When a file was last modified, in ScanTree's unit; 0 when it does not exist.
    u64 ModifiedTime(const SChar* path);
    bool SetModifiedTime(const SChar* path, u64 time);
    // The time now, in ScanTree's unit.
    u64 FileTimeNow();
    // Up to the last maxBytes of a file another process may still be writing.
    bool ReadTail(const SChar* path, u32 maxBytes, SArena* arena, char** bytes, u32* length);
    // Up to maxBytes of a file from offset, and the file's current size.
    bool ReadAt(const SChar* path, u64 offset, u32 maxBytes, SArena* arena, char** bytes, u32* length, u64* size);
    // Appends bytes to a file in one write, creating it if needed, so lines from concurrent writers stay whole.
    bool AppendFile(const SChar* path, const char* bytes, u32 length);

    // What an address in a program is: the function it lies in, and that function's source file
    // and line when the program's debugging information says. Null and zero for what is unknown.
    struct Symbol
    {
        const SChar* Function = nullptr;
        const SChar* File = nullptr;
        u32 Line = 0;
    };
    // Names addresses that lie in one module, a program or library file that was loaded at base,
    // from the debugging information beside it. This process need not have loaded the module.
    void Symbolize(const SChar* module, u64 base, const u64* addresses, u32 count, SArena* arena, Symbol* symbols);

    // Opens a new terminal window running a command, for a person to watch. It outlives the caller.
    bool OpenTerminal(const SChar* const* arguments, u32 count);
    // Lets standard output take ANSI escapes; false when it is not a terminal.
    bool EnableColors();

    void Pause(u32 milliseconds);
}
