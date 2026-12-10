#include "loopui/pch_platform.h"
#include "harness/platform.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/time.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <CommonCrypto/CommonDigest.h>
#include <dirent.h>
#include <dlfcn.h>
#include <spawn.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include <signal.h>
#include <time.h>

extern char** environ;

namespace Harness::Platform
{
    namespace
    {
        int g_server = -1;
        char g_path[104] = {};

        bool WriteAll(int descriptor, const char* bytes, u32 length)
        {
            signal(SIGPIPE, SIG_IGN);
            while (length)
            {
                const ssize_t written = write(descriptor, bytes, length);
                if (written < 0 && errno == EINTR) continue;
                if (written <= 0) return false;
                bytes += written;
                length -= (u32)written;
            }
            return true;
        }

        void* Handle(int fd) { return reinterpret_cast<void*>((intptr_t)fd + 1); }
        int Descriptor(void* handle) { return (int)(intptr_t)handle - 1; }
        Result Error(int error)
        {
            if (error == ENOENT || error == ECONNREFUSED) return Result::NotFound;
            if (error == EPIPE || error == ECONNRESET || error == ENOTCONN) return Result::Disconnected;
            return Result::Error;
        }

        bool Utf8(const SChar* text, char* out, u32 capacity)
        {
            const u32 units = SStr_Length(text);
            const u32 bytes = SStr_ToUtf8(text, units, nullptr, 0);
            if (bytes >= capacity) return false;
            SStr_ToUtf8(text, units, out, bytes);
            out[bytes] = 0;
            return true;
        }
        bool FromUtf8(const char* text, SChar* out, u32 capacity)
        {
            const u32 length = (u32)strlen(text);
            const u32 units = SStr_FromUtf8(text, length, nullptr, 0);
            if (units >= capacity) return false;
            SStr_FromUtf8(text, length, out, units);
            out[units] = 0;
            return true;
        }

        u64 Nanoseconds(timespec time) { return (u64)time.tv_sec * 1000000000ull + (u64)time.tv_nsec; }

        bool EndsWith(const char* name, const char* suffix)
        {
            const size_t length = strlen(name);
            const size_t suffixLength = strlen(suffix);
            return length >= suffixLength && !strcasecmp(name + length - suffixLength, suffix);
        }

        template <typename Visit> bool ForEachEntry(const char* directory, Visit&& visit)
        {
            DIR* listing = opendir(directory);
            if (!listing) return false;
            while (dirent* entry = readdir(listing))
            {
                char path[PATH_MAX];
                struct stat info = {};
                if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")
                    || snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name) >= (int)sizeof(path) || lstat(path, &info))
                    continue;
                visit(path, entry->d_name, info);
            }
            closedir(listing);
            return true;
        }

        void RecordTreeFile(const char* path, u64 modified, u64 size, Tree* tree)
        {
            tree->Stamp += (modified ^ (size << 20)) * 0x9E3779B97F4A7C15ull + 1;
            if (modified > tree->Newest && FromUtf8(path, tree->NewestPath, sizeof(tree->NewestPath) / sizeof(SChar)))
                tree->Newest = modified;
        }

        void AddToTree(const char* directory, const char* skip, bool (*accept)(const SChar* name), Tree* tree)
        {
            ForEachEntry(directory, [&](const char* path, const char* name, const struct stat& info)
            {
                if (name[0] == '.') return;
                if (S_ISDIR(info.st_mode))
                {
                    if (!strcasecmp(name, "tests")) return;
                    if (!skip || strcmp(path, skip)) AddToTree(path, skip, accept, tree);
                    return;
                }
                if (!S_ISREG(info.st_mode)) return;
                if (accept)
                {
                    SChar wideName[NAME_MAX + 1];
                    if (!FromUtf8(name, wideName, sizeof(wideName) / sizeof(SChar)) || !accept(wideName)) return;
                }
                RecordTreeFile(path, Nanoseconds(info.st_mtimespec), (u64)info.st_size, tree);
            });
        }

        bool RemoveTreeAt(const char* directory)
        {
            ForEachEntry(directory, [](const char* path, const char*, const struct stat& info)
            {
                if (S_ISDIR(info.st_mode)) RemoveTreeAt(path);
                else unlink(path);
            });
            return rmdir(directory) == 0;
        }

        bool AddFiles(const char* directory, const char* suffix, bool recursive, SArena* arena, const SChar*** paths, u32* count,
            u32* capacity)
        {
            return ForEachEntry(directory, [&](const char* path, const char* name, const struct stat& info)
            {
                if (S_ISDIR(info.st_mode))
                {
                    if (recursive) AddFiles(path, suffix, true, arena, paths, count, capacity);
                    return;
                }
                struct stat target = {};
                if (!EndsWith(name, suffix) || stat(path, &target) || !S_ISREG(target.st_mode)) return;
                if (*count == *capacity)
                {
                    *capacity = *capacity ? *capacity * 2 : 16;
                    auto** grown = SArena_PushArrayRaw<const SChar*>(arena, *capacity);
                    if (*count) memcpy(grown, *paths, *count * sizeof(SChar*));
                    *paths = grown;
                }
                const u32 length = (u32)strlen(path);
                auto* text = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
                if (FromUtf8(path, text, length + 1)) (*paths)[(*count)++] = text;
            });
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
    }

    Arguments ReadArguments(SArena* arena, int argc, char** argv)
    {
        Arguments result = { (u32)argc, SArena_PushArrayRaw<const SChar*>(arena, argc) };
        for (int i = 0; i < argc; ++i)
        {
            const u32 length = (u32)strlen(argv[i]);
            const u32 units = SStr_FromUtf8(argv[i], length, nullptr, 0);
            auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)units + 1);
            SStr_FromUtf8(argv[i], length, copy, units);
            copy[units] = 0;
            result.Values[i] = copy;
        }
        return result;
    }

    bool WriteOutput(const char* bytes, u32 length) { return WriteAll(STDOUT_FILENO, bytes, length); }

    void WriteError(const char* message) { WriteAll(STDERR_FILENO, message, (u32)strlen(message)); }

    bool ReadInput(SArena* arena, u32 maxBytes, char** bytes, u32* length)
    {
        auto* buffer = SArena_PushArrayRaw<char>(arena, maxBytes);
        u32 total = 0;
        for (;;)
        {
            if (total == maxBytes) return false;
            const ssize_t count = read(STDIN_FILENO, buffer + total, maxBytes - total);
            if (count < 0)
            {
                if (errno == EINTR) continue;
                return false;
            }
            if (!count) break;
            total += (u32)count;
        }
        *bytes = buffer;
        *length = total;
        return true;
    }

    Result Listen(const SChar* endpoint)
    {
        sockaddr_un address = {};
        const auto path = Path(endpoint, &address, true);
        if (path != Result::Success) return path;
        struct stat info = {};
        if (lstat(address.sun_path, &info) == 0) return Result::AlreadyExists;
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
        if (g_server >= 0) close(g_server);
        if (g_path[0]) unlink(g_path);
        g_server = -1;
        g_path[0] = 0;
    }

    Result Accept(Connection* connection, u32 timeoutMs)
    {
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

    namespace
    {
        char** BuildEnvironment(SArena* arena, const EnvVar* env, u32 envCount)
        {
            if (!env || !envCount) return environ;
            auto** entries = SArena_PushArrayRaw<char*>(arena, envCount);
            auto* keyLens = SArena_PushArrayRaw<u32>(arena, envCount);
            u32 valid = 0;
            for (u32 i = 0; i < envCount; ++i)
            {
                if (!env[i].Name || !env[i].Value) continue;
                const u32 kUnits = SStr_Length(env[i].Name);
                const u32 kBytes = SStr_ToUtf8(env[i].Name, kUnits, nullptr, 0);
                const u32 vUnits = SStr_Length(env[i].Value);
                const u32 vBytes = SStr_ToUtf8(env[i].Value, vUnits, nullptr, 0);
                char* entry = SArena_PushArrayRaw<char>(arena, (size_t)kBytes + 1 + (size_t)vBytes + 1);
                SStr_ToUtf8(env[i].Name, kUnits, entry, kBytes);
                entry[kBytes] = '=';
                SStr_ToUtf8(env[i].Value, vUnits, entry + kBytes + 1, vBytes);
                entry[kBytes + 1 + vBytes] = 0;
                entries[valid] = entry;
                keyLens[valid] = kBytes;
                ++valid;
            }
            if (!valid) return environ;
            u32 baseCount = 0;
            if (environ) while (environ[baseCount]) ++baseCount;
            auto** envp = SArena_PushArrayRaw<char*>(arena, (size_t)baseCount + valid + 1);
            u32 out = 0;
            for (u32 i = 0; i < baseCount; ++i)
            {
                const char* eq = strchr(environ[i], '=');
                bool overridden = false;
                if (eq)
                {
                    const size_t kLen = (size_t)(eq - environ[i]);
                    for (u32 j = 0; j < valid; ++j)
                        if (keyLens[j] == kLen && memcmp(environ[i], entries[j], kLen) == 0) { overridden = true; break; }
                }
                if (!overridden) envp[out++] = environ[i];
            }
            for (u32 j = 0; j < valid; ++j) envp[out++] = entries[j];
            envp[out] = nullptr;
            return envp;
        }
    }

    bool Launch(const SChar* const* arguments, u32 count, const SChar* outputPath, Process* process,
        const EnvVar* env, u32 envCount)
    {
        const SArenaTemp scratch = SArena_BeginScratch();
        auto** argv = SArena_PushArrayRaw<char*>(scratch.Arena, (size_t)count + 1);
        for (u32 i = 0; i < count; ++i)
        {
            const u32 units = SStr_Length(arguments[i]);
            const u32 bytes = SStr_ToUtf8(arguments[i], units, nullptr, 0);
            argv[i] = SArena_PushArrayRaw<char>(scratch.Arena, (size_t)bytes + 1);
            SStr_ToUtf8(arguments[i], units, argv[i], bytes);
            argv[i][bytes] = 0;
        }
        argv[count] = nullptr;
        char** envp = BuildEnvironment(scratch.Arena, env, envCount);

        char output[PATH_MAX];
        bool launched = false;
        posix_spawn_file_actions_t actions;
        posix_spawnattr_t attributes;
        if (Utf8(outputPath, output, sizeof(output)) && !posix_spawn_file_actions_init(&actions))
        {
            if (!posix_spawnattr_init(&attributes))
            {
                sigset_t defaults;
                sigemptyset(&defaults);
                sigaddset(&defaults, SIGPIPE);
                pid_t pid = 0;
                launched = !posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0)
                    && !posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output, O_WRONLY | O_CREAT | O_APPEND, 0600)
                    && !posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO)
                    && !posix_spawnattr_setsigdefault(&attributes, &defaults)
                    && !posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSIGDEF)
                    && !posix_spawnp(&pid, argv[0], &actions, &attributes, argv, envp);
                if (launched)
                {
                    process->Value = nullptr;
                    process->Id = (u64)pid;
                }
                posix_spawnattr_destroy(&attributes);
            }
            posix_spawn_file_actions_destroy(&actions);
        }
        SArena_EndScratch(scratch);
        return launched;
    }

    bool FindProcess(u64 id, Process* process)
    {
        if (!id || (kill((pid_t)id, 0) && errno != EPERM)) return false;
        process->Value = nullptr;
        process->Id = id;
        return true;
    }

    Result WaitForExit(Process process, u32 timeoutMs, int* exitCode)
    {
        const u64 deadline = Time::GetTickCountUs() / 1000 + timeoutMs;
        for (;;)
        {
            int status = 0;
            const pid_t waited = waitpid((pid_t)process.Id, &status, WNOHANG);
            if (waited == (pid_t)process.Id)
            {
                *exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                return Result::Success;
            }
            if (waited < 0 && errno == ECHILD && kill((pid_t)process.Id, 0) && errno == ESRCH)
            {
                *exitCode = 0;
                return Result::Success;
            }
            if (Time::GetTickCountUs() / 1000 >= deadline) return Result::Timeout;
            Pause(10);
        }
    }

    void Terminate(Process process) { if (process.Id) kill((pid_t)process.Id, SIGKILL); }

    void Release(Process* process) { *process = {}; }

    u64 CurrentProcessID() { return (u64)getpid(); }

    bool FullPath(const SChar* path, SChar* out, u32 capacity)
    {
        if (path[0] == u'/')
        {
            if (SStr_Length(path) >= capacity) return false;
            SStr_Copy(out, capacity, path);
            return true;
        }
        char directory[PATH_MAX];
        if (!getcwd(directory, sizeof(directory)) || !FromUtf8(directory, out, capacity)) return false;
        const u32 length = SStr_Length(out);
        return SStr_Format(out + length, capacity - length, S("/%s"), path) < capacity - length - 1;
    }

    bool ExecutablePath(SChar* out, u32 capacity)
    {
        char executable[PATH_MAX] = {};
        char canonical[PATH_MAX] = {};
        u32 size = sizeof(executable);
        if (_NSGetExecutablePath(executable, &size)) return false;
        return FromUtf8(realpath(executable, canonical) ? canonical : executable, out, capacity);
    }

    bool TempDirectory(SChar* out, u32 capacity)
    {
        char directory[PATH_MAX] = {};
        const size_t length = confstr(_CS_DARWIN_USER_TEMP_DIR, directory, sizeof(directory));
        if (!length || length > sizeof(directory)) strcpy(directory, "/tmp");
        size_t end = strlen(directory);
        while (end > 1 && directory[end - 1] == '/') directory[--end] = 0;
        return FromUtf8(directory, out, capacity);
    }

    bool NewestFile(const SChar* directory, const SChar* suffix, SChar* out, u32 capacity)
    {
        char path[PATH_MAX];
        char ending[64];
        if (!Utf8(directory, path, sizeof(path)) || !Utf8(suffix, ending, sizeof(ending))) return false;
        char newest[PATH_MAX] = {};
        u64 newestTime = 0;
        bool found = false;
        ForEachEntry(path, [&](const char* candidate, const char* name, const struct stat&)
        {
            struct stat info = {};
            if (!EndsWith(name, ending) || stat(candidate, &info) || !S_ISREG(info.st_mode)) return;
            const u64 modified = Nanoseconds(info.st_mtimespec);
            if (found && modified <= newestTime) return;
            memcpy(newest, candidate, strlen(candidate) + 1);
            newestTime = modified;
            found = true;
        });
        return found && FromUtf8(newest, out, capacity);
    }

    bool ListFiles(const SChar* directory, const SChar* suffix, bool recursive, SArena* arena, const SChar*** paths, u32* count)
    {
        *paths = nullptr;
        *count = 0;
        u32 capacity = 0;
        char path[PATH_MAX];
        char ending[64];
        return Utf8(directory, path, sizeof(path)) && Utf8(suffix, ending, sizeof(ending))
            && AddFiles(path, ending, recursive, arena, paths, count, &capacity);
    }

    bool MarkExecutable(const SChar* path)
    {
        char name[PATH_MAX];
        struct stat info = {};
        return Utf8(path, name, sizeof(name)) && !stat(name, &info) && !chmod(name, (info.st_mode & 07777) | ((info.st_mode & 0444) >> 2));
    }

    bool RemoveTree(const SChar* directory)
    {
        char path[PATH_MAX];
        return Utf8(directory, path, sizeof(path)) && RemoveTreeAt(path);
    }

    bool GetEnv(const SChar* name, SChar* out, u32 capacity)
    {
        if (!name || !out || !capacity) return false;
        char key[256];
        if (!Utf8(name, key, sizeof(key))) return false;
        const char* value = getenv(key);
        if (!value || !value[0])
        {
            out[0] = 0;
            return false;
        }
        return FromUtf8(value, out, capacity);
    }

    bool CurrentDirectory(SChar* out, u32 capacity)
    {
        if (!out || !capacity) return false;
        char cwd[PATH_MAX];
        if (!getcwd(cwd, sizeof(cwd)))
        {
            out[0] = 0;
            return false;
        }
        return FromUtf8(cwd, out, capacity);
    }

    bool HomeDirectory(SChar* out, u32 capacity)
    {
        if (!out || !capacity) return false;
        if (GetEnv(S("LOOPUI_HOME"), out, capacity)) return true;
        SChar home[PATH_MAX];
        if (!GetEnv(S("HOME"), home, PATH_MAX)) return false;
        return SStr_Format(out, capacity, S("%s/.loopui"), home) < capacity;
    }

    bool ListSubdirectories(const SChar* directory, SArena* arena, const SChar*** names, u32* count)
    {
        *names = nullptr;
        *count = 0;
        char dirPath[PATH_MAX];
        if (!Utf8(directory, dirPath, sizeof(dirPath))) return false;
        DIR* dir = opendir(dirPath);
        if (!dir) return false;
        u32 capacity = 0;
        while (struct dirent* entry = readdir(dir))
        {
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
            char full[PATH_MAX];
            if (snprintf(full, sizeof(full), "%s/%s", dirPath, entry->d_name) >= (int)sizeof(full)) continue;
            struct stat info = {};
            if (stat(full, &info) || !S_ISDIR(info.st_mode)) continue;
            if (*count == capacity)
            {
                capacity = capacity ? capacity * 2 : 8;
                auto** grown = SArena_PushArrayRaw<const SChar*>(arena, capacity);
                if (*count) memcpy(grown, *names, (size_t)*count * sizeof(SChar*));
                *names = grown;
            }
            const u32 bytes = (u32)strlen(entry->d_name);
            const u32 units = SStr_FromUtf8(entry->d_name, bytes, nullptr, 0);
            auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)units + 1);
            SStr_FromUtf8(entry->d_name, bytes, copy, units);
            copy[units] = 0;
            (*names)[(*count)++] = copy;
        }
        closedir(dir);
        return true;
    }

    bool RenameDirectory(const SChar* from, const SChar* to)
    {
        char src[PATH_MAX], dst[PATH_MAX];
        return Utf8(from, src, sizeof(src)) && Utf8(to, dst, sizeof(dst)) && !rename(src, dst);
    }

    bool CopyFileTo(const SChar* source, const SChar* destination)
    {
        char src[PATH_MAX], dst[PATH_MAX];
        if (!Utf8(source, src, sizeof(src)) || !Utf8(destination, dst, sizeof(dst))) return false;
        const int inFd = open(src, O_RDONLY | O_CLOEXEC);
        if (inFd < 0) return false;
        const int outFd = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0755);
        if (outFd < 0) { close(inFd); return false; }
        byte buffer[65536];
        bool ok = true;
        for (;;)
        {
            const ssize_t n = read(inFd, buffer, sizeof(buffer));
            if (n == 0) break;
            if (n < 0) { if (errno == EINTR) continue; ok = false; break; }
            if (!WriteAll(outFd, reinterpret_cast<const char*>(buffer), (u32)n)) { ok = false; break; }
        }
        close(inFd);
        close(outFd);
        if (!ok) unlink(dst);
        return ok;
    }

    bool OpenLibrary(const SChar* path, Library* library)
    {
        if (!path || !library) return false;
        library->Value = nullptr;
        char utf8[PATH_MAX];
        if (!Utf8(path, utf8, sizeof(utf8))) return false;
        void* handle = dlopen(utf8, RTLD_NOW | RTLD_LOCAL);
        if (!handle) return false;
        library->Value = handle;
        return true;
    }

    void* FindSymbol(Library library, const char* name)
    {
        return (library.Value && name) ? dlsym(library.Value, name) : nullptr;
    }

    bool LibraryRange(Library library, void* knownSymbol, void** outBase, u64* outSize)
    {
        if (!library.Value || !knownSymbol || !outBase || !outSize) return false;
        Dl_info info = {};
        if (!dladdr(knownSymbol, &info) || !info.dli_fbase) return false;
        const auto* header = static_cast<const mach_header_64*>(info.dli_fbase);
        if (header->magic != MH_MAGIC_64) return false;
        const u8* cursor = reinterpret_cast<const u8*>(header + 1);
        u64 textVmAddr = 0;
        u64 maxEnd = 0;
        bool hasText = false;
        for (u32 i = 0; i < header->ncmds; ++i)
        {
            const auto* cmd = reinterpret_cast<const load_command*>(cursor);
            if (cmd->cmd == LC_SEGMENT_64)
            {
                const auto* seg = reinterpret_cast<const segment_command_64*>(cmd);
                if (seg->vmsize > 0)
                {
                    if (!hasText && !strcmp(seg->segname, "__TEXT"))
                    {
                        textVmAddr = seg->vmaddr;
                        hasText = true;
                    }
                    const u64 segEnd = seg->vmaddr + seg->vmsize;
                    if (segEnd > maxEnd) maxEnd = segEnd;
                }
            }
            cursor += cmd->cmdsize;
        }
        if (!hasText || maxEnd <= textVmAddr) return false;
        *outBase = info.dli_fbase;
        *outSize = maxEnd - textVmAddr;
        return true;
    }

    void CloseLibrary(Library* library)
    {
        if (!library || !library->Value) return;
        dlclose(library->Value);
        library->Value = nullptr;
    }

    bool Sha256File(const SChar* path, SChar* hexOut, u32 capacity)
    {
        if (!path || !hexOut || capacity < 65) return false;
        hexOut[0] = 0;
        char name[PATH_MAX];
        if (!Utf8(path, name, sizeof(name))) return false;
        const int fd = open(name, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        CC_SHA256_CTX ctx;
        CC_SHA256_Init(&ctx);
        u8 buffer[65536];
        bool ok = true;
        for (;;)
        {
            const ssize_t n = read(fd, buffer, sizeof(buffer));
            if (n > 0) CC_SHA256_Update(&ctx, buffer, (CC_LONG)n);
            else if (n == 0) break;
            else if (errno != EINTR) { ok = false; break; }
        }
        close(fd);
        if (!ok) return false;
        u8 digest[CC_SHA256_DIGEST_LENGTH] = {};
        CC_SHA256_Final(digest, &ctx);
        constexpr SChar c_hex[] = S("0123456789abcdef");
        for (u32 i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i)
        {
            hexOut[i * 2] = c_hex[digest[i] >> 4];
            hexOut[i * 2 + 1] = c_hex[digest[i] & 0xF];
        }
        hexOut[64] = 0;
        return true;
    }

    void ScanTree(const SChar* directory, const SChar* skip, bool (*accept)(const SChar* name), Tree* tree)
    {
        char path[PATH_MAX], skipped[PATH_MAX];
        if (!Utf8(directory, path, sizeof(path)) || (skip && !Utf8(skip, skipped, sizeof(skipped)))) return;
        AddToTree(path, skip ? skipped : nullptr, accept, tree);
    }

    void ScanFile(const SChar* path, Tree* tree)
    {
        char name[PATH_MAX];
        struct stat info = {};
        if (!Utf8(path, name, sizeof(name)) || stat(name, &info) || !S_ISREG(info.st_mode)) return;
        RecordTreeFile(name, Nanoseconds(info.st_mtimespec), (u64)info.st_size, tree);
    }

    u64 ModifiedTime(const SChar* path)
    {
        char name[PATH_MAX];
        struct stat info = {};
        if (!Utf8(path, name, sizeof(name)) || stat(name, &info)) return 0;
        return Nanoseconds(info.st_mtimespec);
    }

    bool SetModifiedTime(const SChar* path, u64 time)
    {
        char name[PATH_MAX];
        if (!Utf8(path, name, sizeof(name))) return false;
        const timespec times[2] = { { 0, UTIME_OMIT }, { (time_t)(time / 1000000000ull), (long)(time % 1000000000ull) } };
        return !utimensat(AT_FDCWD, name, times, 0);
    }

    u64 FileTimeNow()
    {
        timespec now = {};
        clock_gettime(CLOCK_REALTIME, &now);
        return Nanoseconds(now);
    }

    bool ReadTail(const SChar* path, u32 maxBytes, SArena* arena, char** bytes, u32* length)
    {
        *bytes = nullptr;
        *length = 0;
        char name[PATH_MAX];
        if (!Utf8(path, name, sizeof(name))) return false;
        const int fd = open(name, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        struct stat info = {};
        bool read = fstat(fd, &info) == 0;
        if (read)
        {
            const u32 count = (u64)info.st_size > maxBytes ? maxBytes : (u32)info.st_size;
            *bytes = SArena_PushArrayRaw<char>(arena, (size_t)count + 1);
            const ssize_t transferred = pread(fd, *bytes, count, info.st_size - count);
            read = transferred >= 0;
            if (read) *length = (u32)transferred;
        }
        close(fd);
        return read;
    }

    bool ReadAt(const SChar* path, u64 offset, u32 maxBytes, SArena* arena, char** bytes, u32* length, u64* size)
    {
        *bytes = nullptr;
        *length = 0;
        *size = 0;
        char name[PATH_MAX];
        if (!Utf8(path, name, sizeof(name))) return false;
        const int fd = open(name, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        struct stat info = {};
        bool read = fstat(fd, &info) == 0;
        if (read)
        {
            *size = (u64)info.st_size;
            const u64 available = *size > offset ? *size - offset : 0;
            const u32 count = available > maxBytes ? maxBytes : (u32)available;
            *bytes = SArena_PushArrayRaw<char>(arena, (size_t)count + 1);
            const ssize_t transferred = count ? pread(fd, *bytes, count, (off_t)offset) : 0;
            read = transferred >= 0;
            if (read) *length = (u32)transferred;
        }
        close(fd);
        return read;
    }

    bool AppendFile(const SChar* path, const char* bytes, u32 length)
    {
        char name[PATH_MAX];
        if (!Utf8(path, name, sizeof(name))) return false;
        const int fd = open(name, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        if (fd < 0) return false;
        const bool ok = WriteAll(fd, bytes, length);
        close(fd);
        return ok;
    }

    bool OpenTerminal(const SChar* const* arguments, u32 count)
    {
        SChar temp[PATH_MAX];
        char script[PATH_MAX];
        const char* c_name = "/loopui-watch-XXXXXX.command";
        if (!TempDirectory(temp, PATH_MAX) || !Utf8(temp, script, sizeof(script))
            || strlen(script) + strlen(c_name) >= sizeof(script))
            return false;
        strcat(script, c_name);
        const int fd = mkstemps(script, 8);
        if (fd < 0) return false;
        const SArenaTemp scratch = SArena_BeginScratch();
        u32 capacity = 64;
        for (u32 i = 0; i < count; ++i) capacity += SStr_ToUtf8(arguments[i], SStr_Length(arguments[i]), nullptr, 0) * 4 + 3;
        auto* text = SArena_PushArrayRaw<char>(scratch.Arena, capacity);
        u32 length = (u32)snprintf(text, capacity, "#!/bin/sh\nrm -f \"$0\"\nexec");
        for (u32 i = 0; i < count; ++i)
        {
            const u32 units = SStr_Length(arguments[i]);
            const u32 bytes = SStr_ToUtf8(arguments[i], units, nullptr, 0);
            auto* argument = SArena_PushArrayRaw<char>(scratch.Arena, (size_t)bytes + 1);
            SStr_ToUtf8(arguments[i], units, argument, bytes);
            text[length++] = ' ';
            text[length++] = '\'';
            for (u32 j = 0; j < bytes; ++j)
            {
                if (argument[j] == '\'')
                {
                    memcpy(text + length, "'\\''", 4);
                    length += 4;
                }
                else text[length++] = argument[j];
            }
            text[length++] = '\'';
        }
        text[length++] = '\n';
        bool ok = WriteAll(fd, text, length) && fchmod(fd, 0700) == 0;
        SArena_EndScratch(scratch);
        close(fd);
        if (ok)
        {
            char program[] = "/usr/bin/open";
            char* argv[] = { program, script, nullptr };
            pid_t pid = 0;
            int status = 0;
            ok = !posix_spawn(&pid, program, nullptr, nullptr, argv, environ);
            while (ok && waitpid(pid, &status, 0) < 0)
                if (errno != EINTR) ok = false;
            ok = ok && WIFEXITED(status) && !WEXITSTATUS(status);
        }
        if (!ok) unlink(script);
        return ok;
    }

    bool OpenDetached(const SChar* const* arguments, u32 count)
    {
        const SArenaTemp scratch = SArena_BeginScratch();
        auto** argv = SArena_PushArrayRaw<char*>(scratch.Arena, (size_t)count + 1);
        for (u32 i = 0; i < count; ++i)
        {
            const u32 units = SStr_Length(arguments[i]);
            const u32 bytes = SStr_ToUtf8(arguments[i], units, nullptr, 0);
            argv[i] = SArena_PushArrayRaw<char>(scratch.Arena, (size_t)bytes + 1);
            SStr_ToUtf8(arguments[i], units, argv[i], bytes);
            argv[i][bytes] = 0;
        }
        argv[count] = nullptr;

        bool launched = false;
        posix_spawn_file_actions_t actions;
        posix_spawnattr_t attributes;
        if (!posix_spawn_file_actions_init(&actions))
        {
            if (!posix_spawnattr_init(&attributes))
            {
                sigset_t defaults;
                sigemptyset(&defaults);
                sigaddset(&defaults, SIGPIPE);
                pid_t pid = 0;
                launched = !posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0)
                    && !posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0)
                    && !posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO)
                    && !posix_spawnattr_setsigdefault(&attributes, &defaults)
                    && !posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT | POSIX_SPAWN_SETSIGDEF)
                    && !posix_spawnp(&pid, argv[0], &actions, &attributes, argv, environ);
                posix_spawnattr_destroy(&attributes);
            }
            posix_spawn_file_actions_destroy(&actions);
        }
        SArena_EndScratch(scratch);
        return launched;
    }

    bool OpenMappedFile(const SChar* path, u64 size, bool create, bool writable, MappedFile* out)
    {
        *out = {};
        if (!path || !path[0] || !size) return false;
        char name[PATH_MAX];
        if (!Utf8(path, name, sizeof(name))) return false;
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

    bool EnableColors() { return isatty(STDOUT_FILENO) != 0; }

    void Symbolize(const SChar* module, u64 base, const u64* addresses, u32 count, SArena* arena, Symbol* symbols)
    {
        for (u32 i = 0; i < count; ++i) symbols[i] = {};
        if (!count) return;

        SChar directory[PATH_MAX], output[PATH_MAX], name[64], load[32];
        if (!TempDirectory(directory, PATH_MAX)) return;
        SStr_Format(name, S("/loopui-atos-%llu.txt"), (unsigned long long)getpid());
        if (SStr_Copy(output, PATH_MAX, directory) >= PATH_MAX || SStr_Append(output, PATH_MAX, name) >= PATH_MAX) return;
        SStr_Format(load, S("0x%llx"), (unsigned long long)base);

        auto** arguments = SArena_PushArrayRaw<const SChar*>(arena, (size_t)count + 6);
        u32 words = 0;
        arguments[words++] = S("atos");
        arguments[words++] = S("-fullPath");
        arguments[words++] = S("-o");
        arguments[words++] = module;
        arguments[words++] = S("-l");
        arguments[words++] = load;
        for (u32 i = 0; i < count; ++i)
        {
            auto* word = SArena_PushArrayRaw<SChar>(arena, 24);
            SStr_Format(word, 24, S("0x%llx"), (unsigned long long)addresses[i]);
            arguments[words++] = word;
        }

        char path[PATH_MAX];
        if (!Utf8(output, path, sizeof(path))) return;
        unlink(path);
        Process process;
        if (!Launch(arguments, words, output, &process)) return;
        int code = 0;
        const bool finished = WaitForExit(process, 20000, &code) == Result::Success;
        if (!finished) Terminate(process);
        Release(&process);

        char* bytes = nullptr;
        u32 length = 0;
        const bool read = finished && ReadTail(output, 1 << 20, arena, &bytes, &length);
        unlink(path);
        if (!read) return;

        auto keep = [&](const char* text, u32 size)
        {
            const u32 units = SStr_FromUtf8(text, size, nullptr, 0);
            auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)units + 1);
            SStr_FromUtf8(text, size, copy, units);
            copy[units] = 0;
            return (const SChar*)copy;
        };
        u32 at = 0;
        for (u32 i = 0; i < count && at < length; ++i)
        {
            u32 end = at;
            while (end < length && bytes[end] != '\n') ++end;
            const char* line = bytes + at;
            const u32 size = end - at;
            at = end + 1;
            if (size >= 2 && line[0] == '0' && line[1] == 'x') continue;
            u32 nameEnd = 0;
            while (nameEnd + 5 <= size && memcmp(line + nameEnd, " (in ", 5) != 0) ++nameEnd;
            if (nameEnd + 5 > size) nameEnd = size;
            if (nameEnd) symbols[i].Function = keep(line, nameEnd);
            if (!size || line[size - 1] != ')') continue;
            u32 open = size - 1;
            while (open > nameEnd && line[open] != '(') --open;
            u32 colon = size - 1;
            while (colon > open && line[colon] != ':') --colon;
            if (line[open] != '(' || colon <= open + 1) continue;
            u32 number = 0;
            bool digits = colon + 1 < size - 1;
            for (u32 c = colon + 1; c < size - 1; ++c)
            {
                if (line[c] < '0' || line[c] > '9') digits = false;
                else number = number * 10 + (u32)(line[c] - '0');
            }
            if (!digits) continue;
            symbols[i].File = keep(line + open + 1, colon - open - 1);
            symbols[i].Line = number;
        }
    }

    void Pause(u32 milliseconds)
    {
        timespec delay = { (time_t)(milliseconds / 1000), (long)(milliseconds % 1000) * 1000000 };
        while (nanosleep(&delay, &delay) && errno == EINTR) {}
    }
}
