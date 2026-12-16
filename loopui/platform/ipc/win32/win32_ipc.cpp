#include "loopui/pch_platform.h"
#include "loopui/platform/ipc/ipc_internal.h"
#include <bcrypt.h>

namespace Ipc
{
    namespace
    {
        HANDLE g_server = INVALID_HANDLE_VALUE;
        OVERLAPPED g_accept = {};
        bool g_acceptPending = false;

        Result Error(DWORD error)
        {
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return Result::NotFound;
            if (error == ERROR_BROKEN_PIPE || error == ERROR_PIPE_NOT_CONNECTED || error == ERROR_NO_DATA)
                return Result::Disconnected;
            if (error == ERROR_SEM_TIMEOUT || error == WAIT_TIMEOUT) return Result::Timeout;
            return Result::Error;
        }

        bool PipePath(const SChar* endpoint, wchar_t (&path)[128])
        {
            const u32 length = SStr_Length(endpoint);
            if (!length || length > MaxEndpointLength) return false;
            for (u32 i = 0; i < length; ++i)
            {
                const SChar c = endpoint[i];
                if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-'
                        || c == u'_' || c == u'.'))
                    return false;
            }
            SStr_Format(reinterpret_cast<SChar*>(path), 128, S("\\\\.\\pipe\\%s"), endpoint);
            return true;
        }

        bool UserOnly(SECURITY_DESCRIPTOR* descriptor, byte* aclBuffer, u32 aclSize)
        {
            HANDLE token = nullptr;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
            alignas(TOKEN_USER) byte userBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE] = {};
            DWORD size = 0;
            const bool valid = GetTokenInformation(token, TokenUser, userBuffer, sizeof(userBuffer), &size) != FALSE;
            CloseHandle(token);
            if (!valid) return false;
            const auto* user = reinterpret_cast<const TOKEN_USER*>(userBuffer);
            auto* acl = reinterpret_cast<ACL*>(aclBuffer);
            return InitializeAcl(acl, aclSize, ACL_REVISION)
                && AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_READ | GENERIC_WRITE, user->User.Sid)
                && InitializeSecurityDescriptor(descriptor, SECURITY_DESCRIPTOR_REVISION)
                && SetSecurityDescriptorDacl(descriptor, TRUE, acl, FALSE);
        }

        Result Transfer(HANDLE handle, void* bytes, u32 length, ULONGLONG deadline, bool writing, u32* transferred)
        {
            HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!event) return Result::Error;
            OVERLAPPED operation = {};
            operation.hEvent = event;
            DWORD count = 0;
            Result result = Result::Success;
            const BOOL completed = writing ? WriteFile(handle, bytes, length, &count, &operation)
                                           : ReadFile(handle, bytes, length, &count, &operation);
            if (!completed)
            {
                const DWORD error = GetLastError();
                if (error != ERROR_IO_PENDING) result = Error(error);
                else
                {
                    const ULONGLONG now = GetTickCount64();
                    const DWORD wait = WaitForSingleObject(event, now < deadline ? (DWORD)(deadline - now) : 0);
                    if (wait != WAIT_OBJECT_0)
                    {
                        CancelIoEx(handle, &operation);
                        if (!GetOverlappedResult(handle, &operation, &count, TRUE) || !count)
                        {
                            count = 0;
                            result = wait == WAIT_TIMEOUT ? Result::Timeout : Result::Error;
                        }
                    }
                    else if (!GetOverlappedResult(handle, &operation, &count, FALSE)) result = Error(GetLastError());
                }
            }
            CloseHandle(event);
            if (result == Result::Success && !count) result = Result::Disconnected;
            *transferred = count;
            return result;
        }
    }

    Result Listen(const SChar* endpoint)
    {
        wchar_t path[128];
        SECURITY_DESCRIPTOR descriptor = {};
        alignas(ACL) byte acl[sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE] = {};
        if (!PipePath(endpoint, path) || !UserOnly(&descriptor, acl, sizeof(acl))) return Result::Error;
        SECURITY_ATTRIBUTES security = { sizeof(security), &descriptor, FALSE };
        g_server = CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, &security);
        if (g_server == INVALID_HANDLE_VALUE)
            return GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_PIPE_BUSY
                ? Result::AlreadyExists : Result::Error;
        g_accept.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!g_accept.hEvent) { StopListening(); return Result::Error; }
        return Result::Success;
    }

    void StopListening()
    {
        if (g_server != INVALID_HANDLE_VALUE)
        {
            if (g_acceptPending)
            {
                CancelIoEx(g_server, &g_accept);
                DWORD ignored;
                GetOverlappedResult(g_server, &g_accept, &ignored, TRUE);
            }
            CloseHandle(g_server);
        }
        if (g_accept.hEvent) CloseHandle(g_accept.hEvent);
        g_server = INVALID_HANDLE_VALUE;
        g_accept = {};
        g_acceptPending = false;
    }

    Result Accept(Connection* connection, u32 timeoutMs)
    {
        if (g_server == INVALID_HANDLE_VALUE) return Result::Error;
        if (!g_acceptPending)
        {
            HANDLE event = g_accept.hEvent;
            g_accept = {};
            g_accept.hEvent = event;
            ResetEvent(g_accept.hEvent);
            if (ConnectNamedPipe(g_server, &g_accept)) { connection->Value = g_server; return Result::Success; }
            const DWORD error = GetLastError();
            if (error == ERROR_PIPE_CONNECTED) { connection->Value = g_server; return Result::Success; }
            if (error == ERROR_NO_DATA) { DisconnectNamedPipe(g_server); return Result::Waiting; }
            if (error != ERROR_IO_PENDING) return Error(error);
            g_acceptPending = true;
        }
        const DWORD wait = WaitForSingleObject(g_accept.hEvent, timeoutMs);
        if (wait == WAIT_TIMEOUT) return Result::Waiting;
        if (wait != WAIT_OBJECT_0) return Result::Error;
        DWORD ignored;
        g_acceptPending = false;
        if (!GetOverlappedResult(g_server, &g_accept, &ignored, FALSE))
        {
            const auto result = Error(GetLastError());
            DisconnectNamedPipe(g_server);
            return result == Result::Disconnected ? Result::Waiting : result;
        }
        connection->Value = g_server;
        return Result::Success;
    }

    Result Connect(const SChar* endpoint, Connection* connection, u32 timeoutMs)
    {
        wchar_t path[128];
        if (!PipePath(endpoint, path)) return Result::Error;
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        for (;;)
        {
            HANDLE pipe = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
            if (pipe != INVALID_HANDLE_VALUE) { connection->Value = pipe; return Result::Success; }
            const DWORD error = GetLastError();
            if (error != ERROR_PIPE_BUSY) return Error(error);
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) return Result::Timeout;
            if (!WaitNamedPipeW(path, (DWORD)(deadline - now))) return Error(GetLastError());
        }
    }

    u64 PeerId(Connection connection)
    {
        ULONG pid = 0;
        const BOOL ok = connection.Value == g_server ? GetNamedPipeClientProcessId(connection.Value, &pid)
                                                    : GetNamedPipeServerProcessId(connection.Value, &pid);
        return ok ? pid : 0;
    }

    bool PeerExecutable(u64 pid, SChar* path, u32 capacity)
    {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
        if (!process) return false;
        DWORD size = capacity;
        const bool ok = QueryFullProcessImageNameW(process, 0, (LPWSTR)path, &size) != FALSE;
        CloseHandle(process);
        return ok;
    }

    bool RandomBytes(u8* bytes, u32 count)
    {
        return BCryptGenRandom(nullptr, bytes, count, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
    }

    Result ReadSome(Connection connection, void* bytes, u32 capacity, u32* count, u32 timeoutMs)
    {
        return Transfer(static_cast<HANDLE>(connection.Value), bytes, capacity, GetTickCount64() + timeoutMs, false, count);
    }

    Result Write(Connection connection, const void* bytes, u32 length, u32 timeoutMs)
    {
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        auto* cursor = static_cast<const byte*>(bytes);
        while (length)
        {
            u32 written = 0;
            const auto result = Transfer(static_cast<HANDLE>(connection.Value), const_cast<byte*>(cursor), length, deadline, true, &written);
            if (result != Result::Success) return result;
            cursor += written;
            length -= written;
        }
        return Result::Success;
    }

    void Close(Connection* connection)
    {
        if (connection->Value == g_server) DisconnectNamedPipe(g_server);
        else if (connection->Value) CloseHandle(connection->Value);
        connection->Value = nullptr;
    }

    bool OpenMappedFile(const SChar* path, u64 size, bool create, bool writable, MappedFile* out)
    {
        *out = {};
        if (!path || !path[0] || !size) return false;
        const DWORD access = writable ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ;
        const DWORD disposition = create ? OPEN_ALWAYS : OPEN_EXISTING;
        HANDLE file = CreateFileW((LPCWSTR)path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;

        LARGE_INTEGER existing = {};
        if (!GetFileSizeEx(file, &existing) || (!create && (u64)existing.QuadPart < size))
        {
            CloseHandle(file);
            return false;
        }
        if (create && (u64)existing.QuadPart < size)
        {
            LARGE_INTEGER target = {};
            target.QuadPart = (LONGLONG)size;
            if (!SetFilePointerEx(file, target, nullptr, FILE_BEGIN) || !SetEndOfFile(file))
            {
                CloseHandle(file);
                return false;
            }
        }

        const DWORD protect = writable ? PAGE_READWRITE : PAGE_READONLY;
        HANDLE mapping = CreateFileMappingW(file, nullptr, protect, (DWORD)(size >> 32), (DWORD)(size & 0xFFFFFFFFu), nullptr);
        if (!mapping)
        {
            CloseHandle(file);
            return false;
        }
        void* view = MapViewOfFile(mapping, writable ? FILE_MAP_ALL_ACCESS : FILE_MAP_READ, 0, 0, (SIZE_T)size);
        if (!view)
        {
            CloseHandle(mapping);
            CloseHandle(file);
            return false;
        }
        out->View = view;
        out->Size = size;
        out->FileHandle = file;
        out->MapHandle = mapping;
        return true;
    }

    void CloseMappedFile(MappedFile* file)
    {
        if (!file) return;
        if (file->View) UnmapViewOfFile(file->View);
        if (file->MapHandle) CloseHandle((HANDLE)file->MapHandle);
        if (file->FileHandle) CloseHandle((HANDLE)file->FileHandle);
        *file = {};
    }
}
