#include "loopui/pch.h"
#include "loopui/platform/http/http.h"
#include "loopui/runtime/hosts.h"
#include "loopui/runtime/runtime.h"
#include <stdio.h>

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
    struct State
    {
        Socket Listener = c_noSocket;
        Socket Accepted = c_noSocket;
        u16 Port = 0;
        Http::RequestId Request = Http::InvalidRequestId;
        u32 Frames = 0;
        bool Responded = false;
    };
    State g;

    // Listens on loopback and never answers, so a request stays in flight until shutdown.
    bool Listen()
    {
#if S_PLATFORM_WINDOWS
        WSADATA data = {};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
#endif
        g.Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (g.Listener == c_noSocket) return false;
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        if (bind(g.Listener, (sockaddr*)&address, sizeof(address)) != 0 || listen(g.Listener, 4) != 0) return false;
#if S_PLATFORM_WINDOWS
        int length = sizeof(address);
        u_long nonBlocking = 1;
        ioctlsocket(g.Listener, FIONBIO, &nonBlocking);
#else
        socklen_t length = sizeof(address);
        fcntl(g.Listener, F_SETFL, fcntl(g.Listener, F_GETFL, 0) | O_NONBLOCK);
#endif
        if (getsockname(g.Listener, (sockaddr*)&address, &length) != 0) return false;
        g.Port = ntohs(address.sin_port);
        return true;
    }

    void Responded(Http::Response*) { g.Responded = true; }

    void Begin()
    {
        ++g.Frames;
        if (g.Request == Http::InvalidRequestId)
        {
            SChar url[64];
            SStr_Format(url, S("http://127.0.0.1:%u/"), (u32)g.Port);
            Http::Request request = {};
            request.Url = url;
            request.ResponseCallback = Responded;
            g.Request = Http::Start(request);
        }
        if (g.Accepted == c_noSocket) g.Accepted = accept(g.Listener, nullptr, nullptr);

        // The request has reached the server, which won't answer: shut down with it in flight.
        if (g.Accepted != c_noSocket || g.Frames > 2500) Runtime::RequestShutdown();
        else Runtime::RequestNextFrame(Runtime::FrameReason::Animation);
    }
}

int main(int, char**)
{
    if (!Listen())
    {
        printf("FAIL Http: could not listen on loopback\n");
        return 1;
    }

    Runtime::Config config = {};
    config.AppName = S("LoopUIHttpTests");
    config.AppDataDirectory = S("http-test-data");
    config.Begin = Begin;
    const int result = Runtime::RunHeadless(config);

    // The server goes away after shutdown. The platform's callbacks for the dropped connection
    // must find nothing of HTTP's left to touch.
    if (g.Accepted != c_noSocket) CloseSocket(g.Accepted);
    CloseSocket(g.Listener);
    SleepMs(500);

    const bool passed = result == 0 && g.Request != Http::InvalidRequestId && g.Accepted != c_noSocket && !g.Responded;
    printf("%s Http: shutdown with a request in flight (result %d, started %d, connected %d, responded %d)\n", passed ? "pass" : "FAIL",
        result, g.Request != Http::InvalidRequestId, g.Accepted != c_noSocket, g.Responded);
    return passed ? 0 : 1;
}
