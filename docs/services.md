# Services

The services an app uses besides the UI: HTTP, background tasks, JSON, files, settings and
logging, plus the core containers they hand back. The runtime starts and stops every one of
them, so an app never calls an `Initialize` or `Shutdown` here.

| Service | Header | Namespace |
|---|---|---|
| [HTTP](#http) | `loopui/platform/http/http.h` | `Http` |
| [Background tasks](#background-tasks) | `loopui/platform/tasks/tasks.h` | `Tasks` |
| [JSON](#json) | `loopui/core/json.h` | `Json` |
| [Files](#files) | `loopui/platform/filesystem/filesystem.h` | `FileSystem` |
| [Settings](#settings) | `loopui/runtime/settings.h` | `Runtime::Settings` |
| [Logging](#logging) | `loopui/platform/logging/logger.h` | `Log` |
| [Strings and arrays](#strings-and-arrays) | `loopui/core/types/sstring.h`, `sarray.h`, `schar.h` | — |

## Threads, in one paragraph

Work that runs off the UI thread comes back to it as a call in a later frame. `Tasks::Submit` and
`Http::Start` must be called from a context's frame thread, in `Initialize`, `Begin`, `Build` or
`End`; from any other thread they stop the process. They capture that context's event queue, and the completion runs on
that thread before `App::Begin` of a later frame, so a completion may touch app state and UI
state freely. The work function, and HTTP's parse callback, run on a pool thread and must not.
Destroying a context drops its outstanding completions without running them. See
[Hosts and the runtime context](writing-an-app.md#hosts-and-the-runtime-context) for the event
queue itself and `Runtime::EventQueue::Call`, which hands any other thread's work back the same way.

## HTTP

```cpp
Http::RequestId Http::Start(const Http::Request& request);
void Http::Cancel(Http::RequestId id);
const SChar* Http::GetResponseHeader(Http::Response* response, const SChar* name);
u32 Http::InFlight(Runtime::EventQueue::Queue* queue);
```

A `Request` names a `Method` (`Get` or `Post`), a `Url` (`http://` or `https://`), optional
`Headers` with `HeaderCount`, an optional `Body` with `BodyLengthBytes` (Post only), and two
callbacks:

| Callback | Runs on | Use it to |
|---|---|---|
| `ParseCallback` (optional) | A pool thread | Turn the body into app data: decode, parse JSON, build arrays. Store the result in `response->Parsed`. |
| `ResponseCallback` | The context's thread, in a frame | Read `Parsed` and update the app. |

Every started request completes exactly once. Both callbacks run for a failure as well as a
success, so each checks `response->Succeeded()` first. `Error` says what went wrong:

| `Error` | Meaning |
|---|---|
| `None` | A 2xx response. `StatusCode` holds it. |
| `HttpStatus` | The server answered with a status outside 2xx. `StatusCode` and `Body` hold its answer. |
| `Transport` | No answer: DNS, connection, TLS or a timeout. `Platform` holds the system's code. |
| `InvalidResponse` | The answer couldn't be read, or its body passed 32 MB. |
| `Cancelled` | `Cancel` was called first. |

**Lifetime.** `Body` (`BodyLengthBytes` long, not terminated), `response->Arena`, everything a
parse callback allocated in it and every string `GetResponseHeader` returns are freed when
`ResponseCallback` returns. Copy what you keep. The request's own strings and body are copied
when `Start` returns, so they may be temporaries.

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
        SChar* text = (SChar*)SArena_Alloc(response->Arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
        SStr_FromUtf8(utf8, bytes, text, length);
        text[length] = 0;

        bool ok = false;
        auto* root = (Json::Value*)SArena_Alloc(response->Arena, sizeof(Json::Value), alignof(Json::Value));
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

```cpp
Tasks::Handle Tasks::Submit(Tasks::Fn work, Tasks::CompletionFn done, void* context);
Tasks::Handle Tasks::SubmitDelayed(Tasks::Fn work, Tasks::CompletionFn done, void* context, u32 delayMs);
Tasks::Handle Tasks::SubmitPeriodic(Tasks::Fn work, Tasks::CompletionFn done, void* context, u32 periodMs);
void Tasks::Cancel(Tasks::Handle handle);
bool Tasks::IsCanceled();
u32 Tasks::InFlight(Runtime::EventQueue::Queue* queue);
```

`work(context)` runs on a pool thread; `done(context)` runs afterwards on the context's thread,
in a frame. Either may be null. A delayed task waits `delayMs` before it starts. A periodic task
runs every `periodMs`, but the next run is scheduled only after `done` returns, so a run and a
completion never overlap. Under the harness, delays and periods count frame time rather than real
time, so a test steps through a 5 s delay in 300 frames, or in one when nothing else is happening.

- **`context` must outlive the completion** for a one-shot task, and the `Cancel` call for a
  periodic one. Pass permanent or heap-like storage, never a frame-arena pointer or a local.
- **`Cancel`** stops future runs, waits for a run in progress to return, and drops a completion
  that hasn't run. A task may cancel itself: from its own `work`, `Cancel` returns at once and the
  task ends, with no completion, when `work` returns; from its own `done`, a periodic task stops
  repeating. A stale or invalid handle is ignored.
- **`IsCanceled()`**, called inside `work`, says whether the running task has been cancelled, so a
  long loop can stop early.
- **On exit**, `Cancel` still waits, so `App::Shutdown` can cancel a task and then free what it
  reads. After `App::Shutdown` returns, the app's remaining tasks are cancelled the same way
  before its arenas are released, so closing the app waits for `work` in progress: check
  `IsCanceled()` in a long one. A completion that hasn't run by then never runs.
- Up to 64 tasks are outstanding at once. A full table, or a process that is shutting down,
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

## JSON

```cpp
Json::Value Json::Parse(SArena* arena, const SChar* json, u32 length, bool* outSuccess = nullptr);
const SChar* Json::Serialize(SArena* arena, const Json::Value& value, bool pretty = true);
```

A `Value` holds a `Type` (`Null`, `Bool`, `Number`, `String`, `Array`, `Object`) and the matching
member of a union: `BoolValue`, `NumberValue` (an `f64`), `StringValue.Chars`/`Length`,
`ArrayValue.Items`/`Count`, or `ObjectValue.Members`/`Count`, each `Member` a `Key` and a `Value`.
Everything a parse or a `Make` allocates lives in the arena passed to it, so a document lasts as
long as that arena.

**Parsing** takes UTF-16 text; decode UTF-8 from a file or a server with `SStr_FromUtf8` first. A
leading byte-order mark is skipped. A document that is malformed, empty, has anything after its
value, or nests deeper than 256 arrays and objects gives `Null` with `*outSuccess` false. Pass
`outSuccess`: a document that is just `null` parses to the same value.

**Reading**:

| Call | Gives |
|---|---|
| `IsNull`, `IsBool`, `IsNumber`, `IsString`, `IsArray`, `IsObject` | Whether the value has that type; false for a null pointer, a missing member |
| `Get(object, key)` | The member's value, or null when the key is absent, `object` isn't an object or `object` is null |
| `AsBool(v, fallback)` | The bool, or `fallback` for any other type |
| `AsNumber(v, fallback)` | The number, or `fallback` (`0` by default) for any other type |
| `AsUInt(v, fallback)` | The number truncated to a `u32`, or `fallback` for a non-number, NaN, a negative or too large a value |
| `AsString(v, fallback)` | The string's characters, terminated, or `fallback` (`""` by default). A string holding `\u0000` reads as terminated there; `StringValue.Length` counts all of it. |
| `Equal(a, b)` | Deep equality; object members compare regardless of order |

Every reader takes a null pointer, as `Get` returns for a missing member, and gives its fallback,
so a lookup reads in one expression, nested or not:

```cpp
const u32 percent = Json::AsUInt(Json::Get(section, S("zoom")), 100);
const SChar* city = Json::AsString(Json::Get(Json::Get(root, S("address")), S("city")), S("Unknown"));
```

**Building**: `MakeNull()`, `MakeBool(b)`, `MakeNumber(n)`, `MakeString(arena, text)` (copies
the text), `MakeArray(arena, capacity)` and `MakeObject(arena, capacity)`, then
`ArrayPush(arena, &array, item)` and `ObjectSet(arena, &object, key, value)`, which replaces the
value of a key already set. Both grow past their capacity. A value is copied in as it is at that
moment: an array or object added to another and then added to itself isn't seen by the parent, so
build each one fully before you add it.

**Writing**: `Serialize` returns terminated UTF-16 text in the arena, indented by four spaces with
a trailing newline when `pretty`, compact otherwise. Numbers keep every digit needed to read back
the same double; NaN and the infinities, which JSON can't hold, are written as `null`. Convert with
`SStr_ToUtf8` before writing it to a file.

## Files

Paths are terminated `SChar` strings no longer than `FileSystem::MaxPathLength` (1024), absolute or
relative to the working directory. Every call returns false, 0 or an invalid file on failure and
never stops the process.

| Call | Does |
|---|---|
| `ResolveAppDataDirectory(appName, out, capacity)` | `%APPDATA%\<appName>` on Windows, `~/Library/Application Support/<appName>` on macOS, created if missing |
| `JoinPath(directory, child, out, capacity)` | `directory` and `child` with one separator between them; false if either is empty or the result doesn't fit |
| `MakeDirectory(path)` | Creates one directory; true if it already exists. Parents must exist. |
| `RemoveFile(path)` | Deletes a file; true if it was already gone |
| `RenameFile(from, to)` | Moves a file, replacing `to` |
| `Exists(path)` | Whether a file or directory is there |
| `GetSize(path)` | Its size in bytes, without opening it, so a file another program holds still reports one; 0 if it is missing or a directory |
| `ReadInto(path, buffer, capacity)` | Reads up to `capacity` bytes; returns how many |
| `ReadEntireFile(path, arena, &data, &size, maxBytes)` | The whole file, in the arena, followed by two zero bytes so it can be read as a UTF-8 or UTF-16 string. An empty file reads as 0 bytes. False for a missing file and for one larger than `maxBytes`. Like `ReadInto`, it reads a file another program has open, even for writing. |
| `WriteEntireFileAtomic(path, data, size)` | Writes `<path>.tmp` and renames it over `path`, so a crash leaves the old file or the new one, never half of one |
| `CreateForWrite(path)`, `Write(file, data, size)`, `Flush(file)`, `Close(&file)` | A file written in pieces, created or truncated. Check `file.IsValid()`. |

The app's own data directory is passed to `App::Initialize` as `appDataDirectory`. It is
`Runtime::Config::AppDataDirectory` when the app sets one, and the resolved directory otherwise.
Keep app files there; `config.json` and the logs already are.

## Settings

Settings are one JSON file, `config.json` in the app's data directory. Each part of the app owns
a named section of it:

```cpp
struct Section
{
    const SChar* Name;
    LoadSectionFn Load; // void (*)(const Json::Value* section, void* userData)
    SaveSectionFn Save; // Json::Value (*)(SArena* arena, void* userData)
    void* UserData;
};
void Runtime::Settings::RegisterSection(const Section& section);
void Runtime::Settings::Save();
void Runtime::Settings::RequestSaveAfterInitialization();
```

- **`RegisterSection`** calls `Load` straight away with the section as it was saved, or with
  null when the file or the section doesn't exist; the JSON readers' fallbacks give the defaults. Register
  in `App::Initialize`. Each name registers once: a second registration is logged and ignored. At
  most 16 sections are registered. `config` (theme, accent, motion) and `hotkeys` are the UI's own.
- **`Save`** asks every section's `Save` for its value and writes the file now, on the calling
  thread, atomically. Nothing saves on its own: call it when a setting changes. Calls made while a
  `Load` is running are ignored, so loading can use the same setters as the UI. A section's `Save`
  owns its whole object: a key inside it that `Save` doesn't write is dropped from the file.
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
Runtime::Settings::RegisterSection({ S("prefs"), LoadPrefs, SavePrefs, nullptr });

// when the user changes one:
g_prefs.Compact = true;
Runtime::Settings::Save();
```

`SetAppData(pointer)` and `GetAppData<T>()` keep one pointer of the app's own on the context,
for code that has no other way to reach the app's state.

## Logging

```cpp
Log::Info(S("Loaded %u items from %s"), count, path);
Log::Warn(S("Sync took %.1f s"), seconds);
Log::Error(S("Couldn't open %s"), path);
```

Each line goes to `<name>.log` in the app's data directory, where `<name>` is
`Runtime::Config::LogName`, or `AppName` when that isn't set, in lower case. A debugger attached
to the process shows the lines too. The file is started afresh on each launch, and the last
launch's is kept as `<name>.old.log`. Logging works from any thread.

The `S("...")` forms take the `SStr_Format` conversions and check each argument against them:
`%s` takes a `const SChar*`, `%hs` a UTF-8 `const char*`, `%d`/`%u` an `int` or smaller, and
`%lld`, `%llu` or `%zu` a 64-bit value. A mismatch fails in a debug build and is marked in the
line in a release build. An `SString` doesn't compile; pass `SString_Cstr(s)`. The `const char*`
forms (`Log::Info("...")`) are plain unchecked `printf`.

## Strings and arrays

[Language and memory](language-and-memory.md) covers `SChar`, `S("...")` and the arenas. These
are the calls on the types the services hand back.

**`SString`** is a handle to an arena-allocated, editable string. Copying an `SString` copies the
handle, not the characters, so every copy sees every edit.

| Call | Does |
|---|---|
| `SString_MakeEmpty(arena, capacity)` | A fixed-capacity string in `arena`. Growing it past `capacity` stops the process. |
| `SString_Make(arena, capacity, chars, length)`, `SString_FromCStr(arena, text)`, `SString_Literal(arena, S("..."))` | The same, holding text from the start |
| `SString_MakeGrowable(initialCapacity)` | A string that grows as needed, in an arena of its own; its characters never move. Free it with `SString_Release`. |
| `SString_Cstr(s)`, `SString_Length(s)`, `SString_IsEmpty(s)` | The terminated characters, their count, and whether there are none |
| `SString_InsertChar`, `SString_InsertRange(s, offset, text, length)`, `SString_RemoveRange(s, start, end)`, `SString_Clear(s)` | Edits in place. Append with `SString_InsertRange(s, SString_Length(s), …)`. |

**`SArray<T>`** is a handle to an arena-allocated array with `Data`, `Count` and `Capacity`.
`SArray_Push` and `SArray_PushEmpty` may grow it by moving its items to a bigger block, **so a
copy of the handle, or a pointer into `Data`, taken before a push may be stale after it.** Pass a pointer to
the one handle instead.

| Call | Does |
|---|---|
| `SArray_Make<T>(arena, capacity)` | An array in `arena`. It grows in place while it is the last thing allocated there; otherwise a growth moves it, leaving the old block in the arena until the arena resets. |
| `SArray_MakeOwned<T>(capacity, name)` | An array in an arena of its own: it grows in place and never moves, `SArray_ShrinkOwned` gives memory back, and `SArray_ReleaseOwned` frees it |
| `SArray_Push(&a, item)`, `SArray_PushEmpty(&a)`, `SArray_Pop(&a)` | Add at the end (returns the new item) and remove from it |
| `SArray_Get(&a, i)`, `SArray_Last(&a)` | A pointer to an item, or null when out of range or empty |
| `SArray_RemoveAt(&a, i)`, `SArray_SwapRemove(&a, i)` | Remove keeping order by moving the later items down; or in constant time by moving the last item into the hole |
| `SArray_Shift(&a, from, to)`, `SArray_Clear(&a)` | Move one item, empty |
| `SArray_Reserve(&a, capacity)` | Grow once, up front |
| `SArray_Sort(data, count, less)` | Sort in place with `less(a, b)` |

**`SStr_*`** works on borrowed, terminated `SChar` buffers. Those that write return the length
they wrote, and their array forms take the capacity from the array: `SStr_Length`, `SStr_Compare`,
`SStr_CompareIgnoreCaseAscii`, `SStr_Copy`, `SStr_Append`, `SStr_Format`, `SStr_ToLowerAscii`.
`SStr_FromUtf8(utf8, bytes, out, capacity)` and `SStr_ToUtf8(text, length, out, capacity)` convert
without terminating; pass a null `out` to get the length first, and note both return 0 when the
result doesn't fit.
