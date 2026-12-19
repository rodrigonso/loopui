#pragma once
#include "loopui/platform/filesystem/filesystem.h"

namespace FileSystem::Internal
{
    enum class Change : u8 { Write, Delete, Rename };
    using Observer = void (*)(void* user, Change change, const SChar* path, const SChar* to);

    struct Hooks
    {
        const SChar* (*Resolve)(void* user, SArena* arena, Directory directory) = nullptr;
        Observer Observe = nullptr;
        void* User = nullptr;
    };
    void Bind(const Hooks& hooks);

    const SChar* NativeGetDirectory(SArena* arena, Directory directory);
    bool NativeMakeDirectory(const SChar* path);
    bool NativeRemoveFile(const SChar* path);
    bool NativeRenameFile(const SChar* from, const SChar* to);
    File OpenForRead(const SChar* path, u64* size);
    i64 ReadChunk(File file, void* buffer, u32 capacity);
    u32 WriteChunk(File file, const void* data, u32 size);
    bool WriteExact(File file, const void* data, u64 size);
    bool NativeWriteEntireFileAtomic(const SChar* path, const void* data, u64 size);
    File NativeCreateForWrite(const SChar* path);

    SChar PathSeparator();
    u32 RootLength(const SChar* path, u32 length);
    bool IsSinglePathComponent(const SChar* name);
    bool CopyFileTo(const SChar* source, const SChar* destination);
}
