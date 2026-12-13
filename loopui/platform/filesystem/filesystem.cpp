#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"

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
