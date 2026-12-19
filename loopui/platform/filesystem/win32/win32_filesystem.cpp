#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/core/types/arena.h"
#include <shlobj.h>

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
constexpr DWORD c_readShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

u64 FileSystem::ReadInto(const SChar* path, void* buffer, u64 capacity)
{
    if (!path || !buffer || capacity == 0) return 0;

    HANDLE file = ::CreateFileW(ToWide(path), GENERIC_READ, c_readShare, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 0;

    DWORD toRead = capacity > 0xFFFFFFFFull ? 0xFFFFFFFFul : (DWORD)capacity;
    DWORD bytesRead = 0;
    BOOL ok = ::ReadFile(file, buffer, toRead, &bytesRead, nullptr);
    ::CloseHandle(file);

    return ok ? (u64)bytesRead : 0;
}

bool FileSystem::ReadEntireFile(const SChar* path, SArena* arena, byte** outData, u64* outSize, u64 maxBytes)
{
    if (outData) *outData = nullptr;
    if (outSize) *outSize = 0;
    if (!path || !arena || !outData || !outSize) return false;

    HANDLE file = ::CreateFileW(ToWide(path), GENERIC_READ, c_readShare, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fileSize;
    if (!::GetFileSizeEx(file, &fileSize) || (u64)fileSize.QuadPart > maxBytes || (u64)fileSize.QuadPart > UINT32_MAX)
    {
        ::CloseHandle(file);
        return false;
    }

    u32 byteSize = (u32)fileSize.QuadPart;
    byte* buffer = (byte*)SArena_AllocRaw(arena, (u64)byteSize + 2, 8);

    DWORD bytesRead = 0;
    BOOL ok = ::ReadFile(file, buffer, byteSize, &bytesRead, nullptr);
    ::CloseHandle(file);
    if (!ok) return false;

    buffer[bytesRead] = 0;
    buffer[bytesRead + 1] = 0;

    *outData = buffer;
    *outSize = bytesRead;
    return true;
}

static bool WriteAndReplace(const SChar* path, const void* data, u64 size, u32 seq, wchar_t* tempPath, size_t capacity)
{
    if (swprintf_s(tempPath, capacity, L"%s.%lu.%u.tmp", ToWide(path), ::GetCurrentProcessId(), seq) < 0) return false;

    HANDLE file = ::CreateFileW(tempPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    const byte* cursor = (const byte*)data;
    u64 remaining = size;
    BOOL ok = TRUE;
    while (ok && remaining > 0)
    {
        const DWORD chunk = remaining > 0x7FFFFFFFu ? 0x7FFFFFFFu : (DWORD)remaining;
        DWORD written = 0;
        ok = ::WriteFile(file, cursor, chunk, &written, nullptr) && written == chunk;
        cursor += written;
        remaining -= written;
    }
    if (ok) ok = ::FlushFileBuffers(file);
    ::CloseHandle(file);

    if (!ok)
    {
        ::DeleteFileW(tempPath);
        return false;
    }

    if (::MoveFileExW(tempPath, ToWide(path), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        return true;
    }

    ::DeleteFileW(tempPath);
    return false;
}

bool FileSystem::Internal::NativeWriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    if (!path || (size > 0 && !data)) return false;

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
    File result = {};
    if (!path) return result;

    HANDLE file = ::CreateFileW(ToWide(path), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return result;

    result.Value = (void*)file;
    return result;
}

bool FileSystem::Write(File file, const void* data, u32 size)
{
    if (!file.IsValid() || !data || size == 0) return false;
    DWORD written = 0;
    return ::WriteFile((HANDLE)file.Value, data, size, &written, nullptr) && written == size;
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
