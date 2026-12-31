# Services

For signatures, run `loopui docs <Name> --raw`. For strings and arenas, see
[Language and memory](language-and-memory.md).

## Threads

Start tasks, HTTP requests and desktop requests from the context's frame thread: in `Initialize`,
`Begin`, `Build` or `End`. From any other thread they stop the process.

- **Work functions and HTTP parse callbacks run on a pool thread.** They must not touch UI or app state.
- **Completions run on the frame thread**, before `App::Begin` of a later frame.
- **On shutdown or reload**, the runtime cancels and waits for everything before `App::Shutdown`, so
  you can release your arenas there. Completions that haven't run are dropped, and new work is
  rejected. Don't make a worker wait for another frame.

To hand back work from your own threads, use
[`EventQueue::Call`](writing-an-app.md#hosts-and-the-context).

## HTTP

```cpp
namespace
{
    SString g_quote; // SString_MakeGrowable in App::Initialize

    void ParseQuote(Http::Response* response) // pool thread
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

    void ShowQuote(Http::Response* response) // frame thread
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

- **Both callbacks run on failure too.** Check `response->Succeeded()` first.
- **Everything in the response is freed when `ResponseCallback` returns:** `Body` (not terminated),
  `Arena`, parsed data and header strings. Copy what you keep.
- The request's strings and body are copied by `Start`. `UserData` must outlive the request.
- `Start` returns `InvalidRequestId` when eight requests are in flight, the URL or a header is
  invalid, a Get has a body, or the request is over 32 MB.
- A request fails with `Transport` after 15 seconds without progress. There is no total time limit.
- Response bodies are limited to 32 MB.
- `Cancel` delivers `Error::Cancelled` once if the request is still pending.
- `GetResponseHeader` ignores case and joins repeated headers with `", "`.
- `PreallocateResponseBytes` reserves room for a large body up front.
- Requests use the system's proxy settings. Bodies arrive decompressed.
- Redirects are followed. A redirect to another scheme, host or port drops `Authorization`, `Cookie` and
  `Proxy-Authorization`; every other header is sent on, so don't put secrets in custom headers.
- The harness can [script responses](harness.md#http-and-files); `loopui test` never uses the network.

## Background tasks

```cpp
struct Scan { const SChar* Folder; u32 Found; };
Scan* g_scan; // in the permanent arena

void RunScan(void* context) // pool thread
{
    auto* scan = (Scan*)context;
    for (u32 i = 0; i < 1000 && !Tasks::IsCanceled(); i++) scan->Found++;
}

void ScanDone(void* context) // frame thread
{
    Log::Info(S("Found %u files"), ((Scan*)context)->Found);
}

Tasks::Submit(RunScan, ScanDone, g_scan);
```

- `SubmitDelayed` waits first. `SubmitPeriodic` repeats, scheduling the next run after `done` returns.
  Either function may be null.
- **`context` must outlive the completion**, or the `Cancel` call for a periodic task. Never pass a
  local or a frame-arena pointer.
- `Cancel` stops future runs, waits for the current one and drops its completion. A task can cancel
  itself. An old handle is ignored.
- Check `Tasks::IsCanceled()` in long work so closing the app doesn't wait for it.
- Up to 64 tasks run at once. Beyond that `Submit` returns `Tasks::InvalidHandle`; check with
  `Tasks::IsValid(handle)`.
- Under the harness, delays and periods follow frame time.

### Work the app runs itself

The harness waits for tasks and HTTP, but can't see your own threads, child processes or sockets. Report
that work so [`--wait` and `wait`](harness.md#waiting) hold for it:

```cpp
g_checkout = Tasks::Begin(S("git checkout")); // frame thread

EventQueue::Call(queue, ShowCheckout, result); // any thread: hand back the result first
Tasks::End(g_checkout);
```

- The name must stay valid until `End`.
- Up to 64 can be open at once. Beyond that the harness doesn't wait for the extra work.
- `Cancel` drops the work at once. A late or repeated `End` is ignored.
- Don't report work that never ends, such as a file watcher.

## JSON

Everything a parse or `Make*` allocates lives in the arena you pass.

- **Parse** takes UTF-16; convert UTF-8 with `SStr_FromUtf8` first. Pass `outSuccess`: a failed parse
  and a document that is just `null` give the same value. Nesting is limited to 256 levels.
- **Read** with `Is*`, `Get` and `As*`, which accept null and return a fallback:

  ```cpp
  const SChar* city = Json::AsString(Json::Get(Json::Get(root, S("address")), S("city")), S("Unknown"));
  ```

- **Build** children before adding them to a parent: `ArrayPush` and `ObjectSet` copy the value as it is.
  `ObjectSet` replaces an existing key.
- **Write** with `Serialize`, then `SStr_ToUtf8` before saving. NaN and infinities become `null`.

## Desktop and clipboard

```cpp
const SChar* extensions[] = { S("png"), S("jpg") };
const Desktop::FileFilter images = { S("Images"), extensions, 2 };
Desktop::OpenFile({ .Filters = &images, .FilterCount = 1 }, [](const Desktop::Result& result)
{
    if (result.Accepted()) Log::Info(S("Selected %s"), result.Paths[0]);
});
```

- `OpenFile`, `SaveFile`, `PickFolder` and `ShowMessage` show native dialogs. `SaveFile` only picks
  a path.
- `OpenUrl`, `OpenPath` and `RevealPath` hand a target to the system. Only pass trusted ones: opening a
  path can run a program.
- Each accepted request completes once, in a later frame. **Copy paths before the callback returns.**
- An invalid ID means rejected: bad options, no context, or 16 requests already queued.
- `Outcome` is `Accepted`, `Cancelled`, `Failed` or `Unsupported` (headless). A message also returns
  `ButtonIndex`, or `UINT32_MAX` when dismissed.
- Options are limited to 256 KiB and a selection to 4096 paths.
- Offscreen, script answers with the harness's [`desktop` command](harness.md).

`Clipboard::SetText(text, length)` and `Clipboard::GetText(arena, &length)` use the system clipboard in a
window and a private one offscreen. There is none headless.

## Files

`FileSystem` calls return false, 0, null or an invalid `File` on failure.

- `ReadEntireFile` appends two zero bytes, so the data is terminated as UTF-8 or UTF-16. It fails
  when the file is larger than `maxBytes`.
- `WriteEntireFileAtomic` never leaves a half-written file.
- `MakeDirectory` needs the parent to exist and succeeds if the directory already does.
- `RemoveFile` succeeds if the file is already gone and rejects directories.
- `GetFileName` and `GetExtension` point into the path you pass.

Keep app files in the `appDataDirectory` passed to `App::Initialize`: `%APPDATA%\<AppName>` or
`~/Library/Application Support/<AppName>`. Offscreen, that directory and the user's folders are
[redirected to the session](harness.md#http-and-files).

## Settings

Settings live in `config.json` in the app's data directory. Each subsystem owns a named section.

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

Host::Settings::RegisterSection({ S("prefs"), LoadPrefs, SavePrefs, nullptr }); // App::Initialize

g_prefs.Compact = true; // when the user changes it
Host::Settings::Save();
```

- `RegisterSection` calls `Load` at once, with null when nothing is saved. Up to 16 sections; `config`
  and `hotkeys` belong to the UI.
- **Nothing saves on its own.** Call `Save` when a setting changes. Calls made during a `Load` are
  ignored, so loading can use the same setters as the UI.
- A section's `Save` writes the whole section; keys it leaves out are dropped.
- `RequestSaveAfterInitialization`, called from a `Load`, saves once `App::Initialize` returns.
- An unreadable `config.json` is moved aside as `config.unreadable.json` and settings start from
  defaults. If it can't be moved, saving is turned off.

## Logging

```cpp
Log::Info(S("Loaded %u items from %s"), count, path);
Log::Warn(S("Sync took %.1f s"), seconds);
Log::Error(S("Couldn't open %s"), path);
```

Lines go to `<name>.log` in the app's data directory, named after `Host::Config::LogName` or `AppName`
in lower case. The previous launch's log is `<name>.old.log`. Logging works from any thread.

The `S("...")` forms use the checked [format conversions](language-and-memory.md#strings). The
`const char*` forms are plain `printf`.
