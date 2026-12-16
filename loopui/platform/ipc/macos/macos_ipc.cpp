#include "loopui/pch_platform.h"
#include "loopui/macos.h"
#include "loopui/platform/ipc/ipc_internal.h"
#include "loopui/core/time.h"
#include <sys/socket.h>
#include <libproc.h>
#include <stdlib.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>

namespace Ipc
{
    namespace
    {
        int g_server = -1;
        char g_path[104] = {};

        void* Handle(int fd) { return reinterpret_cast<void*>((intptr_t)fd + 1); }
        int Descriptor(void* handle) { return (int)(intptr_t)handle - 1; }
        Result Error(int error)
        {
            if (error == ENOENT || error == ECONNREFUSED) return Result::NotFound;
            if (error == EPIPE || error == ECONNRESET || error == ENOTCONN) return Result::Disconnected;
            return Result::Error;
        }
        Result Path(const SChar* endpoint, sockaddr_un* address, bool create)
        {
            const u32 length = SStr_Length(endpoint);
            if (!length || length > MaxEndpointLength) return Result::Error;
            char name[MaxEndpointLength + 1];
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = endpoint[i];
                if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-'
                        || c == u'_' || c == u'.'))
                    return Result::Error;
                name[i] = (char)c;
            }
            name[length] = 0;
            char directory[48] = {};
            snprintf(directory, sizeof(directory), "/tmp/loopui-%u", (unsigned)geteuid());
            if (create && mkdir(directory, 0700) && errno != EEXIST) return Result::Error;
            struct stat info = {};
            if (lstat(directory, &info)) return Error(errno);
            if (!S_ISDIR(info.st_mode) || info.st_uid != geteuid() || (info.st_mode & 077)) return Result::Error;
            address->sun_family = AF_UNIX;
            address->sun_len = sizeof(*address);
            const int written = snprintf(address->sun_path, sizeof(address->sun_path), "%s/%s.sock", directory, name);
            return written > 0 && (u32)written < sizeof(address->sun_path) ? Result::Success : Result::Error;
        }
        bool Configure(int fd)
        {
            const int one = 1;
            return fcntl(fd, F_SETFD, FD_CLOEXEC) != -1 && fcntl(fd, F_SETFL, O_NONBLOCK) != -1
                && setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) == 0;
        }
        Result Ready(int fd, short events, u32 timeoutMs)
        {
            const u64 deadline = Time::GetTickCountUs() / 1000 + timeoutMs;
            for (;;)
            {
                const u64 now = Time::GetTickCountUs() / 1000;
                pollfd descriptor = { fd, events, 0 };
                const int result = poll(&descriptor, 1, now < deadline ? (int)(deadline - now) : 0);
                if (result < 0 && errno == EINTR) continue;
                if (result < 0) return Result::Error;
                if (!result) return Result::Timeout;
                if (descriptor.revents & events) return Result::Success;
                return Result::Disconnected;
            }
        }
        bool SameUser(int fd)
        {
            uid_t user;
            gid_t group;
            return getpeereid(fd, &user, &group) == 0 && user == geteuid();
        }
        Result Wait(int fd, short events, u64 deadline)
        {
            const u64 now = Time::GetTickCountUs() / 1000;
            return Ready(fd, events, now < deadline ? (u32)(deadline - now) : 0);
        }

        Result ClearStaleSocket(const SChar* endpoint, const char* path)
        {
            struct stat info = {};
            if (lstat(path, &info)) return errno == ENOENT ? Result::Success : Result::Error;
            if (!S_ISSOCK(info.st_mode) || info.st_uid != geteuid()) return Result::AlreadyExists;

            // A crashed listener can leave its socket behind when the OS reuses its PID.
            Connection probe;
            const auto status = Connect(endpoint, &probe, 0);
            Close(&probe);
            if (status != Result::NotFound) return Result::AlreadyExists;

            struct stat current = {};
            if (lstat(path, &current)) return errno == ENOENT ? Result::Success : Result::Error;
            if (current.st_dev != info.st_dev || current.st_ino != info.st_ino) return Result::AlreadyExists;
            return !unlink(path) || errno == ENOENT ? Result::Success : Result::Error;
        }
    }

    Result Listen(const SChar* endpoint)
    {
        sockaddr_un address = {};
        const auto path = Path(endpoint, &address, true);
        if (path != Result::Success) return path;
        const auto cleared = ClearStaleSocket(endpoint, address.sun_path);
        if (cleared != Result::Success) return cleared;
        g_server = socket(AF_UNIX, SOCK_STREAM, 0);
        if (g_server < 0 || !Configure(g_server) || bind(g_server, reinterpret_cast<sockaddr*>(&address), sizeof(address)))
        {
            const bool exists = errno == EADDRINUSE;
            StopListening();
            return exists ? Result::AlreadyExists : Result::Error;
        }
        memcpy(g_path, address.sun_path, sizeof(g_path));
        if (listen(g_server, 16)) { StopListening(); return Result::Error; }
        return Result::Success;
    }

    void StopListening()
    {
        if (g_path[0]) unlink(g_path);
        if (g_server >= 0) close(g_server);
        g_server = -1;
        g_path[0] = 0;
    }

    Result Accept(Connection* connection, u32 timeoutMs)
    {
        if (g_server < 0) return Result::Error;
        const auto ready = Ready(g_server, POLLIN, timeoutMs);
        if (ready == Result::Timeout) return Result::Waiting;
        if (ready != Result::Success) return ready;
        const int fd = accept(g_server, nullptr, nullptr);
        if (fd < 0) return errno == EINTR || errno == EAGAIN ? Result::Waiting : Result::Error;
        if (!Configure(fd) || !SameUser(fd)) { close(fd); return Result::Waiting; }
        connection->Value = Handle(fd);
        return Result::Success;
    }

    Result Connect(const SChar* endpoint, Connection* connection, u32 timeoutMs)
    {
        sockaddr_un address = {};
        const auto path = Path(endpoint, &address, false);
        if (path != Result::Success) return path;
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return Result::Error;
        if (!Configure(fd)) { close(fd); return Result::Error; }
        if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)))
        {
            const int error = errno;
            if (error != EINPROGRESS) { close(fd); return Error(error); }
            const auto ready = Ready(fd, POLLOUT, timeoutMs);
            int failure = 0;
            socklen_t size = sizeof(failure);
            if (ready != Result::Success) { close(fd); return ready; }
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &failure, &size) || failure)
            { close(fd); return failure ? Error(failure) : Result::Error; }
        }
        if (!SameUser(fd)) { close(fd); return Result::Error; }
        connection->Value = Handle(fd);
        return Result::Success;
    }

    u64 PeerId(Connection connection)
    {
        pid_t pid = 0;
        socklen_t size = sizeof(pid);
        return getsockopt(Descriptor(connection.Value), SOL_LOCAL, LOCAL_PEERPID, &pid, &size) == 0 && pid > 0 ? (u64)pid : 0;
    }

    bool PeerExecutable(u64 pid, SChar* path, u32 capacity)
    {
        char name[PROC_PIDPATHINFO_MAXSIZE] = {};
        return proc_pidpath((int)pid, name, sizeof(name)) > 0 && MacOS::FromUtf8(name, path, capacity);
    }

    bool RandomBytes(u8* bytes, u32 count)
    {
        arc4random_buf(bytes, count);
        return true;
    }

    Result ReadSome(Connection connection, void* bytes, u32 capacity, u32* count, u32 timeoutMs)
    {
        const int fd = Descriptor(connection.Value);
        const u64 deadline = Time::GetTickCountUs() / 1000 + timeoutMs;
        *count = 0;
        for (;;)
        {
            const auto ready = Wait(fd, POLLIN, deadline);
            if (ready != Result::Success && ready != Result::Disconnected) return ready;
            const ssize_t received = recv(fd, bytes, capacity, 0);
            if (received < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
            if (received < 0) return Error(errno);
            if (!received) return Result::Disconnected;
            *count = (u32)received;
            return Result::Success;
        }
    }

    Result Write(Connection connection, const void* bytes, u32 length, u32 timeoutMs)
    {
        const int fd = Descriptor(connection.Value);
        const u64 deadline = Time::GetTickCountUs() / 1000 + timeoutMs;
        auto* cursor = static_cast<const byte*>(bytes);
        while (length)
        {
            const auto ready = Wait(fd, POLLOUT, deadline);
            if (ready != Result::Success) return ready;
            const ssize_t sent = send(fd, cursor, length, 0);
            if (sent < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
            if (sent < 0) return Error(errno);
            cursor += sent;
            length -= (u32)sent;
        }
        return Result::Success;
    }

    void Close(Connection* connection)
    {
        if (connection->Value) close(Descriptor(connection->Value));
        connection->Value = nullptr;
    }

    bool OpenMappedFile(const SChar* path, u64 size, bool create, bool writable, MappedFile* out)
    {
        *out = {};
        if (!path || !path[0] || !size) return false;
        char name[PATH_MAX];
        if (!MacOS::ToUtf8(path, name, sizeof(name))) return false;
        const int flags = (writable ? O_RDWR : O_RDONLY) | (create ? O_CREAT : 0) | O_CLOEXEC;
        const int fd = open(name, flags, 0600);
        if (fd < 0) return false;
        struct stat info = {};
        if (fstat(fd, &info) != 0 || (!create && (u64)info.st_size < size))
        {
            close(fd);
            return false;
        }
        if (create && (u64)info.st_size < size && ftruncate(fd, (off_t)size) != 0)
        {
            close(fd);
            return false;
        }
        void* view = mmap(nullptr, (size_t)size, writable ? (PROT_READ | PROT_WRITE) : PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        if (view == MAP_FAILED) return false;
        out->View = view;
        out->Size = size;
        return true;
    }

    void CloseMappedFile(MappedFile* file)
    {
        if (!file) return;
        if (file->View && file->Size) munmap(file->View, (size_t)file->Size);
        *file = {};
    }
}
