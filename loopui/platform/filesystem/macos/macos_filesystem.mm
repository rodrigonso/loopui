#include "loopui/pch_platform.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/core/types/arena.h"

#include "loopui/macos.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
    static_assert(sizeof(uintptr_t) >= sizeof(int));

    struct NativePath
    {
        char Bytes[PATH_MAX] = {};
    };

    bool ToNativePath(const SChar* path, NativePath* outPath)
    {
        return path && *path && outPath && MacOS::ToUtf8(path, outPath->Bytes, sizeof(outPath->Bytes));
    }

    bool SyncFile(int fd)
    {
        int result = 0;
        do
        {
            result = ::fsync(fd);
        } while (result != 0 && errno == EINTR);
        return result == 0;
    }

    bool FullSyncFile(int fd)
    {
        int result = 0;
        do
        {
            result = ::fcntl(fd, F_FULLFSYNC);
        } while (result != 0 && errno == EINTR);
        if (result == 0) return true;

        int fullSyncError = errno;
        bool unsupported = fullSyncError == EINVAL || fullSyncError == ENOTSUP || fullSyncError == EOPNOTSUPP || fullSyncError == ENOTTY;
        return unsupported && SyncFile(fd);
    }

    int DecodeFile(FileSystem::File file)
    {
        uintptr_t encoded = reinterpret_cast<uintptr_t>(file.Value);
        if (encoded == 0 || encoded - 1 > INT_MAX) return -1;
        return (int)(encoded - 1);
    }

    FileSystem::File EncodeFile(int fd)
    {
        FileSystem::File result = {};
        if (fd >= 0)
        {
            result.Value = reinterpret_cast<void*>((uintptr_t)(u32)fd + 1);
        }
        return result;
    }
}

SChar FileSystem::Internal::PathSeparator() { return u'/'; }

u32 FileSystem::Internal::RootLength(const SChar* path, u32) { return path[0] == '/' ? 1 : 0; }

bool FileSystem::Internal::NativeMakeDirectory(const SChar* path)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return false;
    if (::mkdir(native.Bytes, 0777) == 0) return true;
    if (errno != EEXIST) return false;
    struct stat info = {};
    return ::stat(native.Bytes, &info) == 0 && S_ISDIR(info.st_mode);
}

bool FileSystem::Internal::NativeRemoveFile(const SChar* path)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return false;
    return ::unlink(native.Bytes) == 0 || errno == ENOENT;
}

bool FileSystem::Internal::NativeRenameFile(const SChar* from, const SChar* to)
{
    NativePath nativeFrom = {};
    NativePath nativeTo = {};
    if (!ToNativePath(from, &nativeFrom) || !ToNativePath(to, &nativeTo)) return false;
    return ::rename(nativeFrom.Bytes, nativeTo.Bytes) == 0;
}

bool FileSystem::Exists(const SChar* path)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return false;

    struct stat info = {};
    return ::stat(native.Bytes, &info) == 0;
}

u64 FileSystem::GetSize(const SChar* path)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return 0;

    struct stat info = {};
    if (::stat(native.Bytes, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0) return 0;
    return (u64)info.st_size;
}

FileSystem::File FileSystem::Internal::OpenForRead(const SChar* path, u64* size)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return {};
    const int fd = ::open(native.Bytes, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    if (size)
    {
        struct stat info = {};
        if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0)
        {
            ::close(fd);
            return {};
        }
        *size = (u64)info.st_size;
    }
    return EncodeFile(fd);
}

i64 FileSystem::Internal::ReadChunk(File file, void* buffer, u32 capacity)
{
    ssize_t count;
    do { count = ::read(DecodeFile(file), buffer, capacity); } while (count < 0 && errno == EINTR);
    return count;
}

u32 FileSystem::Internal::WriteChunk(File file, const void* data, u32 size)
{
    ssize_t count;
    do { count = ::write(DecodeFile(file), data, size); } while (count < 0 && errno == EINTR);
    return count > 0 ? (u32)count : 0;
}

bool FileSystem::Internal::NativeWriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return false;

    const char* separator = ::strrchr(native.Bytes, '/');
    const char* fileName = separator ? separator + 1 : native.Bytes;
    if (!*fileName) return false;

    char directory[PATH_MAX] = {};
    if (separator)
    {
        size_t directoryLength = (size_t)(separator - native.Bytes);
        if (directoryLength == 0)
        {
            directory[0] = '/';
            directory[1] = '\0';
        }
        else
        {
            if (directoryLength >= sizeof(directory)) return false;
            ::memcpy(directory, native.Bytes, directoryLength);
            directory[directoryLength] = '\0';
        }
    }
    else
    {
        directory[0] = '.';
        directory[1] = '\0';
    }

    char temporary[PATH_MAX] = {};
    int formatted = ::snprintf(temporary, sizeof(temporary), "%s/.%s.loopui.XXXXXX", directory, fileName);
    if (formatted <= 0 || (size_t)formatted >= sizeof(temporary)) return false;

    int directoryFd = ::open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directoryFd < 0) return false;

    int fd = ::mkstemp(temporary);
    if (fd < 0)
    {
        ::close(directoryFd);
        return false;
    }

    bool ok = ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0;
    if (ok) ok = WriteExact(EncodeFile(fd), data, size);
    if (ok) ok = FullSyncFile(fd);
    if (::close(fd) != 0) ok = false;

    if (!ok || ::rename(temporary, native.Bytes) != 0)
    {
        ::unlink(temporary);
        ::close(directoryFd);
        return false;
    }

    bool directorySynced = SyncFile(directoryFd);
    if (::close(directoryFd) != 0) directorySynced = false;
    return directorySynced;
}

FileSystem::File FileSystem::Internal::NativeCreateForWrite(const SChar* path)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return {};

    return EncodeFile(::open(native.Bytes, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666));
}

void FileSystem::Flush(File file)
{
    int fd = DecodeFile(file);
    if (fd >= 0) SyncFile(fd);
}

void FileSystem::Close(File* file)
{
    if (!file) return;

    int fd = DecodeFile(*file);
    if (fd >= 0) ::close(fd);
    file->Value = nullptr;
}

const SChar* FileSystem::Internal::NativeGetDirectory(SArena* arena, Directory directory)
{
    if (!arena) return nullptr;
    @autoreleasepool
    {
        NSFileManager* manager = NSFileManager.defaultManager;
        NSSearchPathDirectory key = NSDocumentDirectory;
        NSURL* url = nil;
        switch (directory)
        {
        case Directory::Home: url = manager.homeDirectoryForCurrentUser; break;
        case Directory::Desktop: key = NSDesktopDirectory; break;
        case Directory::Documents: key = NSDocumentDirectory; break;
        case Directory::Downloads: key = NSDownloadsDirectory; break;
        case Directory::Pictures: key = NSPicturesDirectory; break;
        case Directory::Music: key = NSMusicDirectory; break;
        case Directory::Videos: key = NSMoviesDirectory; break;
        case Directory::AppData: key = NSApplicationSupportDirectory; break;
        case Directory::Cache: key = NSCachesDirectory; break;
        case Directory::Temporary: url = manager.temporaryDirectory; break;
        }
        if (!url) url = [manager URLsForDirectory:key inDomains:NSUserDomainMask].firstObject;
        return MacOS::CopyString(arena, url.path);
    }
}

bool FileSystem::Internal::CopyFileTo(const SChar* source, const SChar* destination)
{
    NativePath from, to;
    if (!ToNativePath(source, &from) || !ToNativePath(destination, &to)) return false;
    const int input = ::open(from.Bytes, O_RDONLY | O_CLOEXEC);
    if (input < 0) return false;
    const int output = ::open(to.Bytes, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
    if (output < 0)
    {
        ::close(input);
        return false;
    }
    byte buffer[65536];
    bool ok = true;
    for (;;)
    {
        const i64 count = ReadChunk(EncodeFile(input), buffer, sizeof(buffer));
        if (count == 0) break;
        if (count < 0 || !WriteExact(EncodeFile(output), buffer, (u64)count))
        {
            ok = false;
            break;
        }
    }
    ::close(input);
    ::close(output);
    if (!ok) ::unlink(to.Bytes);
    return ok;
}
