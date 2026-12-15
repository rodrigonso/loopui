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
    constexpr size_t c_maxIOSize = INT_MAX;

    struct NativePath
    {
        char Bytes[PATH_MAX] = {};
    };

    bool ToNativePath(const SChar* path, NativePath* outPath)
    {
        if (!path || !*path || !outPath) return false;

        u32 sourceLength = SStr_Length(path);
        u32 required = SStr_ToUtf8(path, sourceLength, nullptr, 0);
        if (required == 0 || required >= sizeof(outPath->Bytes)) return false;
        if (SStr_ToUtf8(path, sourceLength, outPath->Bytes, required) != required) return false;

        outPath->Bytes[required] = '\0';
        return true;
    }

    bool ReadExact(int fd, void* buffer, u64 size)
    {
        byte* destination = (byte*)buffer;
        u64 total = 0;
        while (total < size)
        {
            size_t remaining = (size - total) > c_maxIOSize ? c_maxIOSize : (size_t)(size - total);
            ssize_t readCount = ::read(fd, destination + total, remaining);
            if (readCount > 0)
            {
                total += (u64)readCount;
                continue;
            }
            if (readCount < 0 && errno == EINTR) continue;
            return false;
        }
        return true;
    }

    bool WriteExact(int fd, const void* data, u64 size)
    {
        const byte* source = (const byte*)data;
        u64 total = 0;
        while (total < size)
        {
            size_t remaining = (size - total) > c_maxIOSize ? c_maxIOSize : (size_t)(size - total);
            ssize_t writeCount = ::write(fd, source + total, remaining);
            if (writeCount > 0)
            {
                total += (u64)writeCount;
                continue;
            }
            if (writeCount < 0 && errno == EINTR) continue;
            return false;
        }
        return true;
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

bool FileSystem::MakeDirectory(const SChar* path)
{
    if (!path) return false;

    @autoreleasepool
    {
        NSString* native = MacOS::String(path);
        if (!native) return false;

        NSError* error = nil;
        return [[NSFileManager defaultManager] createDirectoryAtPath:native withIntermediateDirectories:YES attributes:nil error:&error]
               == YES;
    }
}

bool FileSystem::RemoveFile(const SChar* path)
{
    if (!path) return false;

    @autoreleasepool
    {
        NSString* native = MacOS::String(path);
        if (!native) return false;

        NSFileManager* manager = [NSFileManager defaultManager];
        if (![manager fileExistsAtPath:native]) return true;

        NSError* error = nil;
        return [manager removeItemAtPath:native error:&error] == YES;
    }
}

bool FileSystem::RenameFile(const SChar* from, const SChar* to)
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

u64 FileSystem::ReadInto(const SChar* path, void* buffer, u64 capacity)
{
    if (!buffer || capacity == 0) return 0;

    NativePath native = {};
    if (!ToNativePath(path, &native)) return 0;

    int fd = ::open(native.Bytes, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;

    byte* destination = (byte*)buffer;
    u64 total = 0;
    bool failed = false;
    while (total < capacity)
    {
        size_t remaining = (capacity - total) > c_maxIOSize ? c_maxIOSize : (size_t)(capacity - total);
        ssize_t readCount = ::read(fd, destination + total, remaining);
        if (readCount > 0)
        {
            total += (u64)readCount;
            continue;
        }
        if (readCount == 0) break;
        if (errno == EINTR) continue;
        failed = true;
        break;
    }

    ::close(fd);
    return failed ? 0 : total;
}

bool FileSystem::ReadEntireFile(const SChar* path, SArena* arena, byte** outData, u64* outSize, u64 maxBytes)
{
    if (outData) *outData = nullptr;
    if (outSize) *outSize = 0;
    if (!path || !arena || !outData || !outSize) return false;

    NativePath native = {};
    if (!ToNativePath(path, &native)) return false;

    int fd = ::open(native.Bytes, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;

    struct stat info = {};
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 || (u64)info.st_size > maxBytes
        || (u64)info.st_size > SIZE_MAX - 2)
    {
        ::close(fd);
        return false;
    }

    u64 size = (u64)info.st_size;
    byte* data = (byte*)SArena_AllocRaw(arena, (size_t)size + 2, 8);
    bool read = ReadExact(fd, data, size);
    ::close(fd);
    if (!read) return false;

    data[size] = 0;
    data[size + 1] = 0;
    *outData = data;
    *outSize = size;
    return true;
}

bool FileSystem::WriteEntireFileAtomic(const SChar* path, const void* data, u64 size)
{
    if (!path || (size > 0 && !data)) return false;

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
    if (ok) ok = WriteExact(fd, data, size);
    if (ok) ok = FullSyncFile(fd);
    if (::close(fd) != 0) ok = false;

    if (!ok)
    {
        ::unlink(temporary);
        ::close(directoryFd);
        return false;
    }

    if (::rename(temporary, native.Bytes) != 0)
    {
        ::unlink(temporary);
        ::close(directoryFd);
        return false;
    }

    bool directorySynced = SyncFile(directoryFd);
    if (::close(directoryFd) != 0) directorySynced = false;
    return directorySynced;
}

FileSystem::File FileSystem::CreateForWrite(const SChar* path)
{
    NativePath native = {};
    if (!ToNativePath(path, &native)) return {};

    int fd = ::open(native.Bytes, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    return EncodeFile(fd);
}

bool FileSystem::Write(File file, const void* data, u32 size)
{
    int fd = DecodeFile(file);
    if (fd < 0 || (size > 0 && !data)) return false;
    return WriteExact(fd, data, size);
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

const SChar* FileSystem::GetDirectory(SArena* arena, Directory directory)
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
        const ssize_t count = ::read(input, buffer, sizeof(buffer));
        if (count == 0) break;
        if (count < 0 && errno == EINTR) continue;
        if (count < 0 || !WriteExact(output, buffer, (u64)count))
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
