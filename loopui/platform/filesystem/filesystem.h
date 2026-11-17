#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace FileSystem
{
    // Sized for the longest path any supported platform will hand back, not for one of them:
    // macOS PATH_MAX is 1024, where Windows MAX_PATH is 260.
    //
    // Callers put this on the stack, so it is a budget rather than a limit the OS enforces —
    // a longer path fails the call instead of overflowing. Linux would want 4096.
    inline constexpr u32 MaxPathLength = 1024;

    bool ResolveAppDataDirectory(const SChar* appName, SChar* outPath, u32 capacity);
    bool JoinPath(const SChar* directory, const SChar* child, SChar* outPath, u32 capacity);

    // Succeeds if the directory already exists.
    //
    // Named MakeDirectory/RemoveFile rather than the obvious CreateDirectory/DeleteFile because
    // windows.h defines both of those as macros, which would rewrite these declarations in any
    // translation unit that includes it and quietly break the link.
    bool MakeDirectory(const SChar* path);

    // Succeeds if the file was already gone.
    bool RemoveFile(const SChar* path);

    // Replaces `to` if it exists. Fails if `from` does not exist or cannot be moved (on Windows,
    // for example, while another process holds it open without delete sharing).
    bool RenameFile(const SChar* from, const SChar* to);

    bool Exists(const SChar* path);
    u64 GetSize(const SChar* path);
    u64 ReadInto(const SChar* path, void* buffer, u64 capacity);
    bool ReadEntireFile(const SChar* path, SArena* arena, byte** outData, u64* outSize, u64 maxBytes);
    bool WriteEntireFileAtomic(const SChar* path, const void* data, u64 size);

    struct File
    {
        void* Value = nullptr;
        bool IsValid() const { return Value != nullptr; }
    };

    File CreateForWrite(const SChar* path);
    bool Write(File file, const void* data, u32 size);
    void Flush(File file);
    void Close(File* file);
}
