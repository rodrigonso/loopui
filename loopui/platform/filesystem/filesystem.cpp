#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"

namespace
{
    SLock g_lock = {};
    FileSystem::Internal::Hooks g_hooks = {};

    constexpr u32 c_readChunkBytes = 8 << 20;

    u64 ReadAvailable(FileSystem::File file, byte* buffer, u64 capacity)
    {
        u64 total = 0;
        while (total < capacity)
        {
            const u64 remaining = capacity - total;
            const u32 chunk = remaining > c_readChunkBytes ? c_readChunkBytes : (u32)remaining;
            const i64 count = FileSystem::Internal::ReadChunk(file, buffer + total, chunk);
            if (count < 0) return 0;
            if (count == 0) break;
            total += (u64)count;
        }
        return total;
    }

    bool Notify(bool done, FileSystem::Internal::Change change, const SChar* path, const SChar* to = nullptr)
    {
        if (!done) return false;
        SLockAcquire(&g_lock);
        if (g_hooks.Observe) g_hooks.Observe(g_hooks.User, change, path, to);
        SLockRelease(&g_lock);
        return true;
    }
}

void FileSystem::Internal::Bind(const Hooks& hooks)
{
    SLockAcquire(&g_lock);
    g_hooks = hooks;
    SLockRelease(&g_lock);
}

const SChar* FileSystem::GetDirectory(SArena* arena, Directory directory)
{
    if (!arena) return nullptr;
    SLockAcquire(&g_lock);
    const bool redirected = g_hooks.Resolve != nullptr;
    const SChar* path = redirected ? g_hooks.Resolve(g_hooks.User, arena, directory) : nullptr;
    SLockRelease(&g_lock);
    return redirected ? path : Internal::NativeGetDirectory(arena, directory);
}

bool FileSystem::MakeDirectory(const SChar* path) { return Internal::NativeMakeDirectory(path); }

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

u64 FileSystem::ReadInto(const SChar* path, void* buffer, u64 capacity)
{
    if (!path || !buffer || !capacity) return 0;
    File file = Internal::OpenForRead(path, nullptr);
    if (!file.IsValid()) return 0;
    const u64 count = ReadAvailable(file, (byte*)buffer, capacity);
    Close(&file);
    return count;
}

bool FileSystem::ReadEntireFile(const SChar* path, SArena* arena, byte** outData, u64* outSize, u64 maxBytes)
{
    if (outData) *outData = nullptr;
    if (outSize) *outSize = 0;
    if (!path || !arena || !outData || !outSize) return false;

    u64 size = 0;
    File file = Internal::OpenForRead(path, &size);
    if (!file.IsValid()) return false;
    const size_t padding = (8 - arena->Used % 8) % 8;
    const size_t available = arena->Reserved - arena->Used;
    if (size > maxBytes || size > available || padding + 2 > available - size)
    {
        Close(&file);
        return false;
    }

    const size_t bytes = padding + size + 2;
    auto* data = SArena_BeginWrite(arena, bytes).Data + padding;
    const u64 count = ReadAvailable(file, data, size);
    Close(&file);
    if (count != size)
    {
        SArena_EndWrite(arena, 0);
        return false;
    }
    data[size] = data[size + 1] = 0;
    SArena_EndWrite(arena, bytes);
    *outData = data;
    *outSize = size;
    return true;
}

bool FileSystem::Internal::WriteExact(File file, const void* data, u64 size)
{
    const auto* cursor = (const byte*)data;
    while (size)
    {
        const u32 chunk = size > INT32_MAX ? INT32_MAX : (u32)size;
        const u32 written = WriteChunk(file, cursor, chunk);
        if (!written) return false;
        cursor += written;
        size -= written;
    }
    return true;
}

bool FileSystem::Write(File file, const void* data, u32 size)
{
    return file.IsValid() && (data || !size) && Internal::WriteExact(file, data, size);
}

bool FileSystem::WriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    if (!path || (size && !data)) return false;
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
