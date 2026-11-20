#pragma once
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"

struct SArena;

namespace FileSystem
{
    inline constexpr u32 MaxPathLength = 1024;

    bool ResolveAppDataDirectory(const SChar* appName, SChar* outPath, u32 capacity);
    bool JoinPath(const SChar* directory, const SChar* child, SChar* outPath, u32 capacity);

    bool MakeDirectory(const SChar* path);

    bool RemoveFile(const SChar* path);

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
