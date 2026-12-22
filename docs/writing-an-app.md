# Writing an app

In a static build the app links LoopUI into an executable or macOS bundle.
[Debug hot reload](#hot-reload) splits the app into a host and a module.

```
LoopUI library + entry (loopui/**)     Your executable / bundle
───────────────────────────────────    ──────────────────────────────────
native entry (loopui/entry.cpp)     ──►  App::Configure(Host::Config&)
host + frame context                    App::Initialize
UI, renderer, tasks, HTTP               App::Begin / Build / End   ◄── your UI
App:: contract (host/app.h)             App::Shutdown
```

The entry point is compiled as the `LoopUIEntry` object target and linked into each
application. It supplies `wWinMain` on Windows and `main` on macOS with no custom linker
entry-point override, and runs the app in a window, or offscreen for the
[`loopui` CLI](harness.md) when the CLI launched it and the app
[allows automation](#automation). An app declared `HEADLESS` links `LoopUIHeadlessEntry`, which
runs it with no window. See [hosts](#hosts-and-the-context).

## The `App::` contract

Implement the `App::` namespace declared in `loopui/host/app.h`. That is the entire
interface — there is nothing else to inherit or register.

```cpp
namespace App
{
    void Configure(Host::Config& config);      // set AppName, themes, ...
    void Initialize(SArena* permanentArena, SArena* frameArena,
        const SChar* appDataDirectory);         // once, before the first frame
    void Begin();                              // each frame, before UI
    void Build();                              // build your UI here
    void End();                                // each frame, after layout and render
    void Shutdown();                           // once after the last frame
}
```

`Configure` runs on the main thread before anything else exists. `Initialize`, every frame and
`Shutdown` run on the thread that drives the app — in a window, a render thread of its own — where
the UI and renderer already exist. `Initialize` and `Shutdown` own the app's resources; `Begin`
and `End` bracket each frame:

```
advance time → dispatch queued events → App::Begin → App::Build → layout, present → App::End
```

`Begin` runs before any UI is built for the frame, so it is the place to mutate app state: a
change made there is seen by the whole frame. Actions (`UI::Input::Use`) are available in both
`Begin` and `Build`; widget results such as `Button::Build(...).Activated()` exist only in `Build`.
`End` sees the completed frame: `UI::GetRootElement`, `UI::FindChild` and `UI::CaptureFrame`
describe what was just laid out and presented. Frame time comes from `UI::GetFrameTimeUs` and
`UI::GetFrameDeltaMs`.

A minimal app (apps include the public umbrella header `loopui/loopui.h`, which `loopui_add_app`
precompiles automatically and exposes all public core, service, UI, component, and host APIs):

```cpp
#include "loopui/loopui.h"

void App::Configure(Host::Config& config)
{
    config.AppName = S("MyApp");
}

void App::Build()
{
    UI::AppBar::Build(S("app_bar"), SString_Literal(UI::GetArena(), S("MyApp")));
    UI::Text(S("greeting"), SString_Literal(UI::GetArena(), S("Hello!")));
}

void App::Initialize(SArena*, SArena*, const SChar*) {}
void App::Begin() {}
void App::End() {}
void App::Shutdown() {}
```

`UI::GetArena()` returns the frame arena, which resets every frame — the right place for
temporary strings and per-frame data. Anything that must outlive the frame goes on the permanent
arena handed to `Initialize`.

By default, a host resolves the platform app-data directory from `AppName`. Set
`config.AppDataDirectory` to an isolated directory for scenarios or tests. The host uses that
directory for logs and settings and passes it to `App::Initialize` for application persistence.

## Hosts and the context

An app does not run itself. A **host** creates a `Host::Context` for it and calls
`Host::RunFrame` whenever a frame is due (internal to hosts, the harness, and tests in
`loopui/host/host_internal.h`; apps use `loopui/host/host.h` and `UI::*`). The context owns
everything one running app needs — its UI tree and focus, theme, settings, actions, input state,
frame arenas and frame clock — and `RunFrame` is the one frame body every host shares. It takes the
time, the environment (viewport, scale, backdrop, system theme, maximized) and the render target
to draw into, and returns what the host acts on: why the next frame is wanted, as
`UI::FrameReason` bits (`Input`, `Animation`, `Layout`, `Window`), or when; the cursor; the
window appearance and app-bar drag areas; and whether the app asked to shut down. The completed
frame stays readable, through `UI::CaptureFrame` and `UI::GetRootElement`, until the next frame.

| Host | Declared in | Runs the app |
|---|---|---|
| `Host::RunWindow` | `host/host.h` | In a native window, on the system clock, with OS input. `LoopUIEntry` uses it. |
| `Host::RunHeadless` | `host/host.h` | With no window, renderer or UI, for background processes. A frame dispatches work handed back from other threads and calls `Begin`; `Build` and `End` never run. `LoopUIHeadlessEntry` uses it. |
| `Host::CreateOffscreen` | `host/host_internal.h` (internal) | In a texture, on a clock that moves only when the caller steps it, with input only from its queue. Internal to the harness and tests. |

Each context has its own `EventQueue::Queue` (`loopui/runtime/event_queue.h`);
hosts create, drain, and inject input into queues via `event_queue_internal.h`. Any thread can
schedule work on a queue through `event_queue.h` with `Call(queue, fn, data)` (which runs
`fn(data)` in the next frame, before `App::Begin`). Each frame dispatches only the events already
waiting when dispatch starts. Calls posted by a callback wait for the following frame.
Standalone unit tests can use `EventQueue::Create(arena, wake, user)`, `DrainCalls(queue)`,
and `Destroy(queue)` without booting a host. `DrainCalls` runs until empty, including calls
posted while draining. Window backends receive an `Input::Sink` from
`EventQueue::Sink(queue)`. Its `PointerMove`, `Key`, `Drop` and other methods post input
without exposing the queue. A stalled queue coalesces pointer moves, drops excess native
input with a warning and fails fast rather than lose a callback.
The queue carries only input and calls: a change to the window's size, scale or theme is not an
event, because the host reads the environment before every frame, so a window only asks for one.
`EventQueue::Current()` returns the bound queue on the frame thread and `nullptr` on workers.
Capture it on the frame thread and pass it to a worker that needs `EventQueue::Call`.
Closing drops pending callbacks and late worker results. Calling `EventQueue::Call` on the
frame thread from `App::Shutdown()` is an error. Join app-owned workers before returning.
Tasks and HTTP capture the destination queue when work starts. Their completions run on the
originating context's frame thread. `Tasks::Internal::Snapshot(queue)` and
`Http::Internal::Snapshot(queue, requests)` report outstanding work. The task snapshot includes
[work the app reports](services.md#work-the-app-runs-itself), waiting one-shot timers and the next
virtual deadline, including periodic timers. See
[Services](services.md) for details.

App and UI code use `Clipboard::SetText` and
`GetText`, which reach the system clipboard in a window and a clipboard of the host's own
offscreen.

Drags from other apps come through the sink too: `DropEnter`, `DropMove` and
`DropLeave` as one moves over the window, and `Drop` with a payload made by
`Input::Internal::Drop::Create` (`platform/input/drop_internal.h`), which the sink then owns. A
window posts what the OS gives it; under the offscreen host, the harness's `drop` and tests post
their own.

The window and offscreen hosts are both a `Host::Instance`, and `Host::Step` runs one frame of
either: a window host waits for its next frame on the system clock and reads the OS's settings,
an offscreen host advances its clock by exactly `deltaUs`.

The offscreen host gives tests and tools full control. `CreateOffscreen` takes the app, a logical
size and a scale; `Step(host, deltaUs)` runs one frame;
`GetEvents(host)` is the queue to post input to; `Resize` changes the viewport; and
`ReadFrame(host, region, arena)` copies a device-pixel region of the last frame as premultiplied
BGRA, top-down and tightly packed. The host keeps a clipboard of its own, and the window commands
an app bar sends are kept rather than acted on: closing requests shutdown and maximizing flips the
environment's `Maximized`. Pass the returned `Image::Pixels` directly to
`Image::EncodePng(arena, pixels, &png, &size)`. `Image::DecodePixels` produces the same
[arena-backed pixel layout](ui.md#images).

A program that drives offscreen hosts sets up the process itself: `Host::InitializeProcess`
starts logging, tasks, HTTP, images and, with `Graphics`, the renderer, and
`Host::ShutdownProcess` ends them (`host/host_internal.h`). The window and headless hosts do
this for their app. [The harness](harness.md#how-it-drives-the-app) and the
[tests](contributing.md#tests) are built from exactly these pieces.

## Adding LoopUI to your build

[`loopui new`](harness.md#making-an-app) makes a minimal app with `loopui.json`, `CMakeLists.txt`,
tests and CI already wired up. `loopui build`, `loopui start` and `loopui test` resolve the pinned
SDK under `LOOPUI_HOME` and point `find_package(LoopUI)` at it automatically. To add LoopUI to an
existing CMake project, call `find_package(LoopUI REQUIRED)` (passing `-DLoopUI_DIR=<sdk>/cmake`
if running CMake directly) and declare the app through the helper, which supplies the entry
object, the PCH, platform app metadata, packaged resources and the transitive backend libraries:

```cmake
find_package(LoopUI REQUIRED)

loopui_add_app(MyApp
    TESTS
    SOURCES
        src/app.cpp
    WINDOWS_ICON
        src/app.ico
    WINDOWS_MANIFEST
        src/app.manifest
    MACOS_ICON
        src/app.icns
    MACOS_BUNDLE_IDENTIFIER
        dev.example.MyApp
    RESOURCE_ROOT
        "${CMAKE_CURRENT_SOURCE_DIR}/src/assets"
    RESOURCES
        logo.png
        data/defaults.json)
```

Icons are optional and platform-native: LoopUI packages the active platform's file without
converting it. Resource names are portable forward-slash paths relative to `RESOURCE_ROOT`, and
apps use those same names at runtime. Windows generates a private resource script and manifest;
macOS preserves each path beneath `Contents/Resources` and configures the bundle plist.
Metal shaders are embedded in the LoopUI library. `MACOS_BUNDLE_IDENTIFIER` is validated
reverse-DNS; omitted, it defaults to `dev.loopui.<sanitized-target-name>`.

`WINDOWS_MANIFEST` replaces the framework manifest for apps that need settings LoopUI does not
supply, such as a `requestedExecutionLevel` of `requireAdministrator` or extra compatibility GUIDs.
It replaces rather than merges, because Windows binds exactly one `RT_MANIFEST` at resource id 1.
Start from `cmake/windows/LoopUIApp.manifest` and add to it: a replacement that declares no
`dpiAwareness` or no `supportedOS` is rejected at configure time, since LoopUI lays out in
device-independent pixels and reports the Windows 10 feature level.

`TESTS` enables CTest and registers the app's `tests/*.test` files automatically. `HEADLESS` runs
the app with no window, renderer or UI, for a background process; it cannot be combined with `TESTS`.

`loopui_add_test(Target SOURCES ...)` builds a C++ test executable linking `LoopUI::Harness`
and registers it with CTest. See [Contributing](contributing.md#tests).

The consuming build must use LoopUI's Windows LLVM toolchain contract or the macOS
AppleClang / arm64 / macOS 14.0 contract. `loopui build` handles toolchain discovery and CMake
configuration automatically using the SDK pinned in `loopui.json` (set `LOOPUI_SDK_DIR` to test
against a local LoopUI checkout).

`loopui_add_app` compiles apps with LoopUI's strict warning set and warnings-as-errors enabled
by default (`LOOPUI_WARNINGS_AS_ERRORS=ON`). If an app includes noisy third-party headers, mark
those include directories `SYSTEM` (`target_include_directories(MyApp SYSTEM PRIVATE ...)`) or
configure with `-DLOOPUI_WARNINGS_AS_ERRORS=OFF`.

## Automation

Set `config.Automation` in `App::Configure`. The setting applies to Debug and Release;
guard it with `#if !defined(NDEBUG)` for development-only access.

| `Host::AutomationMode` | Offscreen (`loopui start` or `test`) | Live window |
|---|---|---|
| `Off` (default) | Refused (`automation_disabled`) | No listener |
| `Launch` | Allowed on a private endpoint | No listener |
| `Attach` | Same as `Launch` | Discoverable; [live requests](harness.md#driving-a-live-window) denied by default |

Use `config.Automation = Host::AutomationMode::Launch;` for automated tests without live
control. Use the live-window APIs below on the frame thread. Offscreen sessions have an empty
automation state and no prompts, action callbacks or input delays.

**Permissions.** LoopUI doesn't show a permission dialog. Call `Host::SetAutomationPermissionMode`
in `App::Initialize` or later. Changing the mode affects only new requests.

| `Host::AutomationPermissionMode` | Behavior |
|---|---|
| `Deny` (default) | Reject new requests immediately without prompting. |
| `AppPrompt` | Expose the request to the app. The app decides when and how to ask. |
| `Allow` | Grant control to any connecting local client without prompting. Only use in a trusted environment. |

With `AppPrompt`, read `Host::GetAutomationState().PendingRequest` in `App::Build`. For a
nonzero `Id`, show the OS-reported `ProcessId` and `Executable` without blocking the frame
thread. The path is valid only while pending and doesn't identify the agent behind a shared
CLI. Call `Host::RespondToAutomationRequest(request.Id, allow)` once (`false` on dismissal).
Stale answers return `false`. Close the prompt when the ID changes or disappears, including
after the 60-second timeout. See [Gallery's dialog](../harness/cli/gallery/agent.cpp).

`Host::RevokeAutomation()` cancels a pending request or ends a grant. An in-progress
command may finish. To also prevent new requests, set the mode to `Deny`.

**Sharing indicators.** Draw your own feedback from `Host::GetAutomationState()`, as in
[Controls](../tests/controls/src/automation.h). Without a grant, only `PendingRequest` can be populated.

| Field | Meaning |
|---|---|
| `Authorized` | Access remains granted between commands. Use this for a **Stop sharing** button. |
| `Connected` | An authorized connection is open. `config.Driven(bool)` reports changes even between frames. |
| `Activity` | `Idle`, `Acting`, `Yielding` to human input, or `Observing` until the agent [inspects the window again](harness.md#driving-a-live-window). |
| `HasPointer`, `PointerPosition`, `PointerButtons` | The driver's last position in logical window pixels and its own button mask. Use `IsPointerDown` for a single button. |

**Action feedback.** `config.OnAutomationAction` runs on the frame thread outside `Build`.
Copy the action by value to draw feedback next frame. Inputs notify once when resolved,
not on completion: a `Type` can still be interrupted. Rejected inputs don't notify.
`Target` is the resolved `UI::ElementID` when available. Read only the member matching `Kind`:

| Kind | Details |
|---|---|
| `Click`, `Hover`, `Drag` | `Click.Position`, `Click.Button`, `Click.Count`, `Hover.Position`, or `Drag.From` and `Drag.To` in logical window pixels. |
| `Type` | `Type.CharacterCount` counts requested Unicode code points, not UTF-16 units. No typed text is included. |
| `Key` | `Key` and `Modifiers` are the resolved physical chord, including for `key --action`. |
| `Scroll`, `Magnify` | `Scroll` or `Magnify` carries the delta and gesture phase. Use the state snapshot for pointer position. |
| `ScrollIntoView` | The requested target, not the individual wheel events. |

Observations report only their kind at dispatch (for example `Query` or `Screenshot`),
never arguments or results.

**Pacing.** `Host::SetAutomationActionDelay(300)` spaces live inputs at least 300 ms apart
across connections under one grant. The first input is immediate. Observations and steps
within gestures aren't delayed. Set `0` to disable pacing (default). Keep delays well below
the CLI's 30-second reply timeout. The app owns persistence.

## Hot reload

With [hot reload enabled](building.md#build-options), Debug builds of apps with a UI
link LoopUI as a shared library.

**Lifecycle on reload.** When `loopui start` hot-reloads an app (or `loopui reload` / a `.test`
script runs `reload`), the host drains all LoopUI-managed `Tasks` workers and in-flight `Http`
parse callbacks, calls `App::Shutdown()`, automatically cleans up context-owned `Icons` app
catalogs, `Image` handles and queued events, unloads `<App>_module`, loads the newly built module,
and calls `App::Configure()` followed by `App::Initialize()` in the same process. Because the
process stays alive across reloads:

- Stop and join any app-spawned OS threads or timers in `App::Shutdown()`, and close external
  handles/sockets before returning — a worker still running code inside the unloaded module will
  crash on unload (and LoopUI flags faults in unloaded module address ranges in the crash report).
- Release any app-created arenas (`SArena_Create`, `SArray_MakeOwned`, `SString_MakeGrowable`,
  etc.) in `App::Shutdown()`, or allocate persistent state on the permanent arena handed to
  `App::Initialize` (which the runtime releases automatically). Hot reload checks for unreleased
  app arenas and stray `EventQueue::Call` entries pointing into the unloading module and
  fails immediately with a diagnostic message if any remain.
- `Tasks` and `Http` callbacks drain *before* `App::Shutdown()`, so releasing app-owned arenas in
  `App::Shutdown()` will not race LoopUI task workers (ensure long tasks check `Tasks::IsCanceled()`).
  New tasks, HTTP requests and desktop requests are rejected until the replacement app starts.

**CMake targets and resources.** Under hot reload, `loopui_add_app(MyApp ...)` builds a
thin host executable `MyApp` plus a reloadable shared library `MyApp_module`. Standard CMake calls
on `MyApp` work the same way in hot-reload and Release builds:

- `target_link_libraries`, `target_link_directories`, `target_link_options`,
  `target_include_directories`, `target_compile_definitions`, `target_compile_options`,
  `target_compile_features`, `target_precompile_headers`, `add_dependencies`, `target_sources`
  and C/C++/ObjC++ standard properties added to `MyApp` are forwarded to `MyApp_module`
  automatically at the end of CMake configure.
- Windows `.rc` files (such as `VERSIONINFO` scripts, whether passed in `SOURCES` or added later
  with `target_sources`) and macOS files with `MACOSX_PACKAGE_LOCATION` stay attached to the host
  executable/bundle (`MyApp`), while still receiving `MyApp`'s include directories and compile
  definitions.
- Executable-only linker flags (such as `/STACK:` or `/SUBSYSTEM:`) stay on `MyApp`; shared
  image/debug flags (such as `/PDBALTPATH:`, `/BREPRO`, `/DEBUG`, `/GUARD:`) apply to both
  `MyApp` and `MyApp_module`; other link options and libraries move to `MyApp_module`.
- Custom `add_custom_command(TARGET MyApp POST_BUILD ...)` steps (for example copying extra
  assets or runtime files) cannot be forwarded by CMake and will not run during a hot reload,
  because `loopui start` rebuilds only `MyApp_module`. Prefer `RESOURCES`/`RESOURCE_ROOT` for
  packaged assets, an `add_custom_target` wired via `add_dependencies(MyApp ...)` (which *is*
  forwarded to `MyApp_module`), or attach the `POST_BUILD` step to `${_hot_mod}` when
  `LOOPUI_HOT_MODULE` is set (and run `loopui start --restart` for host-only updates).

If you ever need to inspect or customize the reloadable library target directly (for example to
copy `$<TARGET_RUNTIME_DLLS:...>` from it), read `get_target_property(_hot_mod MyApp LOOPUI_HOT_MODULE)`.

See [Hot reload in Harness](harness.md#hot-reload) for CLI flags (`loopui start --restart`,
`loopui build --no-hot-reload`) and fallback conditions.

## Project layout

Keep `src/app.cpp` as the `App::` entry point and group larger apps into:

- `src/components/` — UI components owning their own `State` / `Build` (communicating upward via `Result`, not including each other)
- `src/services/` — persistence, HTTP and domain logic (keep free of `loopui/ui/` headers)
- `src/assets/` — packaged resources referenced via `RESOURCE_ROOT` / `RESOURCES`
