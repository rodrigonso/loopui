#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"

namespace
{
    SChar g_sandbox[FileSystem::MaxPathLength] = {};
    SLock g_observerLock = {};
    FileSystem::Internal::Observer g_observe = nullptr;
    void* g_observeUser = nullptr;

    bool Notify(bool done, FileSystem::Internal::Change change, const SChar* path, const SChar* to = nullptr)
    {
        if (!done) return false;
        SLockAcquire(&g_observerLock);
        if (g_observe) g_observe(g_observeUser, change, path, to);
        SLockRelease(&g_observerLock);
        return true;
    }

    const SChar* SandboxName(FileSystem::Directory directory)
    {
        using FileSystem::Directory;
        switch (directory)
        {
        case Directory::Home: return S("Home");
        case Directory::Desktop: return S("Desktop");
        case Directory::Documents: return S("Documents");
        case Directory::Downloads: return S("Downloads");
        case Directory::Pictures: return S("Pictures");
        case Directory::Music: return S("Music");
        case Directory::Videos: return S("Videos");
        case Directory::AppData: return S("AppData");
        case Directory::Cache: return S("Cache");
        case Directory::Temporary: return S("Temporary");
        }
        return nullptr;
    }
}

void FileSystem::Internal::SetSandbox(const SChar* root)
{
    g_sandbox[0] = 0;
    if (root) SStr_Copy(g_sandbox, MaxPathLength, root);
}

void FileSystem::Internal::SetObserver(Observer observe, void* user)
{
    SLockAcquire(&g_observerLock);
    if (observe || g_observeUser == user)
    {
        g_observe = observe;
        g_observeUser = observe ? user : nullptr;
    }
    SLockRelease(&g_observerLock);
}

const SChar* FileSystem::GetDirectory(SArena* arena, Directory directory)
{
    if (!g_sandbox[0]) return Internal::NativeGetDirectory(arena, directory);
    const SChar* path = arena ? JoinPath(arena, g_sandbox, SandboxName(directory)) : nullptr;
    return path && Internal::NativeMakeDirectory(g_sandbox) && Internal::NativeMakeDirectory(path) ? path : nullptr;
}

bool FileSystem::MakeDirectory(const SChar* path)
{
    const bool existed = Exists(path);
    const bool made = Internal::NativeMakeDirectory(path);
    return existed ? made : Notify(made, Internal::Change::Directory, path);
}

bool FileSystem::RemoveFile(const SChar* path)
{
    const bool existed = Exists(path);
    const bool removed = Internal::NativeRemoveFile(path);
    return existed ? Notify(removed, Internal::Change::Delete, path) : removed;
}

bool FileSystem::RenameFile(const SChar* from, const SChar* to)
{
    return Notify(Internal::NativeRenameFile(from, to), Internal::Change::Rename, from, to);
}

bool FileSystem::WriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    return Notify(Internal::NativeWriteEntireFileAtomic(path, data, size), Internal::Change::Write, path);
}

FileSystem::File FileSystem::CreateForWrite(const SChar* path)
{
    const File file = Internal::NativeCreateForWrite(path);
    Notify(file.IsValid(), Internal::Change::Write, path);
    return file;
}

bool FileSystem::Internal::IsSinglePathComponent(const SChar* name)
{
    if (!name || name[0] == u'\0') return false;
    if (SStr_Compare(name, S(".")) == 0 || SStr_Compare(name, S("..")) == 0) return false;
    for (const SChar* p = name; *p; ++p)
    {
        if (*p == u'/' || *p == u'\\' || *p == u':') return false;
    }
    return true;
}

bool FileSystem::ResolveAppDataDirectory(const SChar* appName, SChar* outPath, u32 capacity)
{
    if (!outPath || !capacity || !Internal::IsSinglePathComponent(appName)) return false;
    const SArenaTemp scratch = SArena_BeginScratch();
    const SChar* root = GetDirectory(scratch.Arena, Directory::AppData);
    const bool joined = JoinPath(root, appName, outPath, capacity);
    SArena_EndScratch(scratch);
    return joined && MakeDirectory(outPath);
}

bool FileSystem::JoinPath(const SChar* directory, const SChar* child, SChar* outPath, u32 capacity)
{
    if (!directory || !child || !outPath || capacity == 0) return false;

    u32 prefix = SStr_Length(directory);
    if (!prefix) { outPath[0] = 0; return false; }
    if (directory[prefix - 1] == u'/' || directory[prefix - 1] == u'\\') --prefix;
    while (*child == u'/' || *child == u'\\') ++child;
    const u32 length = SStr_Length(child);
    if (!length || (u64)prefix + 1 + length >= capacity)
    {
        outPath[0] = 0;
        return false;
    }
    SStr_CopyCounted(outPath, capacity, directory, prefix);
    outPath[prefix] = Internal::PathSeparator();
    SStr_CopyCounted(outPath + prefix + 1, capacity - prefix - 1, child, length);
    return true;
}

const SChar* FileSystem::JoinPath(SArena* arena, const SChar* directory, const SChar* child)
{
    if (!arena || !directory || !child) return nullptr;
    const u64 capacity = (u64)SStr_Length(directory) + SStr_Length(child) + 2;
    if (capacity > UINT32_MAX) return nullptr;
    auto* path = SArena_PushArrayRaw<SChar>(arena, capacity);
    return JoinPath(directory, child, path, (u32)capacity) ? path : nullptr;
}

const SChar* FileSystem::GetFileName(const SChar* path)
{
    if (!path) return nullptr;
    const SChar separator = Internal::PathSeparator();
    const SChar* name = path;
    for (const SChar* p = path; *p; ++p)
        if (*p == '/' || *p == separator) name = p + 1;
    return name;
}

const SChar* FileSystem::GetExtension(const SChar* path)
{
    const SChar* name = GetFileName(path);
    if (!name) return nullptr;
    const SChar* extension = nullptr;
    for (const SChar* p = name; *p; ++p)
        if (*p == '.' && p != name) extension = p[1] ? p + 1 : nullptr;
    return extension;
}

const SChar* FileSystem::GetParent(SArena* arena, const SChar* path)
{
    if (!arena || !path || !*path) return nullptr;
    const SChar separator = Internal::PathSeparator();
    auto split = [separator](SChar c) { return c == '/' || c == separator; };
    u32 length = SStr_Length(path);
    const u32 root = Internal::RootLength(path, length);
    while (length > root && split(path[length - 1])) --length;
    if (length == root) return nullptr;
    while (length > root && !split(path[length - 1])) --length;
    while (length > root && split(path[length - 1])) --length;
    if (!length) return nullptr;
    auto* parent = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
    SStr_CopyCounted(parent, length + 1, path, length);
    return parent;
}
