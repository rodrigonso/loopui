# Architecture

## Repository layout

```
├── loopui/                            # Framework — static library and app entry objects
│   ├── loopui.h                        #   Public umbrella header for apps (precompiled by loopui_add_app)
│   ├── pch.h                           #   Framework/test precompiled header
│   ├── layering_assertions.h           #   Compile-time OS-header leak checks used by LoopUIHeaderChecks
│   ├── core/                           #   Foundations: types, arenas, virtual memory, crash notes, strings, sync, time, JSON
│   ├── platform/                       #   OS integration — one subdirectory per capability
│   │   ├── filesystem/                 #     File access
│   │   ├── logging/                    #     Log levels, file, and platform sink
│   │   ├── crash/                      #     Crash handler, faults, and the crash report
│   │   ├── dispatch/                   #     Callback and wake target contract
│   │   ├── input/                      #     Native input translation, event sink and drop payloads
│   │   ├── clipboard/                  #     System text clipboard
│   │   ├── desktop/                    #     Owner-bound native dialogs and external actions
│   │   ├── resources/                  #     Packaged app files and native lookup
│   │   ├── windowing/                  #     Window contract and native message loop
│   │   ├── ipc/                        #     Private local endpoints and shared memory, for automation
│   │   ├── module/                     #     Dynamic libraries, for hot reload
│   │   ├── tasks/                      #     Native worker and timer dispatch
│   │   ├── text/                       #     System font roles and installed font discovery
│   │   ├── image/                      #     Pixel codecs + WIC/ImageIO backends
│   │   └── http/                       #     Async HTTP API + WinHTTP/NSURLSession
│   ├── runtime/                        #   Context binding, event queues and async services
│   ├── renderer/                       #   Frame lifecycle, drawing, images, fonts, icons and shaders
│   │   ├── internal/                   #     Draw list, glyph atlas, text and texture cache
│   │   ├── d3d11/                      #     Windows graphics backend
│   │   └── metal/                      #     macOS graphics backend
│   ├── ui/                             #   UI, presentation settings, themes, input actions, components
│   ├── host/                           #   Application hosts, frame loop, config.json persistence, debug overlay
│   ├── automation/                     #   Automation engine, its command language and server, hot-reload loader
│   ├── entry.cpp                       #   Native entry point for windowed and headless apps
│   ├── entry_internal.h                #   Portable startup dispatch for windowed and offscreen apps
│   ├── win32.h                         #   Windows helpers, for backends only
│   └── macos.h                         #   macOS helpers, for backends only
├── harness/                            # The `loopui` CLI, viewer (`loopui view`), and gallery (`loopui gallery`) — see "Harness"
├── tests/                              # Unit, UI, crash, stress, hot-reload, and component/packaging fixture (`tests/controls`)
├── cmake/                              # Toolchain and app-target helper
├── tools/                              # Build wrappers, layering check, icon generator
├── CMakeLists.txt                      # Framework and backend targets
└── CMakePresets.json                   # Windows and macOS Debug/Release presets
```

## Dependency direction

Dependencies point down. Runtime and renderer are peers: neither depends on the other.
The host binds them together. Within UI, `ui/core` (root `ui/` files in `loopui_arch`)
and `ui/input/` sit below `ui/components/`.

```
    apps / entry / harness / tests
                 |
             automation
                 |
                host
                 |
                 ui
              /      \
          runtime   renderer
              \      /
              platform
                 |
                core
```

| Layer | Contains | OS dependency |
|---|---|---|
| `core/` | Pure leaf foundations everything else builds on (types, arenas, virtual memory, crash checks/notes, strings, sync, time, JSON) | Virtual memory & crash trap isolated behind `core/memory/` |
| `platform/` | One subdirectory per OS capability, each a portable contract plus its backends | Isolated to the backend directories |
| `runtime/` | Context binding, queue delivery, tasks and timers, HTTP requests, desktop requests and offscreen clipboard | None |
| `renderer/` | Drawing API, frame coordination, image handles, glyphs, font families, icons and shaders | Graphics and icon backends only |
| `ui/` | The immediate-mode toolkit, presentation settings, themes, actions, and components | None |
| `host/` | Window, headless, and offscreen hosts, frame loop, `config.json` persistence, debug overlay | None |
| `automation/` | The engine that drives a host as a person would, its command language, the server the `loopui` CLI talks to, and the hot-reload loader | None |

Within `ui/components/`, `component.h` is the public [authoring API](ui.md#building-a-custom-component).
It sits below primitives, controls and composites. Renderer helpers and state management stay
in `internal/`. Primitives stay flat; controls and composites use their own namespaces.
The [composition contract](composition.md) defines which regions callers
can replace while the component retains layout and interaction behaviour.

Every capability under `platform/` keeps its contract at its own top level and its native
implementations in named backend subdirectories:

| | |
|---|---|
| **Portable** — may **not** include native OS or backend headers | `core/` (except its memory backends), platform contracts, `runtime/`, shared `renderer/` code, `ui/`, `host/`, `automation/` and `entry_internal.h` |
| **Backends** — may include native APIs | `win32/` and `macos/` directories, renderer `d3d11/` and `metal/`, HTTP `winhttp/` and `nsurlsession/`, image `wic/` and `imageio/`, plus `loopui/win32.h` and `loopui/macos.h` |

Backend files are named `<platform>_<module>` after the directory they live in —
`win32_windowing.cpp`, `d3d11_text.cpp`, `winhttp_http.cpp` — so a file's backend is obvious from
its name alone, not just its path. They compile as **`LoopUIWin32`** and **`LoopUIMacOS`**,
object libraries whose objects are folded into the static library. Being separate targets lets
them carry their own precompiled headers. The core memory backends opt out and include the
OS headers directly. `LoopUIMacOS` owns the Objective-C++ sources and enables ARC only for
that language. PCH reliance is limited to compiled target sources: backend *headers* still include
their prerequisites explicitly, because a header must compile on its own terms.

`pch_core.h` and `pch_platform.h` are also included as ordinary text by sources built without
a precompiled header. Keep standard-library dependencies such as `<algorithm>` local to the
files that use them. For built-in arrays, `LoopUI::ArrayCount(array)` gives the element count
at compile time and rejects pointers.

**Lower layers cannot depend on higher ones.** In particular, `host/` does not know about the
automation server, and `automation/` cannot call back into the entry point by including its headers.
A capability exists to be called by the layers above
it, so one that reads higher-layer state back could not be reimplemented for another platform
without dragging those layers along. Values a backend needs are pushed in through its own contract
— `Windowing::SetAppearance`, `Renderer::SetDefaultFont`, or callbacks on `Windowing::LaunchConfig` —
or passed per frame, as the clear colour is.

The host passes `Input::Sink` to windowing and `Dispatch::Target` to services that post work
or wake a frame. Neither exposes queue storage. Native task dispatch calls the runtime's
fire callback. Virtual timers wait for the queue clock before dispatch, then use the same
task slot, cancellation and completion path as native timers. Automation supplies HTTP replies
and resolves sandbox directories through service hooks; the platform does not interpret routes,
holds or sandbox folder names.

`runtime/context.cpp` binds the frame thread's queue, clipboard and service hooks together.
`runtime/desktop.cpp` copies and queues requests and delivers results; the platform presents and
dismisses native dialogs. `runtime/http.cpp` validates requests, prepares the method, header sizes
and user agent, and owns parsing and completion delivery. `platform/http/http.cpp` shares transfer
state between the native transports. WinHTTP and NSURLSession retain the request data they need and
report the result once. Native and scripted results that need parsing use the system worker
pool, independent of the frame thread and the serial NSURLSession delegate queue.
Releasing a context drops queued replies, waits for active parsers, and prevents any later native
completion from reaching that context.

The host closes a context's queue to new calls, signals cancellation across services, then joins
workers and parsers before `App::Shutdown`. A reload closes only that context. Process shutdown
signals every queue and also tears down shared backends. A reporter logs the current phase and,
when available, the task slot or HTTP request ID after two seconds. This warning does not
interrupt cleanup or terminate the process.

`loopui/entry.cpp` supplies `wWinMain` or `main` and is linked separately from the library.
It runs `HEADLESS` apps directly through `Host::RunHeadless`. For other apps it passes the
arguments and the static config factory (or a request for hot loading) to `entry_internal.h`.
That helper routes `--harness` to the offscreen server, `Attach` windows to the attach server,
and ordinary windows directly to `Host::RunWindow`. Automation owns the server, option parsing,
and hot-module lifetime, not the choice of startup mode. Only the native entry file needs an
exception to the portable-header rule.

**The build enforces this**, so it cannot decay silently:

| Check | Catches |
|---|---|
| `tools/check/main.cpp` (`loopui_source_checks`) — in the build, whenever a source or header changes | Runs both layering and AI-slop/convention checks in one native pass: portable files including platform/backend headers or `platform/` including `ui/` (`LOOPUI001`), STL containers/utilities in `loopui/` (`LOOPUI010`), raw heap allocations (`LOOPUI011`), `wchar_t`/`L"..."` in portable code (`LOOPUI012`), C++ exceptions (`LOOPUI013`), failure-path bypasses (`LOOPUI020`), stray debug prints (`LOOPUI021`), `TODO`/stub markers (`LOOPUI030`), banner/emoji clutter (`LOOPUI031`), `#if 0` dead code and `using namespace std` in headers (`LOOPUI032`), backend file naming (`LOOPUI040`), and `SString_FromCStr` on literals (`LOOPUI041`). |
| `pch_core.h`, `pch_platform.h` and CMake PCH selection | Core, platform, runtime and renderer sources never inherit the UI PCH. Native backends use the platform PCH, which does not import runtime or renderer headers. |
| `LoopUIHeaderChecks` — one generated TU per portable header | Both self-containment and transitive OS-header leakage: auto-discovers every portable header under `loopui/` (`CONFIGURE_DEPENDS`) and compiles each one *alone* with no PCH, `LOOPUI_NO_SHORT_NAMES`, and `loopui/layering_assertions.h`. Built when LoopUI is the top-level project; an app that adds LoopUI as a subdirectory opts in with `LOOPUI_BUILD_HEADER_CHECKS=ON`. |

If you hit `LOOPUI001`, either move the code into a backend directory or add the operation to the
owning portable contract. Native backends may include OS headers, but must still obey the
layer order. Every new portable
header under `loopui/` is picked up automatically by `LoopUIHeaderChecks` and must compile with
nothing included before it.

`core/` may not contain backend directories outside `core/memory/`. Anything else in core that
turns out to need the OS is a capability in disguise: promote it to its own subsystem under
`platform/` (as `logging/` and `crash/` were) or make it genuinely portable (as synchronization,
time and thread identity are).

## Failing

A LoopUI process has one way to fail on purpose (`S_FAIL_IF` / `S_FAIL` in `loopui/core/crash.h`),
and one crash-report writer behind it (`loopui/platform/crash/crash_internal.h`).

```cpp
S_FAIL_IF(index >= count);                                  // fails when the condition holds
S_FAIL_IF(!desc.Events, S("A context needs an event queue")); // with a reason
S_FAIL(S("Unknown event kind"));                             // unconditionally
S_FAIL_IF_FAILED(device->CreateBuffer(&desc, nullptr, &buffer)); // Windows backends: an HRESULT
```

Each records the condition's text, the file and the line, so a check with nothing more to say
needs no message. There is no other spelling: no `assert`, no bare trap, and nothing that logs
and then terminates by hand. A check is for a programming error, a state the code cannot go on
from; a thing that can happen in a correct program, such as a file that is missing, is a return
value.

A failed check, and a fault the process did not choose (a null dereference, a stack overflow, an
`abort` from the C runtime, on any thread), end the same way: a **crash report**,
`<app>.crash.json` beside the log, and one `[ERROR] Crash (...)` line in the log. The report says
what happened, where the app was, and the stack:

| Member | Contents |
|---|---|
| `kind` | `fail`, `access_violation`, `stack_overflow`, `illegal_instruction`, `arithmetic`, `abort`, `trap` or `exception` |
| `message`, `expression`, `file`, `line` | A failed check's reason, its condition and its place |
| `code`, `address`, `access` | A fault's exception code or signal, the address it touched, and whether it read, wrote or executed |
| `thread`, `threadId` | `ui` for the thread that drives the app's frames, `other` for any other |
| `frame`, `phase` | The frame the app was on and what it was doing: `initialize`, `dispatch`, `begin`, `build`, `layout`, `render`, `end` or `shutdown` |
| `element`, `parent` | During `build`, the element last made and its parent, by the ids the app gave them |
| `command` | The automation command being run, under the harness |
| `modules`, `frames` | The stack, innermost first, as addresses, and the module each lies in |

The runtime keeps the notes current as it goes (`Crash::NoteFrame`, `NotePhase`, `NoteElement`,
`NoteCommand`), each a store into static memory.

The process that writes the report is already broken, so it does as little as it can: the report
is built in static storage, with no heap, arena or lock, and the stack is written as raw
addresses. Names come later, from a process that is whole: the `loopui` CLI reads the report,
resolves the addresses against the app's debugging information, and returns the result as the
`crash` of an `app_exited` error ([harness](harness.md#when-the-app-crashes)). A report from an
app that ran outside the harness is named the same way by `Harness::ReadCrash` (`harness/crash.h`).

`Host::InitializeProcess` installs this before anything else, so every host has it. A check
that fails earlier, or in a process with no directory to write to, prints the report to standard
error. With a debugger attached, a failed check stops in the debugger after writing its report,
and a fault goes to the debugger as it always did. The main thread and a window's render thread
can report a stack overflow of their own; a worker thread that overflows dies without a report.

### Frame memory

Memory from `UI::GetArena()` lasts until the next frame begins. A pointer or an `SString` kept
past that is the easiest mistake to make with it, and by itself it does not fail: it reads
whatever the next frame allocated at the same address. Debug builds therefore guard the frame
arena (`SArena_GuardResets`): a reset gives the frame's pages back and the arena carries on in
address space it has not used, so a stale pointer faults where it is used. The crash report
says so, as `region` in the report and `memory` in the CLI's `crash`:

```json
"crash":{"kind":"access_violation","detail":"read of 0x1c8a3f50008",
  "memory":"frame memory that has been reset. Memory from UI::GetArena() ... lasts until the next frame begins: ...",
  "at":"src/app.cpp:57", ...}
```

The arena starts over at the beginning of its reservation once a quarter of it is behind, so a
pointer faults for many frames after its own, not for ever. Release builds do not guard: there a
stale pointer reads newer data, as it always did. `Crash::NoteRegion` marks any other address
range in which a fault means one thing.

## Threading

One thread drives a context: the one that creates it. The host API (`loopui/host/host.h`) and UI
frame helpers (`loopui/ui/ui.h`) act on the current context, the one most recently created or
framed. Other threads reach a context only through its event queue.

- **Window host** (`host/host.cpp`): the platform thread (`win32_windowing.cpp`,
  `macos_windowing.mm`) owns the window and its message pump, and posts input into the context's
  queue. A render thread of the host's own creates the context and runs every frame, so a modal
  resize or move loop on the platform thread never stalls drawing. The window thread can wait
  up to 50 ms for a resize. It arms the wait while publishing the new size, before waking the
  renderer. Submission or shutdown signals the same event on both platforms. AppKit can also
  take a completed Metal surface directly if its resize token and pixel dimensions match.
  Both backends share pointer tracking and title-bar hit regions. When the render callback
  returns, the backend schedules window destruction on the platform thread and joins the
  render thread before returning control to the host.
  For a drag from another app, the platform thread answers with what the UI found in its last frame
  (`Windowing::SetDropAccepted`), waiting a moment for the frame that read the drag's latest
  move; a drop's data is read there while the OS lends it, and posted with the drop.
  For `Attach`, the transport wakes this same render thread. It handles requests between frames,
  never inside event dispatch. Native input advances an interaction revision independent of frame
  numbers. The live grant owns the driver state and lends it to the host through `AppServices`.
  Dispatch checks synthetic events against the driver's observed revision. Native intervention
  cancels a held synthetic gesture with `InputReset`, not a release, and discards stale events.
  Automation decides when to act again. `Host::GetAutomationState()` combines that same driver
  state with current-frame input, so apps can draw their own indicators without a second input
  route or a dependency on the automation engine. The command table pairs live access rules
  with action kinds. `config.OnAutomationAction` receives observations at dispatch and inputs
  after resolution. Only the outer command's kind is reported, not its supporting gestures.
- **Headless host** (`host/host.cpp`): the calling thread runs frames, at most one
  every 4 ms, so chained frame requests and chatty worker wakes cannot spin a core.
- **Offscreen host** (`host/host.cpp`): the caller's thread runs one frame per `Host::Step`, the
  same call the window host's render thread loops on.

```
Wait -> Frame(time, delta, environment, target)
            |
            +-> Dispatch -> Begin -> Build -> EndFrame
                   |          |        |         |
                   |          |        |         +-> Layout, render or present, App::End
                   |          |        +-> UI::Build, then App::Build
                   |          +-> App::Begin
                   +-> Drain the context's EventQueue
```

The window and headless hosts share startup, the `Host::Step` loop and shutdown in
`host/host.cpp`. The headless path stops after dispatch and `App::Begin`, without a renderer.
`host/settings.cpp` owns section persistence, and `host/debug_overlay.cpp` owns the optional
diagnostics UI. A frame is due at once
when the last one asked for another, when something is posted to the queue, or when a frame
scheduled with `UI::RequestFrameAfter` comes due. After an idle wait, headless frames get
zero delta and windowed frames get at most 16,667 microseconds. Logical `now` still
advances, which lets timers and debounce deadlines expire. All deltas are clamped to 100 ms. The
completed frame's UI data stays readable until the next frame begins.

The host reads the window metrics before each frame. `UI::Environment::WindowMaterial` records
the effective [window material](styling.md#window-materials) for that frame. After rendering,
the host applies the cursor, app bar layout and `Host::FrameOutput::Appearance`.
The app bar reports its drag areas and the resolved height of the top bar requesting
`UI::AppBar::PlatformControls()`, in logical pixels. On macOS, `WindowButtonLayout`
centers the buttons within a shared title bar view without moving the view itself.
Their left inset equals the resulting top inset unless the app sets `AppBar::Options::ControlInset`,
and `LeadingControlInset` follows the moved buttons. It measures from each button's native position,
routes hits below the title bar and restores the native positions when the app bar disappears or fullscreen begins.
AppKit handles other title bar layouts.
`Windowing::SetAppearance` posts the chrome theme and requested backdrop together before
the window is shown and when either changes. The host keeps painting opaque frames until the
native material is ready and presents an opaque frame before removing it. Each handoff has
a token independent of resize, so a late frame cannot complete a newer request. On Windows
the render thread synchronizes with DWM after submitting the opaque frame. On macOS AppKit
completes the handoff in the layer transaction that installs the finished Metal surface.
A native fallback never overwrites the preference.

After theme preparation, the host passes the clear color and alpha mode together in
`Renderer::FrameBackground`. An active material uses `Premultiplied` with the resolved tint.
Solid frames use `Opaque`, which ignores clear alpha. When the
requested material is unavailable, including offscreen, its fallback color replaces the
theme background. A frame covering activation still uses the theme background. These
presets need no extra draw or render target. Readback and in-app shaders see the tint,
not the compositor's material.

Windows uses DWM's system backdrop attribute. AppKit reuses one popover `NSVisualEffectView`
behind the Metal content view; only the frame tint changes between non-solid presets.
The window thread reevaluates the request when system preferences
change and publishes the result with size, scale and app bar metrics.

`UI::RequestNextFrame(reason)` continues rendering after the current frame, and
`UI::RequestFrameAfter()` schedules against the current logical frame time.
`Host::RequestShutdown()` asks the current context's host to stop after this frame; another
thread `Call`s it through the queue, as a window's close button does. Contexts can run one after
another or side by side on one thread, which is how tests isolate cases. Process services —
logging, tasks, HTTP, images and the renderer's device — are shared by every context.

Host clock domains are intentionally separate:

- `UI::GetFrameTimeUs()` and `UI::GetFrameDeltaMs()` are frame values used by animation, caret
  timing, editing behavior and debounce logic.
- `Time::GetHighResTicks()` remains real time for CPU/UI profiling, even if logical time is frozen.
- Events are stamped with their host's clock when posted: the real monotonic clock for the window
  and headless hosts, the stepped clock for the offscreen host.
- `Time::GetLocalDateTime()` remains the real civil clock.

## Renderer lifecycle

`renderer/frame.cpp` opens and closes recording, manages the glyph atlas and collects
released resources. Backends prepare a target, submit or discard its work, and drain before
shutdown. A zero-sized or unavailable target still closes its recording without opening an
atlas batch. Cancellation never presents; Metal still commits pending atlas uploads because
the next frame can reuse those glyphs.

`renderer/internal/draw_list.h` replays commands in paint order, resolves the source texture
for copies and backdrop captures, and counts draws and shader passes. Both backends use the
same recent peak to size their upload buffers. D3D11 owns each dynamic buffer with its view
and capacity. Metal keeps draw and glyph staging buffers together per in-flight frame and
trims each set when its slot is reused. Pipeline binding and synchronization stay native.

## Image rendering

`UI::Image` handles layout, fit, alignment and fallback content. `Renderer::DrawImage` in
`renderer/draw_image.cpp` prepares fractional geometry, clipping, texture coordinates and tint for
the existing quad batch. Each backend's quad shader isolates image sampling and tinting before
applying shared clip coverage.

`platform/image/codec.h` supports encoding and decoding without a renderer. The registry in
`renderer/image_registry.cpp` owns source bytes and pins pixels during upload. `renderer/internal/image_cache.cpp`
owns GPU textures by handle generation, including failure and device-loss handling. Backends
allocate textures and upload pixels separately, except that immutable D3D11 textures take
their initial data at allocation. Draw commands retain their texture even if the image slot
is reused before submission.

## App shaders

`renderer/shader.cpp` records [shader graphs](ui.md#app-shaders) in draw order.
Each draw shares passes by node, scale and format. Full, linearly sampled images can
bind directly; other images and backdrops need a snapshot. The renderer reuses
intermediate textures after their last consumer and caches pipelines by compiled shader content.

App shaders read context and parameters from a buffer of 16-byte slots. The renderer
allocates it on the first recorded shader pass and reuses it across frames. Each quad
uses the secondary color field as its slot offset. Both backends submit the same instanced
draws. Only direct, single-step graphs without a backdrop can batch. Each batch retains
its input textures once, regardless of instance count. The recorder looks
back through a bounded number of instances and path indices for the same program, parameter
layout and ordered textures. It appends in paint order and only crosses draws whose physical
bounds are disjoint from the new instance. Captures and intermediate passes stop the search.

Each UI context owns its [window](styling.md#window-materials) and
[surface presets](styling.md#custom-surface-presets). `ui/materials.cpp` manages the
presets, validates styles and builds Frost and Glass with the same bindings as app shaders.
At build time `ui/ui.cpp` resolves `.Material(variant)` against the user's surface material
unless the caller specifies a material or an explicit style. The renderer never reads
the user's preference.

For compact adaptive glass, glyphs reuse the final blur texture (or the sharp
capture when blur is off). The draw list keeps that input live until the surface's
children finish painting. The glass and glyph shaders share `contrast.wgsl` so
they use the same luminance threshold without a separate contrast pass.

## Text rendering

DirectWrite metrics and fallback chains belong to the font collection, not the GPU device.
Core Text keeps bounded caches for logical and physical fonts. Shaped text retains its own
font references so eviction cannot invalidate a live run.

Glyphs, color clusters and symbols use the same atlas placement and upload path. A plot
generation invalidates all placements in that plot. Under page pressure, reclamation runs
between frames and skips recently used plots and unaffected texture formats. Failed uploads
can be retried; a glyph the backend cannot rasterize is cached as missing.

On Windows, text and font icons follow the monitor's DirectWrite gamma, contrast, ClearType
level and RGB/BGR geometry. Offscreen targets, non-translation transforms, flat pixel geometry
and macOS use grayscale antialiasing.

Only transparent windows on ClearType-capable monitors track opaque fills. The draw list
keeps the latest opaque rectangle fill for each element and inherits ancestor fills.
If a fill covers the text clip, the entire draw can use ClearType. Otherwise the renderer
checks the visible bounds of each monochrome run, including glyph overhangs. If it can't
prove the whole run is opaque, it uses grayscale for that run. Color glyphs are unaffected.
Both modes use the same atlas without an extra draw pass or GPU readback.

## Architecture graph (`loopui_arch`)

`tools/arch/` builds **`loopui_arch`**, a standalone C++20 developer tool that extracts
compiler-verified dependencies and public APIs from LoopUI's Ninja compilation database via
dynamically loaded `libclang` (no build-time LLVM dependency).

```powershell
# Build the tool
.\tools\build.ps1 -Architecture x64 -Configuration Release -Target loopui_arch

# 1. Extract an AST cache (explicit cache file, reusable across commands)
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe extract --cache build\arch_cache.json

# 2. Render an interactive HTML diagram or API reference Markdown from the cache
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe render html --cache build\arch_cache.json --out build\loopui_arch.html
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe render html --cache build\after.json --diff build\before.json --out build\loopui_diff.html
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe render api --cache build\arch_cache.json --out build\docs\api.md

# 3. Query, diff, or check rules as structured JSON (for agents and CI)
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe query summary --cache build\arch_cache.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe query deps ui --cache build\arch_cache.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe query impact host/context --cache build\arch_cache.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe diff build\before.json --cache build\after.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe check --cache build\arch_cache.json
```

The interactive HTML diagram loads `elkjs@0.9.3` from jsDelivr with a pinned SHA-384 subresource
integrity hash and embeds all graph data inline.

