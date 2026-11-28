#include "loopui/pch.h"
#include "loopui/platform/http/http.h"
#include "loopui/runtime/hosts.h"
#include "loopui/runtime/runtime.h"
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
        bool HangResponded = false;
    };
    State g;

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

    // Listens on loopback without blocking, to answer one request and hold the next unanswered.
    bool Listen()
    {
#if S_PLATFORM_WINDOWS
        WSADATA data = {};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        int length = sizeof(sockaddr_in);
#else
        socklen_t length = sizeof(sockaddr_in);
#endif
        g.Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (g.Listener == c_noSocket) return false;
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        if (bind(g.Listener, (sockaddr*)&address, sizeof(address)) != 0 || listen(g.Listener, 4) != 0) return false;
        SetBlocking(g.Listener, false);
        if (getsockname(g.Listener, (sockaddr*)&address, &length) != 0) return false;
        g.Port = ntohs(address.sin_port);
        return true;
    }

    // Reads a request's headers, so the client has sent the request on this connection.
    void ReadRequest(Socket s)
    {
        SetBlocking(s, true);
        char request[4096];
        size_t have = 0;
        while (have + 1 < sizeof(request))
        {
            const int received = (int)recv(s, request + have, (int)(sizeof(request) - 1 - have), 0);
            if (received <= 0) break;
            have += (size_t)received;
            request[have] = 0;
            if (strstr(request, "\r\n\r\n")) break;
        }
    }

    // Reads the request's headers, then answers with a body of a known pattern and closes.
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
        ++g.CancelsCompleted;
        if (response->Error != Http::Error::Cancelled) g.CancelsAllCancelled = false;
    }

    void HangResponded(Http::Response*) { g.HangResponded = true; }

    Http::RequestId Get(const SChar* path, Http::ResponseFn responded)
    {
        SChar url[64];
        SStr_Format(url, S("http://127.0.0.1:%u%s"), (u32)g.Port, path);
        Http::Request request = {};
        request.Url = url;
        request.ResponseCallback = responded;
        return Http::Start(request);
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
        // Cancel more requests than the 8 request slots: every cancellation must invoke its callback
        // and return its slot instead of leaking it.
        if (g.BodyChecked && g.CancelsCompleted < c_cancelRounds)
        {
            if (g.CancelId == Http::InvalidRequestId && g.CancelsStarted == g.CancelsCompleted)
            {
                g.CancelId = Get(S("/cancel"), CancelArrived);
                if (g.CancelId != Http::InvalidRequestId) ++g.CancelsStarted;
            }
            if (g.CancelId != Http::InvalidRequestId)
            {
                const Socket s = accept(g.Listener, nullptr, nullptr);
                if (s != c_noSocket)
                {
                    // Cancel only once the request has arrived. A connection cancelled before the
                    // request is sent stays idle, and WinHTTP would reuse it for the next request,
                    // which then never reaches accept.
                    ReadRequest(s);
                    if (g.CancelSocketsCount < c_cancelRounds) g.CancelSockets[g.CancelSocketsCount++] = s;
                    else CloseSocket(s);
                    Http::Cancel(g.CancelId);
                    g.CancelId = Http::InvalidRequestId;
                }
            }
        }
        if (g.BodyChecked && g.CancelsCompleted == c_cancelRounds && g.Hang == Http::InvalidRequestId)
            g.Hang = Get(S("/hang"), HangResponded);
        if (g.Hang != Http::InvalidRequestId && g.Held == c_noSocket) g.Held = accept(g.Listener, nullptr, nullptr);

        // The final request has reached the server, which won't answer: shut down with it in flight.
        if (g.Held != c_noSocket || g.Frames > 5000) Runtime::RequestShutdown();
        else Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
    }
}

int RunHttpTests(const SChar* dataDir)
{
    g = {};
    if (!Listen())
    {
        printf("FAIL Http: could not listen on loopback\n");
        return 1;
    }

    Runtime::Config config = {};
    config.AppName = S("LoopUIHttpTests");
    config.AppDataDirectory = dataDir;
    config.Begin = Begin;
    const int result = Runtime::RunHeadless(config);

    // The server goes away after shutdown. The platform's callbacks for the dropped connection
    // must find nothing of HTTP's left to touch.
    for (u32 i = 0; i < g.CancelSocketsCount; i++) CloseSocket(g.CancelSockets[i]);
    if (g.Held != c_noSocket) CloseSocket(g.Held);
    CloseSocket(g.Listener);
    SleepMs(500);

    const bool bodyPassed = g.BodyChecked && g.BodyIntact;
    const bool cancelPassed = g.CancelsStarted == c_cancelRounds && g.CancelsCompleted == c_cancelRounds && g.CancelsAllCancelled;
    const bool shutdownPassed = g.Hang != Http::InvalidRequestId && g.Held != c_noSocket && !g.HangResponded;
    printf("%s Http: a %u-byte body arrives whole (checked %d, intact %d)\n", bodyPassed ? "pass" : "FAIL", c_bodyBytes, g.BodyChecked,
        g.BodyIntact);
    printf("%s Http: %u cancelled requests complete and release slots (started %u, completed %u, cancelled %d)\n",
        cancelPassed ? "pass" : "FAIL", c_cancelRounds, g.CancelsStarted, g.CancelsCompleted, g.CancelsAllCancelled);
    printf("%s Http: shutdown with a request in flight (result %d, started %d, connected %d, responded %d)\n",
        shutdownPassed && result == 0 ? "pass" : "FAIL", result, g.Hang != Http::InvalidRequestId, g.Held != c_noSocket, g.HangResponded);
    return result == 0 && bodyPassed && cancelPassed && shutdownPassed ? 0 : 1;
}
