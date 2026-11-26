#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/core/types/arena.h"

namespace
{
    bool IsSinglePathComponent(const SChar* name)
    {
        if (!name || name[0] == u'\0') return false;
        if (SStr_Compare(name, S(".")) == 0 || SStr_Compare(name, S("..")) == 0) return false;
        for (const SChar* p = name; *p; ++p)
        {
            if (*p == u'/' || *p == u'\\' || *p == u':') return false;
        }
        return true;
    }

    u32 g_atomicTempCounter = 0;
}

bool FileSystem::ResolveAppDataDirectory(const SChar* appName, SChar* outPath, u32 capacity)
{
    if (!IsSinglePathComponent(appName) || !outPath || capacity == 0) return false;

    wchar_t appDataPath[FileSystem::MaxPathLength];
    DWORD len = ::GetEnvironmentVariableW(L"APPDATA", appDataPath, FileSystem::MaxPathLength);
    if (len == 0 || len >= FileSystem::MaxPathLength) return false;

    if (swprintf_s(ToWide(outPath), capacity, L"%s\\%s", appDataPath, ToWide(appName)) < 0) return false;

    return MakeDirectory(outPath);
}

bool FileSystem::MakeDirectory(const SChar* path)
{
    if (!path) return false;
    if (::CreateDirectoryW(ToWide(path), nullptr)) return true;
    return ::GetLastError() == ERROR_ALREADY_EXISTS;
}

bool FileSystem::RemoveFile(const SChar* path)
{
    if (!path) return false;
    if (::DeleteFileW(ToWide(path))) return true;
    DWORD error = ::GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool FileSystem::RenameFile(const SChar* from, const SChar* to)
{
    if (!from || !to) return false;
    return ::MoveFileExW(ToWide(from), ToWide(to), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

bool FileSystem::JoinPath(const SChar* directory, const SChar* child, SChar* outPath, u32 capacity)
{
    if (!directory || !child || !outPath || capacity == 0) return false;

    u32 directoryLength = SStr_Length(directory);
    bool hasTrailingSeparator = directoryLength > 0 && (directory[directoryLength - 1] == u'\\' || directory[directoryLength - 1] == u'/');

    u32 childOffset = 0;
    while (child[childOffset] == u'\\' || child[childOffset] == u'/')
    {
        childOffset++;
    }
    u32 childLength = SStr_Length(child + childOffset);

    u64 requiredLength = (u64)directoryLength + (hasTrailingSeparator ? 0 : 1) + childLength;
    if (directoryLength == 0 || childLength == 0 || requiredLength >= capacity)
    {
        outPath[0] = 0;
        return false;
    }

    SStr_CopyCounted(outPath, capacity, directory, directoryLength);
    u32 childDestination = directoryLength;
    if (hasTrailingSeparator)
    {
        outPath[directoryLength - 1] = u'\\';
    }
    else
    {
        outPath[childDestination++] = u'\\';
    }
    SStr_CopyCounted(outPath + childDestination, capacity - childDestination, child + childOffset, childLength);
    return true;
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
    byte* buffer = (byte*)SArena_Alloc(arena, (u64)byteSize + 2, 8);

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

bool FileSystem::WriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    if (!path || (size > 0 && !data)) return false;

    const u32 seq = SAtomicFetchAdd(&g_atomicTempCounter, 1);
    wchar_t tempPath[FileSystem::MaxPathLength + 32];
    if (swprintf_s(tempPath, L"%s.%lu.%u.tmp", ToWide(path), ::GetCurrentProcessId(), seq) < 0) return false;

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

FileSystem::File FileSystem::CreateForWrite(const SChar* path)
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
