# Writing an app

The framework is a static library; the app is a small executable or macOS bundle that links it.

```
LoopUI static library (loopui/**)     Your executable / bundle
───────────────────────────────────    ──────────────────────────────────
native entry (runtime/entry.cpp)  ───►  App::Configure(Runtime::Config&)
host + runtime context                  App::Initialize
UI, renderer, tasks, HTTP               App::Begin / Build / End   ◄── your UI
App:: contract (runtime/app.h)          App::Shutdown
```

The entry point is compiled as the `LoopUIEntry` object target and linked into each
application. It supplies `wWinMain` on Windows and `main` on macOS with no custom linker
entry-point override, and runs the app in a window. An app declared `HEADLESS` links
`LoopUIHeadlessEntry`, which runs it with no window; one built with `HARNESS` takes its entry
point from the [harness](harness.md) instead. See [hosts](#hosts-and-the-runtime-context).

## The `App::` contract

Implement the `App::` namespace declared in `loopui/runtime/app.h`. That is the entire
interface — there is nothing else to inherit or register.

```cpp
namespace App
{
    void Configure(Runtime::Config& config);   // set AppName, themes, ...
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
`Begin` and `Build`; widget results such as `Button(...).Activated()` exist only in `Build`.
`End` sees the completed frame: `UI::GetRootElement`, `UI::FindChild` and `UI::CaptureFrame`
describe what was just laid out and presented. Frame time comes from `Runtime::GetFrameTimeUs` and
`Runtime::GetFrameDeltaMs`.

A minimal app:

```cpp
#include "loopui/pch.h"
#include "loopui/runtime/app.h"
#include "loopui/ui/components/app_bar.h"
#include "loopui/ui/components/text/text.h"

void App::Configure(Runtime::Config& config)
{
    config.AppName = S("MyApp");
}

void App::Build()
{
    UI::AppBar(S("app_bar"), SString_Literal(UI::GetArena(), S("MyApp")));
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

## Hosts and the runtime context

An app does not run itself. A **host** creates a `Runtime::Context` for it and calls
`Runtime::Frame` whenever a frame is due (`loopui/runtime/context.h`). The context owns
everything one running app needs — its UI tree and focus, theme, settings, actions, input state,
frame arenas and frame clock — and `Frame` is the one frame body every host shares. It takes the
time, the environment (viewport, scale, backdrop, system theme, maximized) and the render target
to draw into, and returns what the host acts on: why the next frame is wanted, as
`Runtime::FrameReason` bits (`Input`, `Animation`, `Layout`, `Window`), or when; the cursor; the
window appearance and app-bar drag areas; and whether the app asked to shut down. The completed
frame stays readable, through `UI::CaptureFrame` and `UI::GetRootElement`, until the next `Frame`.

| Host | Declared in | Runs the app |
|---|---|---|
| `Runtime::RunWindow` | `runtime/hosts.h` | In a native window, on the system clock, with OS input. `LoopUIEntry` uses it. |
| `Runtime::RunHeadless` | `runtime/hosts.h` | With no window, renderer or UI, for background processes. A frame dispatches work handed back from other threads and calls `Begin`; `Build` and `End` never run. `LoopUIHeadlessEntry` uses it. |
| `Runtime::Offscreen` | `runtime/offscreen_host.h` | In a texture, on a clock that moves only when the caller steps it, with input only from its queue. The harness and tests use it. |

Each context has its own `Runtime::EventQueue::Queue`, which its host creates. Any thread can
post to it: `Post(queue, event)` queues input, which goes through the same hit testing, focus and
action routing as OS input, and `Call(queue, fn, data)` runs `fn(data)` in the next frame, before
`App::Begin`. A full queue fails fast. The queue carries only input and calls: a change to the
window's size, scale or theme is not an event, because the host reads the environment before
every frame, so a window only asks for one. `Runtime::EventQueue::Current()` is the current
context's queue; Tasks and HTTP capture it when work starts, so each completion runs in a frame
of the context that started the work. `Tasks::InFlight(queue)` and `Http::InFlight(queue)` count
a context's outstanding work, and destroying a context drops its work without running the
completions, so the queue is never touched after it goes. [Services](services.md) covers
Tasks, HTTP and the other services in full.

The host also provides the clipboard: app and UI code use `Runtime::Clipboard::SetText` and
`GetText`, which reach the system clipboard in a window and a clipboard of the host's own
offscreen.

The offscreen host gives tests and tools full control. `Create` takes the app, a logical size and
a scale; `Step(host, deltaUs)` advances the clock by exactly `deltaUs` and runs one frame;
`GetEvents(host)` is the queue to post input to; `Resize` changes the viewport; and
`ReadFrame(host, region, arena)` copies a device-pixel region of the last frame as premultiplied
BGRA, top-down and tightly packed. The host keeps a clipboard of its own, and the window commands
an app bar sends are kept rather than acted on: closing requests shutdown and maximizing flips the
environment's `Maximized`. `Image::EncodePng` encodes pixels as a PNG in arena memory, and
`Image::DecodePixels` decodes an encoded image back into the same layout.

A program that drives offscreen hosts sets up the process itself: `Runtime::InitializeProcess`
starts logging, tasks, HTTP, images and, with `Graphics`, the renderer, and
`Runtime::ShutdownProcess` ends them (`runtime/process.h`). The window and headless hosts do this
for their app. [The harness](harness.md#how-it-drives-the-app) and the [tests](contributing.md#tests) are built from
exactly these pieces.

## Adding LoopUI to your build

[`loopui new`](harness.md#making-an-app) makes a new app with all of this set up: the submodule,
the CMake project and presets, build scripts, tests and CI. To add LoopUI to an existing project
instead, add it as a subdirectory and declare the app through the helper, which supplies the entry
object, the PCH, platform app metadata, packaged resources and the transitive backend libraries:

```cmake
add_subdirectory(extern/loopui)

loopui_add_app(MyApp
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
macOS preserves each path beneath `Contents/Resources`, configures the bundle plist and embeds
`LoopUI.metallib`. `MACOS_BUNDLE_IDENTIFIER` is validated reverse-DNS; omitted, it defaults to
`dev.loopui.<sanitized-target-name>`.

`WINDOWS_MANIFEST` replaces the framework manifest for apps that need settings LoopUI does not
supply, such as a `requestedExecutionLevel` of `requireAdministrator` or extra compatibility GUIDs.
It replaces rather than merges, because Windows binds exactly one `RT_MANIFEST` at resource id 1.
Start from `cmake/windows/LoopUIApp.manifest` and add to it: a replacement that declares no
`dpiAwareness` or no `supportedOS` is rejected at configure time, since LoopUI lays out in
device-independent pixels and reports the Windows 10 feature level.

The `HARNESS` flag opts the app into the [harness](harness.md), so agents can drive it from a CLI.
Release builds leave the harness out unless built with `tools/build -ReleaseHarness`
([Release builds](harness.md#release-builds)). `HEADLESS` runs the app with no window, renderer
or UI, for a background process such as a service core; the two cannot be combined.

`loopui_add_test(Target SOURCES ...)` builds a test program with its own `main`, the way an app
is built so the renderer finds its resources, links `LoopUI::Automation` and registers it with
CTest. See [tests](contributing.md#tests). A `HARNESS` app's end-to-end tests are `.test` files
in a `tests` directory next to its `CMakeLists.txt`, run by [`loopui test`](harness.md#tests).
`loopui_add_harness_test(Name COMMAND test MyApp --session ctest [PROPERTIES ...])` registers
them with CTest for the configurations that have the harness.

The consuming build must use LoopUI's Windows LLVM toolchain contract or the macOS
AppleClang / arm64 / macOS 14.0 contract. Installation and `find_package` are not provided.

Consumers with presets that match LoopUI's (`windows-x64` and `windows-arm64`, or
`macos-arm64`) can reuse its tool discovery rather than duplicating the environment setup:

```powershell
.\extern\loopui\tools\build.ps1 -SourceDirectory . -Architecture x64 -Configuration Debug
```

```sh
./extern/loopui/tools/build.sh Debug --source-dir .
```

A `HARNESS` app's build puts the `loopui` CLI at `build/cmake/<preset>/harness/<Config>/`, as
LoopUI's own build does.

## Project layout

`App::` is six functions, so `app.cpp` can stay a table of contents rather than the whole app.
Once an app has a second feature, a layout like this one, for a notes app, is worth having:

```
src/
├── app.cpp                     # the App:: lifecycle, and what composes with what
├── components/                 # UI; each owns the state it draws with
│   ├── sidebar.h / .cpp
│   ├── note_editor.h / .cpp
│   └── settings_modal.h / .cpp
├── services/                   # shared app data and its persistence
│   └── notes_store.h / .cpp
├── utils/                      # stateless helpers
│   └── text_match.h
└── assets/                     # packaged resources
```

An app component is written to the same contract as a framework one — a `State`,
`MakeState`/`ReleaseState`, an `Options`, a `Result`, and `Build` or `BeginBuild`/`EndBuild` in
its own namespace — so `Notes::Sidebar::Build` reads like `UI::TextInput::Build` and there is one
shape to learn rather than two.

Four rules carry the layout:

| | |
|---|---|
| **A component owns its own state** | Its text buffers, list cursor and open flags are its business. `App::State` holds the pointers and the permanent arena backs them, so lifetimes stay the app's — there is no mount or unmount, and nothing is scoped to a subtree. |
| **Components do not include each other** | A component reports what happened in its `Result` and `app.cpp` routes it. The sidebar's settings button returns `SettingsRequested` instead of opening the modal, so neither knows the other exists. |
| **`services/` may not include `loopui/ui/`** | The same direction the framework enforces on itself, where nothing under `platform/` may depend on `ui/`. A layer that reads the layer above it cannot be tested or reused without dragging that layer along. |
| **`utils/` holds only stateless helpers** | No state, no disk. `text_match` is there and `notes_store` is not, which is the whole distinction. |

The third rule has teeth, and the interesting case is what happens when it bites. A note's text
buffer must be reserved to match what the body editor can hold — a UI constant — so
`notes_store` appears to need a UI header. It takes the value through its own contract instead:

```cpp
// app.cpp — the only place that knows about both
Notes::Store::Initialize(permanentArena, UI::TextEditor::BufferReserve);
```

The dependency inverts rather than disappearing, which is the same move the framework makes when
a backend needs something the UI layer knows (`Windowing::RefreshAppearance`,
`Renderer::SetDefaultFont`). Drawing the boundary makes the coupling visible; passing the value
through the contract keeps it from becoming an include.

App-local includes are rooted at `src/` via `target_include_directories`, so
`#include "services/notes_store.h"` reads the same from `app.cpp` and from inside `components/`.
App headers include what they use rather than leaning on the PCH.

Unlike the framework's own layering, none of this is enforced by the build —
`tools/check_layering.ps1` covers `loopui/**` only. In an app it is a convention.

Which files you own:

| Path | Purpose | Modify? |
|---|---|---|
| `src/**` | Your app | ✅ Yes |
| `<App>/CMakeLists.txt` | App target — calls `loopui_add_app` | Rarely |
| `loopui/runtime/app.h` | The `App::` contract | Rarely |
| `loopui/**` | Framework subsystems and backends | No |
