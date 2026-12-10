#include "loopui/pch_platform.h"
#include "loopui/win32.h"
#include <bcrypt.h>
#include <sddl.h>
#include <shellapi.h>
#include "harness/platform.h"
#include "loopui/core/types/arena.h"

namespace Harness::Platform
{
    namespace
    {
        HANDLE g_server = INVALID_HANDLE_VALUE;
        OVERLAPPED g_accept = {};
        bool g_acceptPending = false;

        bool WriteAll(HANDLE output, const char* bytes, u32 length)
        {
            DWORD mode;
            if (GetConsoleMode(output, &mode))
            {
                const SArenaTemp scratch = SArena_BeginScratch();
                auto* text = SArena_PushArrayRaw<SChar>(scratch.Arena, (size_t)length + 1);
                const u32 units = SStr_FromUtf8(bytes, length, text, length);
                DWORD written = 0;
                const bool ok = WriteConsoleW(output, text, units, &written, nullptr) != FALSE;
                SArena_EndScratch(scratch);
                return ok;
            }
            while (length)
            {
                DWORD written = 0;
                if (!::WriteFile(output, bytes, length, &written, nullptr) || !written) return false;
                bytes += written;
                length -= written;
            }
            return true;
        }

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

        void AppendArgument(wchar_t* line, u32 capacity, u32* length, const wchar_t* argument)
        {
            auto push = [&](wchar_t c) { if (*length + 1 < capacity) line[(*length)++] = c; };
            if (*length) push(L' ');
            bool plain = argument[0] != 0;
            for (u32 i = 0; argument[i]; ++i)
                if (argument[i] == L' ' || argument[i] == L'\t' || argument[i] == L'\n' || argument[i] == L'"') plain = false;
            if (plain)
            {
                for (u32 i = 0; argument[i]; ++i) push(argument[i]);
                line[*length] = 0;
                return;
            }
            push(L'"');
            for (u32 i = 0;; ++i)
            {
                u32 slashes = 0;
                while (argument[i] == L'\\') { ++slashes; ++i; }
                if (!argument[i])
                {
                    for (u32 j = 0; j < slashes * 2; ++j) push(L'\\');
                    break;
                }
                if (argument[i] == L'"')
                {
                    for (u32 j = 0; j < slashes * 2 + 1; ++j) push(L'\\');
                }
                else
                {
                    for (u32 j = 0; j < slashes; ++j) push(L'\\');
                }
                push(argument[i]);
            }
            push(L'"');
            line[*length] = 0;
        }

        bool EndsWith(const wchar_t* name, const SChar* suffix)
        {
            const u32 length = SStr_Length(reinterpret_cast<const SChar*>(name));
            const u32 suffixLength = SStr_Length(suffix);
            return length >= suffixLength
                && !SStr_CompareIgnoreCaseAscii(reinterpret_cast<const SChar*>(name) + length - suffixLength, suffix);
        }

        template <typename Visit> bool ForEachEntry(const SChar* directory, Visit&& visit)
        {
            constexpr u32 c_maxPath = 1024;
            SChar path[c_maxPath];
            if (SStr_Format(path, S("%s\\*"), directory) >= c_maxPath - 1) return false;
            WIN32_FIND_DATAW entry;
            HANDLE find = FindFirstFileW((LPCWSTR)path, &entry);
            if (find == INVALID_HANDLE_VALUE) return false;
            do
            {
                const auto* name = reinterpret_cast<const SChar*>(entry.cFileName);
                if (!SStr_Compare(name, S(".")) || !SStr_Compare(name, S("..")) || SStr_Format(path, S("%s\\%s"), directory, name) >= c_maxPath - 1)
                    continue;
                visit(path, entry);
            } while (FindNextFileW(find, &entry));
            FindClose(find);
            return true;
        }

        void RecordTreeFile(const SChar* path, u64 modified, u64 size, Tree* tree)
        {
            tree->Stamp += (modified ^ (size << 20)) * 0x9E3779B97F4A7C15ull + 1;
            if (modified > tree->Newest)
            {
                tree->Newest = modified;
                SStr_Copy(tree->NewestPath, path);
            }
        }

        void AddToTree(const SChar* directory, const SChar* skip, bool (*accept)(const SChar* name), Tree* tree)
        {
            ForEachEntry(directory, [&](const SChar* path, const WIN32_FIND_DATAW& entry)
            {
                if (entry.cFileName[0] == L'.') return;
                if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                {
                    if (!SStr_CompareIgnoreCaseAscii((const SChar*)entry.cFileName, S("tests"))) return;
                    if (!skip || SStr_CompareIgnoreCaseAscii(path, skip)) AddToTree(path, skip, accept, tree);
                    return;
                }
                if (accept && !accept((const SChar*)entry.cFileName)) return;
                const u64 modified = ((u64)entry.ftLastWriteTime.dwHighDateTime << 32) | entry.ftLastWriteTime.dwLowDateTime;
                const u64 size = ((u64)entry.nFileSizeHigh << 32) | entry.nFileSizeLow;
                RecordTreeFile(path, modified, size, tree);
            });
        }

        bool AddFiles(const SChar* directory, const SChar* suffix, bool recursive, SArena* arena, const SChar*** paths, u32* count,
            u32* capacity)
        {
            return ForEachEntry(directory, [&](const SChar* path, const WIN32_FIND_DATAW& entry)
            {
                const DWORD attributes = entry.dwFileAttributes;
                if (attributes & FILE_ATTRIBUTE_DIRECTORY)
                {
                    if (recursive && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) AddFiles(path, suffix, true, arena, paths, count, capacity);
                    return;
                }
                if (!EndsWith(entry.cFileName, suffix)) return;
                if (*count == *capacity)
                {
                    *capacity = *capacity ? *capacity * 2 : 16;
                    auto** grown = SArena_PushArrayRaw<const SChar*>(arena, *capacity);
                    if (*count) memcpy(grown, *paths, *count * sizeof(SChar*));
                    *paths = grown;
                }
                const u32 length = SStr_Length(path) + 1;
                auto* copy = SArena_PushArrayRaw<SChar>(arena, length);
                SStr_Copy(copy, length, path);
                (*paths)[(*count)++] = copy;
            });
        }
    }

    Arguments ReadArguments(SArena* arena, int, char**)
    {
        int count = 0;
        auto** values = ::CommandLineToArgvW(::GetCommandLineW(), &count);
        if (!values) return {};
        Arguments result = { (u32)count, SArena_PushArrayRaw<const SChar*>(arena, count) };
        for (int i = 0; i < count; ++i)
        {
            const SChar* value = reinterpret_cast<const SChar*>(values[i]);
            const u32 length = SStr_Length(value);
            auto* copy = SArena_PushArrayRaw<SChar>(arena, length + 1);
            SStr_Copy(copy, length + 1, value);
            result.Values[i] = copy;
        }
        ::LocalFree(values);
        return result;
    }

    bool WriteOutput(const char* bytes, u32 length) { return WriteAll(::GetStdHandle(STD_OUTPUT_HANDLE), bytes, length); }

    void WriteError(const char* message)
    {
        u32 length = 0;
        while (message[length]) ++length;
        WriteAll(::GetStdHandle(STD_ERROR_HANDLE), message, length);
    }

    bool ReadInput(SArena* arena, u32 maxBytes, char** bytes, u32* length)
    {
        const HANDLE input = ::GetStdHandle(STD_INPUT_HANDLE);
        auto* buffer = SArena_PushArrayRaw<char>(arena, maxBytes);
        u32 total = 0;
        for (;;)
        {
            if (total == maxBytes) return false;
            DWORD read = 0;
            if (!::ReadFile(input, buffer + total, maxBytes - total, &read, nullptr))
            {
                if (::GetLastError() != ERROR_BROKEN_PIPE) return false;
                break;
            }
            if (!read) break;
            total += read;
        }
        *bytes = buffer;
        *length = total;
        return true;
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

    namespace
    {
        bool IsEnvOverridden(const wchar_t* entry, const EnvVar* env, u32 envCount)
        {
            const wchar_t* eq = wcschr(entry, L'=');
            if (!eq || eq == entry) return false;
            const size_t keyLen = (size_t)(eq - entry);
            for (u32 i = 0; i < envCount; ++i)
            {
                if (!env[i].Name || !env[i].Value) continue;
                const wchar_t* name = reinterpret_cast<const wchar_t*>(env[i].Name);
                if (wcslen(name) == keyLen && _wcsnicmp(entry, name, keyLen) == 0) return true;
            }
            return false;
        }

        wchar_t* BuildEnvironmentBlock(SArena* arena, const EnvVar* env, u32 envCount)
        {
            if (!env || !envCount) return nullptr;
            size_t overrideChars = 0;
            for (u32 i = 0; i < envCount; ++i)
                if (env[i].Name && env[i].Value) overrideChars += SStr_Length(env[i].Name) + 1 + SStr_Length(env[i].Value) + 1;
            if (!overrideChars) return nullptr;

            LPWCH inherited = ::GetEnvironmentStringsW();
            size_t totalChars = overrideChars + 1;
            if (inherited)
            {
                for (const wchar_t* p = inherited; *p; )
                {
                    const size_t len = wcslen(p) + 1;
                    if (!IsEnvOverridden(p, env, envCount)) totalChars += len;
                    p += len;
                }
            }
            auto* block = SArena_PushArrayRaw<wchar_t>(arena, totalChars);
            wchar_t* dst = block;
            if (inherited)
            {
                for (const wchar_t* p = inherited; *p; )
                {
                    const size_t len = wcslen(p) + 1;
                    if (!IsEnvOverridden(p, env, envCount))
                    {
                        memcpy(dst, p, len * sizeof(wchar_t));
                        dst += len;
                    }
                    p += len;
                }
                ::FreeEnvironmentStringsW(inherited);
            }
            for (u32 i = 0; i < envCount; ++i)
            {
                if (!env[i].Name || !env[i].Value) continue;
                const u32 nameLen = SStr_Length(env[i].Name);
                const u32 valLen = SStr_Length(env[i].Value);
                memcpy(dst, env[i].Name, nameLen * sizeof(wchar_t));
                dst += nameLen;
                *dst++ = L'=';
                memcpy(dst, env[i].Value, (valLen + 1) * sizeof(wchar_t));
                dst += valLen + 1;
            }
            *dst = 0;
            return block;
        }
    }

    bool Launch(const SChar* const* arguments, u32 count, const SChar* outputPath, Process* process,
        const EnvVar* env, u32 envCount)
    {
        constexpr u32 c_lineCapacity = 32768;
        const SArenaTemp scratch = SArena_BeginScratch();
        auto* line = SArena_PushArrayRaw<wchar_t>(scratch.Arena, c_lineCapacity);
        u32 length = 0;
        line[0] = 0;
        for (u32 i = 0; i < count; ++i) AppendArgument(line, c_lineCapacity, &length, reinterpret_cast<const wchar_t*>(arguments[i]));
        wchar_t* environmentBlock = BuildEnvironmentBlock(scratch.Arena, env, envCount);

        SECURITY_ATTRIBUTES inherit = { sizeof(inherit), nullptr, TRUE };
        HANDLE output = CreateFileW(reinterpret_cast<const wchar_t*>(outputPath), FILE_APPEND_DATA | SYNCHRONIZE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
        bool launched = false;
        if (output != INVALID_HANDLE_VALUE && input != INVALID_HANDLE_VALUE)
        {
            // Only these handles are inherited, so the app never holds the caller's output pipe open.
            HANDLE handles[2] = { output, input };
            SIZE_T size = 0;
            InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
            auto* attributes = (LPPROC_THREAD_ATTRIBUTE_LIST)SArena_AllocRaw(scratch.Arena, size, 16);
            if (InitializeProcThreadAttributeList(attributes, 1, 0, &size))
            {
                if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof(handles),
                        nullptr, nullptr))
                {
                    STARTUPINFOEXW startup = {};
                    startup.StartupInfo.cb = sizeof(startup);
                    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
                    startup.StartupInfo.hStdInput = input;
                    startup.StartupInfo.hStdOutput = output;
                    startup.StartupInfo.hStdError = output;
                    startup.lpAttributeList = attributes;
                    // A crash must end the process rather than wait on an error dialog nobody sees.
                    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
                    PROCESS_INFORMATION information = {};
                    const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW
                        | (environmentBlock ? CREATE_UNICODE_ENVIRONMENT : 0);
                    launched = CreateProcessW(nullptr, line, nullptr, nullptr, TRUE, flags | CREATE_BREAKAWAY_FROM_JOB,
                        environmentBlock, nullptr, &startup.StartupInfo, &information) != FALSE;
                    if (!launched && GetLastError() == ERROR_ACCESS_DENIED)
                        launched = CreateProcessW(nullptr, line, nullptr, nullptr, TRUE, flags, environmentBlock, nullptr,
                            &startup.StartupInfo, &information) != FALSE;
                    if (launched)
                    {
                        CloseHandle(information.hThread);
                        process->Value = information.hProcess;
                        process->Id = information.dwProcessId;
                    }
                }
                DeleteProcThreadAttributeList(attributes);
            }
        }
        if (output != INVALID_HANDLE_VALUE) CloseHandle(output);
        if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
        SArena_EndScratch(scratch);
        return launched;
    }

    bool FindProcess(u64 id, Process* process)
    {
        HANDLE handle = ::OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)id);
        if (!handle) return false;
        process->Value = handle;
        process->Id = id;
        return true;
    }

    Result WaitForExit(Process process, u32 timeoutMs, int* exitCode)
    {
        const DWORD wait = WaitForSingleObject(process.Value, timeoutMs);
        if (wait == WAIT_TIMEOUT) return Result::Timeout;
        DWORD code;
        if (wait != WAIT_OBJECT_0 || !GetExitCodeProcess(process.Value, &code)) return Result::Error;
        *exitCode = (int)code;
        return Result::Success;
    }

    void Terminate(Process process) { if (process.Value) TerminateProcess(process.Value, 1); }

    void Release(Process* process)
    {
        if (process->Value) CloseHandle(process->Value);
        *process = {};
    }

    u64 CurrentProcessID() { return GetCurrentProcessId(); }

    bool FullPath(const SChar* path, SChar* out, u32 capacity)
    {
        const DWORD length = GetFullPathNameW((LPCWSTR)path, capacity, (LPWSTR)out, nullptr);
        return length && length < capacity;
    }

    bool ExecutablePath(SChar* out, u32 capacity)
    {
        const DWORD length = GetModuleFileNameW(nullptr, (LPWSTR)out, capacity);
        return length && length < capacity;
    }

    bool TempDirectory(SChar* out, u32 capacity)
    {
        DWORD length = GetTempPathW(capacity, (LPWSTR)out);
        if (!length || length >= capacity) return false;
        if (length > 3 && (out[length - 1] == u'\\' || out[length - 1] == u'/')) out[length - 1] = 0;
        return true;
    }

    bool NewestFile(const SChar* directory, const SChar* suffix, SChar* out, u32 capacity)
    {
        bool found = false;
        FILETIME newest = {};
        ForEachEntry(directory, [&](const SChar* path, const WIN32_FIND_DATAW& entry)
        {
            if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !EndsWith(entry.cFileName, suffix)) return;
            if (found && CompareFileTime(&entry.ftLastWriteTime, &newest) <= 0) return;
            newest = entry.ftLastWriteTime;
            found = SStr_Copy(out, capacity, path) == SStr_Length(path);
        });
        return found;
    }

    bool ListFiles(const SChar* directory, const SChar* suffix, bool recursive, SArena* arena, const SChar*** paths, u32* count)
    {
        *paths = nullptr;
        *count = 0;
        u32 capacity = 0;
        return AddFiles(directory, suffix, recursive, arena, paths, count, &capacity);
    }

    bool MarkExecutable(const SChar*) { return true; }

    bool RemoveTree(const SChar* directory)
    {
        ForEachEntry(directory, [](const SChar* path, const WIN32_FIND_DATAW& entry)
        {
            const DWORD attributes = entry.dwFileAttributes;
            if (attributes & FILE_ATTRIBUTE_READONLY) SetFileAttributesW((LPCWSTR)path, attributes & ~FILE_ATTRIBUTE_READONLY);
            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) RemoveTree(path);
            else if (attributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW((LPCWSTR)path);
            else DeleteFileW((LPCWSTR)path);
        });
        return RemoveDirectoryW((LPCWSTR)directory) != FALSE;
    }

    bool GetEnv(const SChar* name, SChar* out, u32 capacity)
    {
        if (!name || !out || !capacity) return false;
        const DWORD length = GetEnvironmentVariableW((LPCWSTR)name, (LPWSTR)out, capacity);
        if (!length || length >= capacity)
        {
            out[0] = 0;
            return false;
        }
        return true;
    }

    bool CurrentDirectory(SChar* out, u32 capacity)
    {
        if (!out || !capacity) return false;
        const DWORD length = GetCurrentDirectoryW(capacity, (LPWSTR)out);
        if (!length || length >= capacity)
        {
            out[0] = 0;
            return false;
        }
        return true;
    }

    bool HomeDirectory(SChar* out, u32 capacity)
    {
        if (!out || !capacity) return false;
        if (GetEnv(S("LOOPUI_HOME"), out, capacity)) return true;
        SChar base[1024];
        if (!GetEnv(S("LOCALAPPDATA"), base, 1024)) return false;
        return SStr_Format(out, capacity, S("%s\\loopui"), base) < capacity;
    }

    bool ListSubdirectories(const SChar* directory, SArena* arena, const SChar*** names, u32* count)
    {
        *names = nullptr;
        *count = 0;
        SChar pattern[1024];
        if (SStr_Format(pattern, S("%s\\*"), directory) >= 1024) return false;
        WIN32_FIND_DATAW entry = {};
        HANDLE search = FindFirstFileW((LPCWSTR)pattern, &entry);
        if (search == INVALID_HANDLE_VALUE) return false;
        u32 capacity = 0;
        do
        {
            const bool dot = entry.cFileName[0] == L'.' && (!entry.cFileName[1] || (entry.cFileName[1] == L'.' && !entry.cFileName[2]));
            if (dot || !(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (*count == capacity)
            {
                capacity = capacity ? capacity * 2 : 8;
                auto** grown = SArena_PushArrayRaw<const SChar*>(arena, capacity);
                if (*count) memcpy(grown, *names, (size_t)*count * sizeof(SChar*));
                *names = grown;
            }
            const u32 len = (u32)wcslen(entry.cFileName);
            auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)len + 1);
            memcpy(copy, entry.cFileName, ((size_t)len + 1) * sizeof(SChar));
            (*names)[(*count)++] = copy;
        } while (FindNextFileW(search, &entry));
        FindClose(search);
        return true;
    }

    bool RenameDirectory(const SChar* from, const SChar* to)
    {
        return MoveFileExW((LPCWSTR)from, (LPCWSTR)to, MOVEFILE_REPLACE_EXISTING) != FALSE;
    }

    bool CopyFileTo(const SChar* source, const SChar* destination)
    {
        return source && destination && ::CopyFileW((LPCWSTR)source, (LPCWSTR)destination, FALSE) != FALSE;
    }

    bool OpenLibrary(const SChar* path, Library* library)
    {
        if (!path || !library) return false;
        library->Value = nullptr;
        HMODULE module = ::LoadLibraryW((LPCWSTR)path);
        if (!module) return false;
        library->Value = module;
        return true;
    }

    void* FindSymbol(Library library, const char* name)
    {
        if (!library.Value || !name) return nullptr;
        return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(library.Value), name));
    }

    bool LibraryRange(Library library, void*, void** outBase, u64* outSize)
    {
        if (!library.Value || !outBase || !outSize) return false;
        const auto* base = static_cast<const u8*>(library.Value);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || !nt->OptionalHeader.SizeOfImage) return false;
        *outBase = library.Value;
        *outSize = nt->OptionalHeader.SizeOfImage;
        return true;
    }

    void CloseLibrary(Library* library)
    {
        if (!library || !library->Value) return;
        ::FreeLibrary(static_cast<HMODULE>(library->Value));
        library->Value = nullptr;
    }

    bool Sha256File(const SChar* path, SChar* hexOut, u32 capacity)
    {
        if (!path || !hexOut || capacity < 65) return false;
        hexOut[0] = 0;
        HANDLE file = CreateFileW((LPCWSTR)path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;

        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        bool ok = false;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0)
        {
            if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0)
            {
                u8 buffer[65536];
                DWORD read = 0;
                ok = true;
                while (ok && ReadFile(file, buffer, sizeof(buffer), &read, nullptr) && read > 0)
                {
                    if (BCryptHashData(hash, buffer, read, 0) < 0) ok = false;
                }
                u8 digest[32] = {};
                if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0)
                {
                    constexpr SChar c_hex[] = S("0123456789abcdef");
                    for (u32 i = 0; i < 32; ++i)
                    {
                        hexOut[i * 2] = c_hex[digest[i] >> 4];
                        hexOut[i * 2 + 1] = c_hex[digest[i] & 0xF];
                    }
                    hexOut[64] = 0;
                }
                else ok = false;
                BCryptDestroyHash(hash);
            }
            BCryptCloseAlgorithmProvider(alg, 0);
        }
        CloseHandle(file);
        return ok;
    }

    void ScanTree(const SChar* directory, const SChar* skip, bool (*accept)(const SChar* name), Tree* tree)
    {
        AddToTree(directory, skip, accept, tree);
    }

    void ScanFile(const SChar* path, Tree* tree)
    {
        WIN32_FILE_ATTRIBUTE_DATA info;
        if (!GetFileAttributesExW((LPCWSTR)path, GetFileExInfoStandard, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            return;
        const u64 modified = ((u64)info.ftLastWriteTime.dwHighDateTime << 32) | info.ftLastWriteTime.dwLowDateTime;
        const u64 size = ((u64)info.nFileSizeHigh << 32) | info.nFileSizeLow;
        RecordTreeFile(path, modified, size, tree);
    }

    u64 ModifiedTime(const SChar* path)
    {
        WIN32_FILE_ATTRIBUTE_DATA info;
        if (!GetFileAttributesExW((LPCWSTR)path, GetFileExInfoStandard, &info)) return 0;
        return ((u64)info.ftLastWriteTime.dwHighDateTime << 32) | info.ftLastWriteTime.dwLowDateTime;
    }

    bool SetModifiedTime(const SChar* path, u64 time)
    {
        HANDLE file = CreateFileW((LPCWSTR)path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        FILETIME written = { (DWORD)time, (DWORD)(time >> 32) };
        const bool set = SetFileTime(file, nullptr, nullptr, &written) != FALSE;
        CloseHandle(file);
        return set;
    }

    u64 FileTimeNow()
    {
        FILETIME now;
        GetSystemTimePreciseAsFileTime(&now);
        return ((u64)now.dwHighDateTime << 32) | now.dwLowDateTime;
    }

    bool ReadTail(const SChar* path, u32 maxBytes, SArena* arena, char** bytes, u32* length)
    {
        *bytes = nullptr;
        *length = 0;
        HANDLE file = CreateFileW((LPCWSTR)path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size = {};
        bool read = GetFileSizeEx(file, &size) != FALSE;
        if (read)
        {
            const u32 count = size.QuadPart > maxBytes ? maxBytes : (u32)size.QuadPart;
            LARGE_INTEGER offset;
            offset.QuadPart = size.QuadPart - count;
            *bytes = SArena_PushArrayRaw<char>(arena, (size_t)count + 1);
            DWORD transferred = 0;
            read = SetFilePointerEx(file, offset, nullptr, FILE_BEGIN)
                && (!count || ReadFile(file, *bytes, count, &transferred, nullptr));
            *length = transferred;
        }
        CloseHandle(file);
        return read;
    }

    bool ReadAt(const SChar* path, u64 offset, u32 maxBytes, SArena* arena, char** bytes, u32* length, u64* size)
    {
        *bytes = nullptr;
        *length = 0;
        *size = 0;
        HANDLE file = CreateFileW((LPCWSTR)path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER total = {};
        bool read = GetFileSizeEx(file, &total) != FALSE;
        if (read)
        {
            *size = (u64)total.QuadPart;
            const u64 available = *size > offset ? *size - offset : 0;
            const u32 count = available > maxBytes ? maxBytes : (u32)available;
            *bytes = SArena_PushArrayRaw<char>(arena, (size_t)count + 1);
            LARGE_INTEGER start;
            start.QuadPart = (LONGLONG)offset;
            DWORD transferred = 0;
            read = !count
                || (SetFilePointerEx(file, start, nullptr, FILE_BEGIN) && ReadFile(file, *bytes, count, &transferred, nullptr));
            *length = transferred;
        }
        CloseHandle(file);
        return read;
    }

    bool AppendFile(const SChar* path, const char* bytes, u32 length)
    {
        HANDLE file = CreateFileW((LPCWSTR)path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const bool ok = ::WriteFile(file, bytes, length, &written, nullptr) && written == length;
        CloseHandle(file);
        return ok;
    }

    bool OpenTerminal(const SChar* const* arguments, u32 count)
    {
        constexpr u32 c_lineCapacity = 32768;
        const SArenaTemp scratch = SArena_BeginScratch();
        auto* line = SArena_PushArrayRaw<wchar_t>(scratch.Arena, c_lineCapacity);
        u32 length = 0;
        line[0] = 0;
        for (u32 i = 0; i < count; ++i) AppendArgument(line, c_lineCapacity, &length, reinterpret_cast<const wchar_t*>(arguments[i]));
        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION information = {};
        bool launched = CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE | CREATE_BREAKAWAY_FROM_JOB,
            nullptr, nullptr, &startup, &information) != FALSE;
        if (!launched && GetLastError() == ERROR_ACCESS_DENIED)
            launched = CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr, &startup,
                &information) != FALSE;
        if (launched)
        {
            CloseHandle(information.hThread);
            CloseHandle(information.hProcess);
        }
        SArena_EndScratch(scratch);
        return launched;
    }

    bool OpenDetached(const SChar* const* arguments, u32 count)
    {
        constexpr u32 c_lineCapacity = 32768;
        const SArenaTemp scratch = SArena_BeginScratch();
        auto* line = SArena_PushArrayRaw<wchar_t>(scratch.Arena, c_lineCapacity);
        u32 length = 0;
        line[0] = 0;
        for (u32 i = 0; i < count; ++i) AppendArgument(line, c_lineCapacity, &length, reinterpret_cast<const wchar_t*>(arguments[i]));
        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION information = {};
        const DWORD flags = CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW;
        bool launched = CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, flags | CREATE_BREAKAWAY_FROM_JOB,
            nullptr, nullptr, &startup, &information) != FALSE;
        if (!launched && GetLastError() == ERROR_ACCESS_DENIED)
            launched = CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, flags, nullptr, nullptr, &startup,
                &information) != FALSE;
        if (launched)
        {
            CloseHandle(information.hThread);
            CloseHandle(information.hProcess);
        }
        SArena_EndScratch(scratch);
        return launched;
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

    bool EnableColors()
    {
        const HANDLE output = ::GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        return GetConsoleMode(output, &mode) && SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    void Symbolize(const SChar* module, u64 base, const u64* addresses, u32 count, SArena* arena, Symbol* symbols)
    {
        for (u32 i = 0; i < count; ++i) symbols[i] = {};

        struct SymbolInfo
        {
            ULONG SizeOfStruct, TypeIndex;
            ULONG64 Reserved[2];
            ULONG Index, Size;
            ULONG64 ModBase;
            ULONG Flags;
            ULONG64 Value, Address;
            ULONG Register, Scope, Tag, NameLen, MaxNameLen;
            WCHAR Name[1];
        };
        struct LineInfo
        {
            DWORD SizeOfStruct;
            PVOID Key;
            DWORD LineNumber;
            PWSTR FileName;
            DWORD64 Address;
        };
        constexpr DWORD c_options = 0x2 | 0x10 | 0x200 | 0x80000;

        static HMODULE library = ::LoadLibraryW(L"dbghelp.dll");
        if (!library) return;
        const auto setOptions = (DWORD(WINAPI*)(DWORD))::GetProcAddress(library, "SymSetOptions");
        const auto initialize = (BOOL(WINAPI*)(HANDLE, PCWSTR, BOOL))::GetProcAddress(library, "SymInitializeW");
        const auto loadModule =
            (DWORD64(WINAPI*)(HANDLE, HANDLE, PCWSTR, PCWSTR, DWORD64, DWORD, void*, DWORD))::GetProcAddress(library, "SymLoadModuleExW");
        const auto unloadModule = (BOOL(WINAPI*)(HANDLE, DWORD64))::GetProcAddress(library, "SymUnloadModule64");
        const auto fromAddress = (BOOL(WINAPI*)(HANDLE, DWORD64, DWORD64*, SymbolInfo*))::GetProcAddress(library, "SymFromAddrW");
        const auto lineFromAddress = (BOOL(WINAPI*)(HANDLE, DWORD64, DWORD*, LineInfo*))::GetProcAddress(library, "SymGetLineFromAddrW64");
        if (!setOptions || !initialize || !loadModule || !unloadModule || !fromAddress || !lineFromAddress) return;

        const HANDLE session = (HANDLE)(uintptr_t)0x57A1DE;
        static bool initialized = false;
        if (!initialized)
        {
            setOptions(c_options);
            if (!initialize(session, nullptr, FALSE)) return;
            initialized = true;
        }
        if (!loadModule(session, nullptr, ToWide(module), nullptr, base, 0, nullptr, 0)) return;

        constexpr u32 c_maxName = 1024;
        alignas(SymbolInfo) char storage[sizeof(SymbolInfo) + c_maxName * sizeof(WCHAR)];
        auto keep = [&](const wchar_t* text)
        {
            const u32 length = (u32)wcslen(text);
            auto* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
            memcpy(copy, text, ((size_t)length + 1) * sizeof(SChar));
            return (const SChar*)copy;
        };
        for (u32 i = 0; i < count; ++i)
        {
            auto* info = (SymbolInfo*)storage;
            memset(info, 0, sizeof(SymbolInfo));
            info->SizeOfStruct = sizeof(SymbolInfo);
            info->MaxNameLen = c_maxName;
            DWORD64 displacement = 0;
            if (fromAddress(session, addresses[i], &displacement, info) && info->Name[0]) symbols[i].Function = keep(info->Name);
            LineInfo line = {};
            line.SizeOfStruct = sizeof(line);
            DWORD column = 0;
            if (lineFromAddress(session, addresses[i], &column, &line) && line.FileName)
            {
                symbols[i].File = keep(line.FileName);
                symbols[i].Line = line.LineNumber;
            }
        }
        unloadModule(session, base);
    }

    void Pause(u32 milliseconds) { Sleep(milliseconds); }
}
