# Services

The runtime starts and stops these services. For signatures, run `loopui docs api <Name> --raw`
against a packaged SDK or a [locally generated reference](architecture.md#architecture-graph-loopui_arch).
See [Language and memory](language-and-memory.md) for strings, arrays and arena lifetimes.

## Threads, in one paragraph

Work that runs off the UI thread comes back to it as a call in a later frame. `Tasks::Submit` and
`Http::Start` must be called from a context's frame thread, in `Initialize`, `Begin`, `Build` or
`End`; from any other thread they stop the process. They capture that context's event queue, and the completion runs on
that thread before `App::Begin` of a later frame, so a completion may touch app state and UI
state freely. The work function, and HTTP's parse callback, run on a pool thread and must not.
Destroying a context drops its outstanding completions without running them. See
[Hosts and the runtime context](writing-an-app.md#hosts-and-the-context) for the event
queue itself and `EventQueue::Call`, which hands any other thread's work back the same way.

## HTTP

See `loopui docs api HTTP --raw` for `Http::Request`, `Http::Response`, `Http::Error`, and call
signatures. Native and scripted requests run `ParseCallback` on a worker, then `ResponseCallback`
on the context's thread in a later frame. Different requests can parse concurrently.
Both callbacks run on failure as well as success, so check
`response->Succeeded()` first. `Cancel` delivers `Error::Cancelled` once if the request is
still pending; it cannot replace a result already claimed. Destroying the context instead
suppresses outstanding callbacks and waits for any parse already in progress.

**Lifetime.** `Body` (`BodyLengthBytes` long, not terminated), `response->Arena`, everything a
parse callback allocated in it and every string `GetResponseHeader` returns are freed when
`ResponseCallback` returns. Copy what you keep. The request's own strings and body are copied
when `Start` returns, so they may be temporaries. `UserData` is passed through untouched to both
callbacks; whatever it points to must outlive the request.

**Limits.** Eight requests are in flight at once; `Start` returns `InvalidRequestId` for a ninth,
for a URL it can't read, for a header name holding a character a name can't, for a header value
holding a line break, for a Get with a body, or for a request whose URL, headers and body come to
more than 32 MB. A compressed body arrives decompressed, and
redirects are followed as the system follows them. On both platforms a request fails with
`Transport` once it goes 15 seconds without progress, at any stage: resolving the host, connecting,
sending, waiting for the answer or receiving it. A transfer that keeps making progress has no time
limit; call `Cancel` to stop one. `PreallocateResponseBytes` commits room for an expected
body up front, to save the growth on a large download. `response->Arena` has room for a parse
callback to decode and parse the largest body many times over.

**System settings.** Requests use the system's proxy settings, including PAC and WPAD, on both
platforms. On Windows, the user's Windows credentials are offered automatically only to intranet
hosts, as WinHTTP does by default, never to an arbitrary server that asks for them.

**Automation.** Under the [harness](harness.md#http-and-files), requests can be answered,
failed or held by the session instead of a server; `loopui test` sends none to the network.

**Logging.** A request that gets no usable answer is logged as a warning, and an error status as
info, by its URL up to the query string, which often carries keys. The body is never logged.

```cpp
#include "loopui/core/json.h"
#include "loopui/platform/http/http.h"

namespace
{
    SString g_quote; // made with SString_MakeGrowable in App::Initialize

    // A pool thread: decode the UTF-8 body and parse it, into the response's arena.
    void ParseQuote(Http::Response* response)
    {
        if (!response->Succeeded()) return;
        const char* utf8 = (const char*)response->Body;
        const u32 bytes = (u32)response->BodyLengthBytes;
        const u32 length = SStr_FromUtf8(utf8, bytes, nullptr, 0);
        SChar* text = SArena_PushArrayRaw<SChar>(response->Arena, (size_t)length + 1);
        SStr_FromUtf8(utf8, bytes, text, length);
        text[length] = 0;

        bool ok = false;
        auto* root = SArena_Push<Json::Value>(response->Arena);
        *root = Json::Parse(response->Arena, text, length, &ok);
        if (ok) response->Parsed.Data = root;
    }

    // A frame on the UI thread: copy out what outlives the response.
    void ShowQuote(Http::Response* response)
    {
        if (!response->Succeeded() || !response->Parsed.Data)
        {
            Log::Warn(S("Quote: request failed with status %u"), response->StatusCode);
            return;
        }
        const auto* root = (const Json::Value*)response->Parsed.Data;
        const SChar* quote = Json::AsString(Json::Get(root, S("text")));
        SString_Clear(g_quote);
        SString_InsertRange(g_quote, 0, quote, SStr_Length(quote));
    }
}

void FetchQuote()
{
    const Http::Header headers[] = { { S("Accept"), S("application/json") } };
    Http::Request request;
    request.Url = S("https://example.com/quote");
    request.Headers = headers;
    request.HeaderCount = 1;
    request.ParseCallback = ParseQuote;
    request.ResponseCallback = ShowQuote;
    if (Http::Start(request) == Http::InvalidRequestId) Log::Warn(S("Quote: request not started"));
}
```

`GetResponseHeader` matches a name case-insensitively and returns its value, or null. A header the
server sent more than once comes back as its values joined with `", "`, as RFC 9110 combines them,
on every platform. `Set-Cookie` values hold commas of their own, so they can't be split back
reliably.

## Background tasks

See `loopui docs api Tasks --raw` for `Tasks::Submit`, `SubmitDelayed`, `SubmitPeriodic`,
`Cancel` and `IsCanceled`. `work(context)` runs on a pool thread; `done(context)`
runs afterwards on the context's thread, in a frame. Either may be null. A delayed task waits
`delayMs` before it starts. A periodic task runs every `periodMs`, but the next run is scheduled
only after `done` returns, so a run and a completion never overlap. Under the harness, delays and
periods count frame time rather than real time, so a test steps through a 5 s delay in 300 frames,
or in one when nothing else is happening.

- **`context` must outlive the completion** for a one-shot task, and the `Cancel` call for a
  periodic one. Pass permanent or heap-like storage, never a frame-arena pointer or a local.
- **`Cancel`** stops future runs, waits for a run in progress to return, and drops a completion
  that hasn't run. A task may cancel itself: from its own `work`, `Cancel` returns at once and the
  task ends, with no completion, when `work` returns. Another caller cancelling the same handle
  still waits for `work` to return. From its own `done`, a periodic task stops repeating.
  A stale or invalid handle is ignored.
- **`IsCanceled()`**, called inside `work`, says whether the running task has been cancelled, so a
  long loop can stop early.
- **On exit**, the runtime cancels and drains every remaining task and in-flight HTTP parse
  callback **before** calling `App::Shutdown()`, so `App::Shutdown()` can safely release app-owned
  arenas and state without manually cancelling every `Tasks::Handle` first. Closing or reloading
  the app waits for `work` in progress: check `IsCanceled()` in a long one. A completion that
  hasn't run by then never runs, and calling `Cancel` inside `App::Shutdown()` on an already
  drained handle is a harmless no-op. The native HTTP shutdown timeout does not apply to app
  parsers. Neither a parser nor a worker should wait for another frame to finish its work.
- **During `App::Shutdown()`**, task submissions, HTTP requests and desktop requests return
  invalid handles or IDs, including during reload. Do not use `EventQueue::Call` from shutdown:
  there is no next frame. Late worker results are discarded.
- After two seconds the log identifies what shutdown is waiting for. All hosts continue
  waiting for app cleanup to finish.
- Up to 64 tasks can be dispatched at once. The harness can schedule up to 64 virtual timers
  without occupying dispatch slots until they are due. A full table, or a process that is shutting down,
  returns `Tasks::InvalidHandle`; check it with `Tasks::IsValid(handle)`.

```cpp
struct Scan { const SChar* Folder; u32 Found; };
Scan* g_scan; // in the permanent arena, so it outlives the task

void RunScan(void* context)    // pool thread: no UI calls here
{
    auto* scan = (Scan*)context;
    for (u32 i = 0; i < 1000 && !Tasks::IsCanceled(); i++) scan->Found++;
}

void ScanDone(void* context)   // UI thread, in a frame
{
    Log::Info(S("Found %u files"), ((Scan*)context)->Found);
}

// in Build or an action handler:
Tasks::Submit(RunScan, ScanDone, g_scan);
```

### Work the app runs itself

The [harness](harness.md#how-it-drives-the-app) waits for tasks and HTTP requests, but can't see the app's own
threads, child processes or sockets. Report that work with `Tasks::Begin` and `Tasks::End`, and
`wait` and `--wait` hold until its result is on screen, or name it in `work` when they time out:

```cpp
g_checkout = Tasks::Begin(S("git checkout"));      // frame thread

// on the app's own thread, when the command exits:
EventQueue::Call(queue, ShowCheckout, result);     // hand back the result first
Tasks::End(g_checkout);
```

- `Begin` runs on the context's frame thread and `End` on any thread. The name must stay valid until
  `End`; a literal does.
- Hand the result back before `End`. The work counts as finished in the frame that handles it, so a
  wait never settles between the two.
- `Cancel` drops the work at once. Work still open when the context closes is dropped too, and a late,
  repeated or invalid `End` is ignored.
- Up to 64 can be open at once, separately from tasks. Beyond that `Begin` returns
  `Tasks::InvalidHandle` and the harness doesn't wait for the extra work.
- Don't report work that never ends, such as a file watcher or an open connection.

## JSON

See `loopui docs api JSON --raw` for `Json::Value` and all `Parse`/`Serialize`/`Make*`/`Is*`/`As*`
signatures. Everything a parse or a `Make*` allocates lives in the arena passed to it, so a
document lasts as long as that arena.

**Parsing** takes UTF-16 text; decode UTF-8 from a file or a server with `SStr_FromUtf8` first. A
leading byte-order mark is skipped. A document that is malformed, empty, has anything after its
value, or nests deeper than 256 arrays and objects gives `Null` with `*outSuccess` false. Pass
`outSuccess`: a document that is just `null` parses to the same value.

**Reading:** every `Is*`/`Get`/`As*` reader accepts a null pointer (as `Get` returns for a missing
member) and returns its fallback, so nested lookups read in one expression:

```cpp
const u32 percent = Json::AsUInt(Json::Get(section, S("zoom")), 100);
const SChar* city = Json::AsString(Json::Get(Json::Get(root, S("address")), S("city")), S("Unknown"));
```

**Building:** `ArrayPush` and `ObjectSet` grow past their initial capacity, and `ObjectSet`
replaces existing keys. Values are copied in as they stand at the moment of insertion, so build
child arrays/objects fully before adding them to a parent.

**Writing:** `Serialize` returns terminated UTF-16 text in the arena (indented when `pretty`).
Numbers preserve round-trip double precision; NaN and infinities serialize as `null`. Convert with
`SStr_ToUtf8` before writing to a file.

## Desktop and clipboard

`Desktop::OpenFile`, `SaveFile`, `PickFolder` and `ShowMessage` present native dialogs owned by
this window. `OpenUrl`, `OpenPath` and `RevealPath` hand a target to the system; success means the
system accepted it, not that the other app finished. Use trusted destinations: opening a path can
launch a program. A save dialog selects a destination; it never writes the file.

```cpp
const SChar* extensions[] = { S("png"), S("jpg") };
const Desktop::FileFilter images = { S("Images"), extensions, 2 };
Desktop::OpenFile({ .Filters = &images, .FilterCount = 1 }, [](const Desktop::Result& result)
{
    if (result.Accepted()) Log::Info(S("Selected %s"), result.Paths[0]);
});
```

Submit from the context's frame thread. The service copies all options except `userData` and
serializes requests. An invalid ID means rejected (invalid options, no live context or 16 requests
already queued); no callback follows. Each accepted request completes once on a later frame before
`App::Begin`, unless the context is destroyed. Copy paths you keep **before the callback returns**.
`Desktop::Cancel(id)` returns false if the ID is unknown, already cancelled, completed, or the
native dismissal could not be queued. A dispatch failure leaves the request retryable. Cancellation
cannot undo an external action already dispatched.

Copied options, including filter and button arrays, are limited to 256 KiB. Each request reserves
1 MiB of address space (8 MiB for multiple selection), committed on demand. Native selections over
4096 paths or too large to fit in the request return `Failed`, never a truncated list.

Check `result.Outcome`: `Accepted`, `Cancelled`, `Failed` or `Unsupported`. A message returns the
zero-based `ButtonIndex` or `UINT32_MAX` for dismissal. A button with role `Cancel` returns its
index and `Cancelled`. Set `Host::Config::CloseRequested` to handle a window close instead of
quitting immediately; call `Host::RequestShutdown()` to confirm. Headless desktop requests return
`Unsupported`; offscreen tests can [script responses](harness.md) with `desktop`.

`Clipboard::SetText(text, length)` and `Clipboard::GetText(arena, &length)` use the system clipboard
in a window, isolated text storage offscreen and no clipboard headless. The length output is optional.

## Files

See `loopui docs api FileSystem --raw` for all `FileSystem::*` signatures. Paths are terminated
`SChar` strings, absolute or relative to the working directory. `GetDirectory`, `GetParent` and
`JoinPath(arena, directory, child)` allocate in the supplied arena. `GetFileName` and `GetExtension`
return pointers into the path; a missing extension returns null. `GetParent` returns null for a
root, including a Windows UNC share or extended-length volume root. Native filesystem limits apply.
`FileSystem::MaxPathLength` is the buffer size used for framework paths, not a picker limit. Every call returns false, 0 or an invalid `File` on failure and never stops the
process:

- `ReadEntireFile` reads exactly the file length measured at open and appends two zero bytes
  for UTF-8 or UTF-16 text. It fails on early EOF, insufficient arena space or a file larger
  than `maxBytes`. `ReadInto` reads to capacity or EOF. Both support files over 4 GiB and
  share access with writers.
- `Write` accepts a zero-byte write on an open file, including with a null data pointer.
- `WriteEntireFileAtomic` writes a temporary file in the same directory and renames it over
  `path`, so a crash never leaves a half-written file.
- `MakeDirectory` creates one directory (parents must exist). An existing directory succeeds,
  but a file at that path fails. `ResolveAppDataDirectory` creates `%APPDATA%\<appName>` (Windows)
  or `~/Library/Application Support/<appName>` (macOS).
- `RemoveFile` succeeds if the file is already absent and rejects directories, even empty ones.

Under the [offscreen harness](harness.md#http-and-files), `GetDirectory` returns folders under
the session's data directory instead of the user's, and the session can list what the app changed.
Each CLI session runs in its own app process. In a process hosting multiple contexts, folder
redirection and change tracking follow the currently bound context, even on worker threads.
Use separate processes if background file operations need independent sandboxes.

The app's own data directory is passed to `App::Initialize` as `appDataDirectory` (`Host::Config::AppDataDirectory`
when set, or the resolved directory otherwise). Keep app files there; `config.json` and the logs
already are.

## Settings

See `loopui docs api Settings --raw` for `Host::Settings::Section`, `RegisterSection`, `Save`,
and `RequestSaveAfterInitialization`. Call these on the context's frame thread. Settings are stored in one JSON
file, `config.json` in the app's data directory, where each subsystem owns a named section:

- **`RegisterSection`** calls `Load` straight away with the section as it was saved, or with
  null when the file or the section doesn't exist; the JSON readers' fallbacks give the defaults. Register
  in `App::Initialize`. Each name registers once: a second registration is logged and ignored. At
  most 16 sections are registered. `config` (theme, accent, motion) and `hotkeys` are the UI's own.
- **`Save`** asks every section's `Save` for its value and atomically writes the file now.
  Nothing saves on its own: call it when a setting changes. Calls made while a
  `Load` is running are ignored, so loading can use the same setters as the UI. A section's `Save`
  owns its whole object: a key inside it that `Save` doesn't write is dropped from the file.
- Window and surface material changes collect the sections on the frame thread
  but write the file in the background. While a write is in progress, only the latest pending
  snapshot is kept. Shutdown finishes the last save. An explicit `Save` supersedes queued writes.
- Sections in the file that nothing has registered yet are kept as they were, so a save made
  before a section registers doesn't lose it.
- A file that isn't valid JSON, isn't an object or is over 16 MB is moved aside as
  `config.unreadable.json` (then `config.unreadable-2.json`, …) with a warning in the log, and
  settings start from defaults. If it can't be moved, or the file can't be read at all (as when
  another program holds it), it is left where it is and saving is turned off so it isn't
  overwritten.
- **`RequestSaveAfterInitialization`**, from a `Load`, writes the file once `App::Initialize`
  returns, as when a section moved a value to a new name.

```cpp
struct Prefs { bool Compact = false; u32 Zoom = 100; };
Prefs g_prefs;

void LoadPrefs(const Json::Value* section, void*)
{
    g_prefs.Compact = Json::AsBool(Json::Get(section, S("compact")), false);
    g_prefs.Zoom = Json::AsUInt(Json::Get(section, S("zoom")), 100);
}

Json::Value SavePrefs(SArena* arena, void*)
{
    Json::Value section = Json::MakeObject(arena, 2);
    Json::ObjectSet(arena, &section, S("compact"), Json::MakeBool(g_prefs.Compact));
    Json::ObjectSet(arena, &section, S("zoom"), Json::MakeNumber(g_prefs.Zoom));
    return section;
}

// in App::Initialize:
Host::Settings::RegisterSection({ S("prefs"), LoadPrefs, SavePrefs, nullptr });

// when the user changes one:
g_prefs.Compact = true;
Host::Settings::Save();
```

On the frame thread, `Host::SetAppData(pointer)` and `Host::GetAppData<T>()` keep one pointer
of the app's own on the current context. Pass worker data explicitly instead of looking up
the context from a worker.
`Host::GetNativeWindowHandle()` returns the native OS window handle (`HWND` on Windows, `NSWindow*`
on macOS) for custom platform interop, or `nullptr` when
running headless or under the offscreen harness.

## Logging

```cpp
Log::Info(S("Loaded %u items from %s"), count, path);
Log::Warn(S("Sync took %.1f s"), seconds);
Log::Error(S("Couldn't open %s"), path);
```

Each line goes to `<name>.log` in the app's data directory, where `<name>` is
`Host::Config::LogName`, or `AppName` when that isn't set, in lower case. A debugger attached
to the process shows the lines too. The file is started afresh on each launch, and the last
launch's is kept as `<name>.old.log`. Logging works from any thread.

The `S("...")` forms take the `SStr_Format` conversions and check each argument against them:
`%s` takes a `const SChar*`, `%hs` a UTF-8 `const char*`, `%d`/`%u` an `int` or smaller, and
`%lld`, `%llu` or `%zu` a 64-bit value. A mismatch fails in a debug build and is marked in the
line in a release build. An `SString` doesn't compile; pass `SString_Cstr(s)`. The `const char*`
forms (`Log::Info("...")`) are plain unchecked `printf`.
