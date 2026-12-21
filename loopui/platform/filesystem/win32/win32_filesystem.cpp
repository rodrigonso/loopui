#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/core/types/arena.h"
#include <shlobj.h>
#include <wchar.h>

namespace
{
    u32 g_atomicTempCounter = 0;
}

SChar FileSystem::Internal::PathSeparator() { return u'\\'; }

u32 FileSystem::Internal::RootLength(const SChar* path, u32 length)
{
    auto slash = [](SChar c) { return c == '/' || c == '\\'; };
    auto componentEnd = [&](u32 start)
    {
        while (start < length && !slash(path[start])) ++start;
        return start;
    };
    if (length >= 3 && path[1] == ':' && slash(path[2])) return 3;
    if (!slash(path[0])) return 0;
    if (length < 2 || !slash(path[1])) return 1;

    // UNC roots include both the server and share. Device paths instead begin with
    // a volume (including its trailing separator), unless explicitly marked UNC.
    u32 server = 2;
    if (length >= 4 && (path[2] == '?' || path[2] == '.') && slash(path[3]))
    {
        const u32 volumeEnd = componentEnd(4);
        if (volumeEnd == length) return length;
        if (!SStr_EqualsCountedIgnoreCaseAscii(path + 4, volumeEnd - 4, S("UNC"), 3)) return volumeEnd + 1;
        server = volumeEnd + 1;
    }
    const u32 serverEnd = componentEnd(server);
    return serverEnd == length ? length : componentEnd(serverEnd + 1);
}

bool FileSystem::Internal::NativeMakeDirectory(const SChar* path)
{
    if (!path) return false;
    if (::CreateDirectoryW(ToWide(path), nullptr)) return true;
    if (::GetLastError() != ERROR_ALREADY_EXISTS) return false;
    const DWORD attributes = ::GetFileAttributesW(ToWide(path));
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool FileSystem::Internal::NativeRemoveFile(const SChar* path)
{
    if (!path) return false;
    if (::DeleteFileW(ToWide(path))) return true;
    DWORD error = ::GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool FileSystem::Internal::NativeRenameFile(const SChar* from, const SChar* to)
{
    if (!from || !to) return false;
    return ::MoveFileExW(ToWide(from), ToWide(to), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

bool FileSystem::Exists(const SChar* path)
{
    if (!path) return false;
    return ::GetFileAttributesW(ToWide(path)) != INVALID_FILE_ATTRIBUTES;
}

u64 FileSystem::GetSize(const SChar* path)
{
    if (!path) return 0;

    // Read from the directory entry rather than opening the file, so a file another process holds
    // open still reports its size.
    WIN32_FILE_ATTRIBUTE_DATA info = {};
    if (!::GetFileAttributesExW(ToWide(path), GetFileExInfoStandard, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    return ((u64)info.nFileSizeHigh << 32) | info.nFileSizeLow;
}

// Reads share the file every way, as macOS does, so a file another program has open, even for
// writing, can still be read.
FileSystem::File FileSystem::Internal::OpenForRead(const SChar* path, u64* size)
{
    constexpr DWORD c_readShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE file = ::CreateFileW(ToWide(path), GENERIC_READ, c_readShare, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    if (size)
    {
        LARGE_INTEGER length;
        if (!::GetFileSizeEx(file, &length) || length.QuadPart < 0)
        {
            ::CloseHandle(file);
            return {};
        }
        *size = (u64)length.QuadPart;
    }
    return { file };
}

i64 FileSystem::Internal::ReadChunk(File file, void* buffer, u32 capacity)
{
    DWORD count = 0;
    return ::ReadFile(file.Value, buffer, capacity, &count, nullptr) ? (i64)count : -1;
}

u32 FileSystem::Internal::WriteChunk(File file, const void* data, u32 size)
{
    DWORD written = 0;
    return ::WriteFile(file.Value, data, size, &written, nullptr) ? written : 0;
}

static bool WriteAndReplace(const SChar* path, const void* data, u64 size, u32 seq, wchar_t* tempPath, size_t capacity)
{
    if (swprintf_s(tempPath, capacity, L"%s.%lu.%u.tmp", ToWide(path), ::GetCurrentProcessId(), seq) < 0) return false;

    HANDLE file = ::CreateFileW(tempPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    const bool ok = FileSystem::Internal::WriteExact({ file }, data, size) && ::FlushFileBuffers(file);
    ::CloseHandle(file);

    if (ok && ::MoveFileExW(tempPath, ToWide(path), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    ::DeleteFileW(tempPath);
    return false;
}

bool FileSystem::Internal::NativeWriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    const u32 seq = SAtomicFetchAdd(&g_atomicTempCounter, 1);
    const size_t capacity = (size_t)SStr_Length(path) + 32;
    const SArenaTemp scratch = SArena_BeginScratch();
    auto* tempPath = SArena_PushArrayRaw<wchar_t>(scratch.Arena, capacity);
    const bool written = WriteAndReplace(path, data, size, seq, tempPath, capacity);
    SArena_EndScratch(scratch);
    return written;
}

FileSystem::File FileSystem::Internal::NativeCreateForWrite(const SChar* path)
{
    if (!path) return {};
    HANDLE file = ::CreateFileW(ToWide(path), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    return { file == INVALID_HANDLE_VALUE ? nullptr : file };
}

void FileSystem::Flush(File file)
{
    if (file.IsValid()) ::FlushFileBuffers((HANDLE)file.Value);
}

void FileSystem::Close(File* file)
{
    if (!file || !file->IsValid()) return;
    ::CloseHandle((HANDLE)file->Value);
    file->Value = nullptr;
}

const SChar* FileSystem::Internal::NativeGetDirectory(SArena* arena, Directory directory)
{
    if (!arena) return nullptr;
    const KNOWNFOLDERID* id = nullptr;
    switch (directory)
    {
    case Directory::Home: id = &FOLDERID_Profile; break;
    case Directory::Desktop: id = &FOLDERID_Desktop; break;
    case Directory::Documents: id = &FOLDERID_Documents; break;
    case Directory::Downloads: id = &FOLDERID_Downloads; break;
    case Directory::Pictures: id = &FOLDERID_Pictures; break;
    case Directory::Music: id = &FOLDERID_Music; break;
    case Directory::Videos: id = &FOLDERID_Videos; break;
    case Directory::Cache: id = &FOLDERID_LocalAppData; break;
    case Directory::AppData:
    case Directory::Temporary:
    {
        auto resolve = [directory](DWORD size, wchar_t* path)
        {
            return directory == Directory::AppData ? ::GetEnvironmentVariableW(L"APPDATA", path, size) : ::GetTempPathW(size, path);
        };
        const DWORD capacity = resolve(0, nullptr);
        if (!capacity) return nullptr;
        auto* path = SArena_PushArrayRaw<SChar>(arena, capacity);
        const DWORD length = resolve(capacity, ToWide(path));
        return length && length < capacity ? path : nullptr;
    }
    }
    PWSTR path = nullptr;
    const HRESULT hr = ::SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &path);
    const SChar* result = SUCCEEDED(hr) ? SArena_PushCopy(arena, (const SChar*)path, wcslen(path) + 1) : nullptr;
    ::CoTaskMemFree(path);
    return result;
}

bool FileSystem::Internal::CopyFileTo(const SChar* source, const SChar* destination)
{
    return source && destination && ::CopyFileW((LPCWSTR)source, (LPCWSTR)destination, FALSE) != FALSE;
}
