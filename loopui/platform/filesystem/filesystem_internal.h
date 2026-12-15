#pragma once
#include "loopui/platform/filesystem/filesystem.h"

namespace FileSystem::Internal
{
    enum class Change : u8 { Directory, Write, Delete, Rename };
    using Observer = void (*)(void* user, Change change, const SChar* path, const SChar* to);

    // Every user directory GetDirectory returns lies under root, made as it is first asked for. Null restores the real ones.
    void SetSandbox(const SChar* root);
    // Any thread. Called for each change the app makes through FileSystem. A null observe stops user observing.
    void SetObserver(Observer observe, void* user);

    const SChar* NativeGetDirectory(SArena* arena, Directory directory);
    bool NativeMakeDirectory(const SChar* path);
    bool NativeRemoveFile(const SChar* path);
    bool NativeRenameFile(const SChar* from, const SChar* to);
    bool NativeWriteEntireFileAtomic(const SChar* path, const void* data, u64 size);
    File NativeCreateForWrite(const SChar* path);

    SChar PathSeparator();
    u32 RootLength(const SChar* path, u32 length);
    bool IsSinglePathComponent(const SChar* name);
    bool CopyFileTo(const SChar* source, const SChar* destination);
}
