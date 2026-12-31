#include "loopui/pch.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/runtime/http_internal.h"
#include "loopui/host/host.h"
#include <stdio.h>
#include <string.h>

#if S_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#pragma comment(lib, "ws2_32.lib")
using Socket = SOCKET;
constexpr Socket c_noSocket = INVALID_SOCKET;
static void CloseSocket(Socket s) { closesocket(s); }
static void SleepMs(u32 ms) { Sleep(ms); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
constexpr Socket c_noSocket = -1;
static void CloseSocket(Socket s) { close(s); }
static void SleepMs(u32 ms) { usleep(ms * 1000); }
#endif

namespace
{
    constexpr u32 c_bodyBytes = 300000;
    constexpr u32 c_cancelRounds = 10;

    struct State
    {
        Socket Listener = c_noSocket;
        Socket Held = c_noSocket;
        Socket CancelSockets[c_cancelRounds] = {};
        u32 CancelSocketsCount = 0;
        u16 Port = 0;
        Socket OtherListener = c_noSocket;
        u16 OtherPort = 0;
        Http::RequestId Body = Http::InvalidRequestId;
        Http::RequestId CancelId = Http::InvalidRequestId;
        u32 CancelsStarted = 0;
        u32 CancelsCompleted = 0;
        bool CancelsAllCancelled = true;
        Http::RequestId Hang = Http::InvalidRequestId;
        u32 Frames = 0;
        bool Served = false;
        bool BodyChecked = false;
        bool BodyIntact = false;
        u32 MethodIndex = 0;
        Http::RequestId MethodId = Http::InvalidRequestId;
        bool MethodValidationChecked = false;
        bool MethodServed = false;
        bool MethodsOk = true;
        u32 RedirectIndex = 0;
        Http::RequestId RedirectId = Http::InvalidRequestId;
        bool RedirectSent = false;
        bool RedirectsOk = true;
        Http::RequestId ParseDrainId = Http::InvalidRequestId;
        bool ParseDrainServed = false;
        u32 ParseEntered = 0;
        u32 ParseFinished = 0;
        bool ParseDrainChecked = false;
        bool ParseDrainWaited = false;
        bool ParseDrainResponded = false;
        Http::RequestId ShutdownParseId = Http::InvalidRequestId;
        Http::RequestId ConcurrentId = Http::InvalidRequestId;
        SEvent ConcurrentReply = {};
        bool ConcurrentServed = false;
        bool ConcurrentDelivered = false;
        u32 ShutdownParseEntered = 0;
        u32 ShutdownParseFinished = 0;
        bool ShutdownWaited = false;
        bool HangResponded = false;
    };
    State g;

    struct MethodCase
    {
        Http::Method Method;
        const char* Prefix;
        const char* Body;
    };

    constexpr MethodCase c_methodCases[] = {
        { Http::Method::Put, "PUT /method ", "{\"ok\":true}" },
        { Http::Method::Patch, "PATCH /method ", "{\"ok\":true}" },
        { Http::Method::Delete, "DELETE /method ", "{\"ok\":true}" },
        { Http::Method::Delete, "DELETE /method ", nullptr },
    };
    constexpr u32 c_methodCaseCount = LoopUI::ArrayCount(c_methodCases);

    constexpr bool c_redirectsToOtherOrigin[] = { false, true };
    constexpr u32 c_redirectCaseCount = LoopUI::ArrayCount(c_redirectsToOtherOrigin);

    u8 BodyByte(u32 i) { return (u8)(i * 7 + (i >> 8)); }

    void SetBlocking(Socket s, bool blocking)
    {
#if S_PLATFORM_WINDOWS
        u_long nonBlocking = blocking ? 0 : 1;
        ioctlsocket(s, FIONBIO, &nonBlocking);
#else
        const int flags = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK);
#endif
    }

    bool SendAll(Socket s, const char* data, size_t length)
    {
        while (length)
        {
            const int sent = (int)send(s, data, (int)(length < (1 << 20) ? length : (1 << 20)), 0);
            if (sent <= 0) return false;
            data += sent;
            length -= (size_t)sent;
        }
        return true;
    }

    bool Listen(Socket* outListener, u16* outPort)
    {
#if S_PLATFORM_WINDOWS
        WSADATA data = {};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        int length = sizeof(sockaddr_in);
#else
        socklen_t length = sizeof(sockaddr_in);
#endif
        const Socket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        *outListener = listener;
        if (listener == c_noSocket) return false;
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        if (bind(listener, (sockaddr*)&address, sizeof(address)) != 0 || listen(listener, 4) != 0) return false;
        SetBlocking(listener, false);
        if (getsockname(listener, (sockaddr*)&address, &length) != 0) return false;
        *outPort = ntohs(address.sin_port);
        return true;
    }

    size_t ParseContentLength(const char* headers, size_t headerLength)
    {
        constexpr char c_name[] = "content-length:";
        constexpr size_t c_nameLength = sizeof(c_name) - 1;
        for (size_t i = 0; i + c_nameLength < headerLength; i++)
        {
            if (i > 0 && headers[i - 1] != '\n') continue;
            size_t j = 0;
            while (j < c_nameLength)
            {
                char c = headers[i + j];
                if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                if (c != c_name[j]) break;
                ++j;
            }
            if (j < c_nameLength) continue;
            const char* p = headers + i + c_nameLength;
            while (*p == ' ' || *p == '\t') ++p;
            size_t value = 0;
            while (*p >= '0' && *p <= '9') value = value * 10 + (size_t)(*p++ - '0');
            return value;
        }
        return 0;
    }

    void ReadRequest(Socket s, char* outHead = nullptr, size_t outHeadCap = 0, char* outBody = nullptr, size_t outBodyCap = 0)
    {
        SetBlocking(s, true);
        char request[4096];
        size_t have = 0;
        const char* sep = nullptr;
        while (have + 1 < sizeof(request))
        {
            const int received = (int)recv(s, request + have, (int)(sizeof(request) - 1 - have), 0);
            if (received <= 0) break;
            have += (size_t)received;
            request[have] = 0;
            sep = strstr(request, "\r\n\r\n");
            if (sep) break;
        }
        const size_t headerEnd = sep ? (size_t)(sep - request) + 4 : have;
        if (sep)
        {
            const size_t contentLength = ParseContentLength(request, headerEnd);
            size_t target = headerEnd + contentLength;
            if (target >= sizeof(request)) target = sizeof(request) - 1;
            while (have < target)
            {
                const int received = (int)recv(s, request + have, (int)(target - have), 0);
                if (received <= 0) break;
                have += (size_t)received;
                request[have] = 0;
            }
        }
        if (outHead && outHeadCap)
        {
            const size_t copy = headerEnd < outHeadCap - 1 ? headerEnd : outHeadCap - 1;
            memcpy(outHead, request, copy);
            outHead[copy] = 0;
        }
        if (outBody && outBodyCap)
        {
            const size_t bodyLength = have > headerEnd ? have - headerEnd : 0;
            const size_t copy = bodyLength < outBodyCap - 1 ? bodyLength : outBodyCap - 1;
            if (copy > 0) memcpy(outBody, request + headerEnd, copy);
            outBody[copy] = 0;
        }
    }

    void Serve(Socket s)
    {
        ReadRequest(s);
        char header[160];
        const int headerLength =
            snprintf(header, sizeof(header), "HTTP/1.1 200 OK\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", c_bodyBytes);
        static char body[c_bodyBytes];
        for (u32 i = 0; i < c_bodyBytes; i++) body[i] = (char)BodyByte(i);
        if (SendAll(s, header, (size_t)headerLength)) SendAll(s, body, c_bodyBytes);
        CloseSocket(s);
    }

    void BodyArrived(Http::Response* response)
    {
        g.BodyChecked = true;
        bool intact = response->Succeeded() && response->BodyLengthBytes == c_bodyBytes;
        for (u32 i = 0; intact && i < c_bodyBytes; i++) intact = response->Body[i] == BodyByte(i);
        g.BodyIntact = intact;
    }

    void CancelArrived(Http::Response* response)
    {
        const uintptr_t expectedTag = (uintptr_t)(0x200u + g.CancelsCompleted);
        ++g.CancelsCompleted;
        if (response->Error != Http::Error::Cancelled || (uintptr_t)response->UserData != expectedTag) g.CancelsAllCancelled = false;
    }

    void MethodParse(Http::Response* response)
    {
        const SChar* reply = Http::GetResponseHeader(response, S("x-reply"));
        if (reply && !SStr_Compare(reply, S("accepted"))) response->Parsed.Data = response->UserData;
    }

    void MethodArrived(Http::Response* response)
    {
        const uintptr_t expectedTag = (uintptr_t)(0x100u + g.MethodIndex);
        if (!response->Succeeded() || (uintptr_t)response->UserData != expectedTag || response->Parsed.Data != response->UserData)
            g.MethodsOk = false;
        g.MethodId = Http::InvalidRequestId;
        g.MethodServed = false;
        ++g.MethodIndex;
    }

    void StartRedirect()
    {
        SChar url[64];
        SStr_Format(url, S("http://127.0.0.1:%u/redirect"), (u32)g.Port);
        const Http::Header headers[] = {
            { S("Authorization"), S("Bearer secret-token") },
            { S("Cookie"), S("session=secret-cookie") },
            { S("X-Test"), S("ordinary") },
        };
        Http::Request request = {};
        request.Url = url;
        request.Headers = headers;
        request.HeaderCount = LoopUI::ArrayCount(headers);
        request.ResponseCallback = [](Http::Response* response)
        {
            if (!response->Succeeded() || !g.RedirectSent) g.RedirectsOk = false;
            g.RedirectId = Http::InvalidRequestId;
            g.RedirectSent = false;
            ++g.RedirectIndex;
        };
        g.RedirectId = Http::Start(request);
    }

    void ServeRedirect()
    {
        const bool otherOrigin = c_redirectsToOtherOrigin[g.RedirectIndex];
        const Socket s = accept(g.RedirectSent && otherOrigin ? g.OtherListener : g.Listener, nullptr, nullptr);
        if (s == c_noSocket) return;

        char head[1024] = {};
        ReadRequest(s, head, sizeof(head));
        char reply[192];
        if (!g.RedirectSent)
        {
            snprintf(reply, sizeof(reply),
                "HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:%u/target\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                (u32)(otherOrigin ? g.OtherPort : g.Port));
            g.RedirectSent = true;
        }
        else
        {
            const bool authorized = strstr(head, "secret-token") != nullptr;
            const bool cookie = strstr(head, "secret-cookie") != nullptr;
            if (strncmp(head, "GET /target ", 12) != 0 || !strstr(head, "ordinary\r\n")
                || authorized == otherOrigin || cookie == otherOrigin)
                g.RedirectsOk = false;
            snprintf(reply, sizeof(reply), "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        }
        SendAll(s, reply, strlen(reply));
        CloseSocket(s);
    }

    void HangResponded(Http::Response*) { g.HangResponded = true; }

    Http::RequestId Get(const SChar* path, Http::ResponseFn responded, void* userData = nullptr, Http::ParseFn parse = nullptr)
    {
        SChar url[64];
        SStr_Format(url, S("http://127.0.0.1:%u%s"), (u32)g.Port, path);
        Http::Request request = {};
        request.Url = url;
        request.ParseCallback = parse;
        request.ResponseCallback = responded;
        request.UserData = userData;
        return Http::Start(request);
    }

    bool ServeParseRequest()
    {
        const Socket s = accept(g.Listener, nullptr, nullptr);
        if (s == c_noSocket) return false;
        ReadRequest(s);
        const char* resp = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok";
        const bool sent = SendAll(s, resp, strlen(resp));
        CloseSocket(s);
        return sent;
    }

    void Begin()
    {
        ++g.Frames;
        if (g.Body == Http::InvalidRequestId) g.Body = Get(S("/body"), BodyArrived);
        if (!g.Served)
        {
            const Socket s = accept(g.Listener, nullptr, nullptr);
            if (s != c_noSocket)
            {
                g.Served = true;
                Serve(s);
            }
        }
        if (g.BodyChecked && !g.MethodValidationChecked)
        {
            g.MethodValidationChecked = true;
            SChar url[64];
            SStr_Format(url, S("http://127.0.0.1:%u/invalid"), (u32)g.Port);
            const auto expectRejected = [](const Http::Request& request)
            {
                if (const auto id = Http::Start(request))
                {
                    g.MethodsOk = false;
                    Http::Cancel(id);
                }
            };
            expectRejected({ .Url = url, .Body = "x", .BodyLengthBytes = 1 });
            expectRejected({ .Method = (Http::Method)99, .Url = url });
            const Http::Header badName = { S("Invalid Name"), S("x") };
            const Http::Header badValue = { S("X-Test"), S("one\r\ntwo") };
            expectRejected({ .Url = url, .Headers = &badName, .HeaderCount = 1 });
            expectRejected({ .Url = url, .Headers = &badValue, .HeaderCount = 1 });
        }
        if (g.BodyChecked && g.MethodIndex < c_methodCaseCount)
        {
            const MethodCase& testCase = c_methodCases[g.MethodIndex];
            if (g.MethodId == Http::InvalidRequestId)
            {
                SChar url[64];
                SStr_Format(url, S("http://127.0.0.1:%u/method"), (u32)g.Port);
                const Http::Header headers[] = { { S("X-First"), S("first-value") }, { S("X-Second"), S("second-value") } };
                Http::Request req = {};
                req.Method = testCase.Method;
                req.Url = url;
                req.Headers = headers;
                req.HeaderCount = 2;
                req.Body = testCase.Body;
                req.BodyLengthBytes = testCase.Body ? (u32)strlen(testCase.Body) : 0;
                req.PreallocateResponseBytes = 4096;
                req.UserData = (void*)(uintptr_t)(0x100u + g.MethodIndex);
                req.ParseCallback = MethodParse;
                req.ResponseCallback = MethodArrived;
                g.MethodId = Http::Start(req);
                if (g.MethodId == Http::InvalidRequestId)
                {
                    g.MethodsOk = false;
                    ++g.MethodIndex;
                }
            }
            if (g.MethodId != Http::InvalidRequestId && !g.MethodServed)
            {
                const Socket s = accept(g.Listener, nullptr, nullptr);
                if (s != c_noSocket)
                {
                    g.MethodServed = true;
                    char head[1024] = {};
                    char body[128] = {};
                    ReadRequest(s, head, sizeof(head), body, sizeof(body));
                    if (strncmp(head, testCase.Prefix, strlen(testCase.Prefix)) != 0
                        || !strstr(head, "first-value\r\n") || !strstr(head, "second-value\r\n")
                        || !strstr(head, "LoopUIHttpTests/1.0")
                        || strcmp(body, testCase.Body ? testCase.Body : "") != 0)
                        g.MethodsOk = false;
                    const char* resp = "HTTP/1.1 200 OK\r\nX-Reply: accepted\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    SendAll(s, resp, strlen(resp));
                    CloseSocket(s);
                }
            }
        }
        if (g.MethodIndex == c_methodCaseCount && g.RedirectIndex < c_redirectCaseCount)
        {
            if (!g.RedirectId) StartRedirect();
            ServeRedirect();
        }
        if (g.RedirectIndex == c_redirectCaseCount && g.CancelsCompleted < c_cancelRounds)
        {
            if (g.CancelId == Http::InvalidRequestId && g.CancelsStarted == g.CancelsCompleted)
            {
                g.CancelId = Get(S("/cancel"), CancelArrived, (void*)(uintptr_t)(0x200u + g.CancelsStarted));
                if (g.CancelId != Http::InvalidRequestId) ++g.CancelsStarted;
            }
            if (g.CancelId != Http::InvalidRequestId)
            {
                const Socket s = accept(g.Listener, nullptr, nullptr);
                if (s != c_noSocket)
                {
                    ReadRequest(s);
                    if (g.CancelSocketsCount < c_cancelRounds) g.CancelSockets[g.CancelSocketsCount++] = s;
                    else CloseSocket(s);
                    Http::Cancel(g.CancelId);
                    Http::Cancel(g.CancelId);
                    g.CancelId = Http::InvalidRequestId;
                }
            }
        }
        if (g.BodyChecked && g.CancelsCompleted == c_cancelRounds && !g.ParseDrainChecked)
        {
            if (g.ParseDrainId == Http::InvalidRequestId)
            {
                g.ParseDrainId = Get(S("/parse-drain"), [](Http::Response*) { g.ParseDrainResponded = true; }, nullptr, [](Http::Response*)
                {
                    SAtomicStore(&g.ParseEntered, 1);
                    SleepMs(40);
                    SAtomicStore(&g.ParseFinished, 1);
                });
            }
            if (g.ParseDrainId && !g.ParseDrainServed) g.ParseDrainServed = ServeParseRequest();
            if (SAtomicLoad(&g.ParseEntered) != 0)
            {
                Http::Internal::CancelQueue(EventQueue::Current());
                Http::Internal::Drain(EventQueue::Current());
                g.ParseDrainWaited = SAtomicLoad(&g.ParseFinished) != 0;
                g.ParseDrainChecked = true;
            }
        }
        if (g.BodyChecked && g.CancelsCompleted == c_cancelRounds && g.ParseDrainChecked && g.Hang == Http::InvalidRequestId)
            g.Hang = Get(S("/hang"), HangResponded);
        if (g.Hang != Http::InvalidRequestId && g.Held == c_noSocket) g.Held = accept(g.Listener, nullptr, nullptr);

        if (g.Held != c_noSocket && !g.ShutdownParseId)
        {
            g.ShutdownParseId = Get(S("/shutdown-parse"), HangResponded, nullptr, [](Http::Response*)
            {
                SAtomicStore(&g.ShutdownParseEntered, 1);
                g.ConcurrentDelivered = SEventWaitFor(&g.ConcurrentReply, 3000);
                SleepMs(Http::Internal::c_drainTimeoutMs + 250);
                SAtomicStore(&g.ShutdownParseFinished, 1);
            });
        }
        if (g.ShutdownParseId && !SAtomicLoad(&g.ShutdownParseEntered)) ServeParseRequest();
        else if (g.ShutdownParseId && !g.ConcurrentId)
        {
            g.ConcurrentId = Get(S("/concurrent"), [](Http::Response* response)
            {
                if (response->Succeeded()) SEventSignal(&g.ConcurrentReply);
                Host::RequestShutdown();
            });
        }
        if (g.ConcurrentId && !g.ConcurrentServed) g.ConcurrentServed = ServeParseRequest();
        if (g.Frames > 5000) Host::RequestShutdown();
        else UI::RequestNextFrame(UI::FrameReason::Animation);
    }
}

int RunHttpTests(const SChar* dataDir)
{
    g = {};
    if (!Listen(&g.Listener, &g.Port) || !Listen(&g.OtherListener, &g.OtherPort))
    {
        printf("FAIL Http: could not listen on loopback\n");
        return 1;
    }

    Host::Config config = {};
    config.AppName = S("LoopUIHttpTests");
    config.AppDataDirectory = dataDir;
    config.Begin = Begin;
    config.Shutdown = [] { g.ShutdownWaited = SAtomicLoad(&g.ShutdownParseFinished) != 0; };
    const int result = Host::RunHeadless(config);

    for (u32 i = 0; i < g.CancelSocketsCount; i++) CloseSocket(g.CancelSockets[i]);
    if (g.Held != c_noSocket) CloseSocket(g.Held);
    CloseSocket(g.Listener);
    CloseSocket(g.OtherListener);
    SleepMs(500);

    const bool bodyPassed = g.BodyChecked && g.BodyIntact;
    const bool methodsPassed = g.MethodIndex == c_methodCaseCount && g.MethodsOk;
    const bool redirectsPassed = g.RedirectIndex == c_redirectCaseCount && g.RedirectsOk;
    const bool cancelPassed = g.CancelsStarted == c_cancelRounds && g.CancelsCompleted == c_cancelRounds && g.CancelsAllCancelled;
    const bool parseDrainPassed = g.ParseDrainChecked && g.ParseDrainWaited && !g.ParseDrainResponded;
    SChar path[FileSystem::MaxPathLength];
    char log[16384] = {}, expected[96];
    snprintf(expected, sizeof(expected), "Shutdown still waiting after 2 seconds: HTTP parser (id %u)", g.ShutdownParseId.Value);
    const bool warned = FileSystem::JoinPath(dataDir, S("loopuihttptests.log"), path, FileSystem::MaxPathLength)
        && FileSystem::ReadInto(path, log, sizeof(log) - 1) && strstr(log, expected);
    const bool shutdownPassed = g.Hang && g.Held != c_noSocket && !g.HangResponded && g.ShutdownWaited && warned
        && !strstr(log, "HTTP: requests were still running at shutdown");
    printf("%s Http: a %u-byte body arrives whole (checked %d, intact %d)\n", bodyPassed ? "pass" : "FAIL", c_bodyBytes, g.BodyChecked,
        g.BodyIntact);
    printf("%s Http: PUT/PATCH/DELETE and UserData round-trip (done %u/%u, ok %d)\n", methodsPassed ? "pass" : "FAIL", g.MethodIndex,
        c_methodCaseCount, g.MethodsOk);
    printf("%s Http: redirects keep credentials on the same origin only (done %u/%u, ok %d)\n", redirectsPassed ? "pass" : "FAIL",
        g.RedirectIndex, c_redirectCaseCount, g.RedirectsOk);
    printf("%s Http: %u cancelled requests complete and release slots (started %u, completed %u, cancelled %d)\n",
        cancelPassed ? "pass" : "FAIL", c_cancelRounds, g.CancelsStarted, g.CancelsCompleted, g.CancelsAllCancelled);
    printf("%s Http: context teardown drains in-flight ParseCallback (checked %d, waited %d, responded %d)\n",
        parseDrainPassed ? "pass" : "FAIL", g.ParseDrainChecked, g.ParseDrainWaited, g.ParseDrainResponded);
    printf("%s Http: shutdown with a pending request and slow parser (result %d, connected %d, responded %d, waited %d, warned %d)\n",
        shutdownPassed && result == 0 ? "pass" : "FAIL", result, g.Held != c_noSocket, g.HangResponded, g.ShutdownWaited, warned);
    printf("%s Http: a second response can arrive during parsing\n", g.ConcurrentDelivered ? "pass" : "FAIL");
    return result == 0 && bodyPassed && methodsPassed && redirectsPassed && cancelPassed && parseDrainPassed && shutdownPassed
        && g.ConcurrentDelivered ? 0 : 1;
}
